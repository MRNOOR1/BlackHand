#include "wav_file.h"
#include <fcntl.h>
/*
 * audio_alsa.c — single-owner audio engine for blackhand-audio.
 *
 * Owns: the playback PCM, the capture PCM, the playback thread, the
 * capture thread, the elapsed clock, all routing decisions. The UI
 * never sees ALSA, never sees a PID, never tracks position itself.
 *
 * Engines are symmetric state machines:
 *
 *   PB_IDLE ──play_start──▶ PB_PLAYING ──pause──▶ PB_PAUSED
 *      ▲                        │ stop                │
 *      └────────────────────────┴──────── resume ─────┘
 *
 *   RC_IDLE ──record_start──▶ RC_RECORDING ──stop──▶ RC_IDLE
 *
 * Pause is a condvar wait inside the I/O thread — no PCM close, no
 * file close, no restart-from-zero. Resume re-prepares the PCM and
 * keeps going from the current byte offset.
 *
 * Sound is the earphones': the carrier has no speaker or microphone for
 * the CM4. bluez-alsa's "bluealsa" PCM is the last connected device.
 */

#include "audio_alsa.h"

#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <stdint.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdarg.h>

/* ───────────── debug log ─────────────
   Writes timestamped lines to the volatile /var/log/blackhand/audio.log.
   Logs avoid writes to the boot filesystem and do not survive power loss.

   Also mirrored to stderr, which the service manager redirects into
   /var/log/blackhand/last-boot.log via the rcS exec redirect. */
static FILE *g_log = NULL;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;

static void dlog(const char *fmt, ...) {
    pthread_mutex_lock(&g_log_lock);
    if (!g_log) {
        /* Make sure /var/log/blackhand exists even if rcS didn't create it
           (e.g. someone ran the daemon manually for testing). */
        mkdir("/var/log/blackhand", 0755);
        g_log = fopen("/var/log/blackhand/audio.log", "a");
    }
    if (g_log) {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        char ts[32];
        strftime(ts, sizeof(ts), "%H:%M:%S", &tmv);
        fprintf(g_log, "[%s] ", ts);
        va_list ap; va_start(ap, fmt);
        vfprintf(g_log, fmt, ap);
        va_end(ap);
        fputc('\n', g_log);
        fflush(g_log);
    }
    pthread_mutex_unlock(&g_log_lock);

    va_list ap2; va_start(ap2, fmt);
    vfprintf(stderr, fmt, ap2);
    va_end(ap2);
    fputc('\n', stderr);
}

/* ───────────────────────── mixer / volume ───────────────────────── */

static snd_mixer_t      *mixer_handle = NULL;
static snd_mixer_elem_t *master_elem  = NULL;
static int current_volume = 50;

#define VOLUME_FLOOR_MB (-3000)

static void apply_volume(void) {
    if (!master_elem) return;
    long min_val, max_val;

    if (snd_mixer_selem_get_playback_dB_range(master_elem, &min_val, &max_val) == 0
        && max_val > min_val) {
        long db_value;
        if (current_volume == 0) {
            db_value = min_val;
        } else {
            long floor = (min_val > VOLUME_FLOOR_MB) ? min_val : VOLUME_FLOOR_MB;
            db_value = floor + (long)current_volume * (max_val - floor) / 100;
        }
        snd_mixer_selem_set_playback_dB_all(master_elem, db_value, 0);
        return;
    }
    if (snd_mixer_selem_get_playback_volume_range(master_elem, &min_val, &max_val) == 0
        && max_val > min_val) {
        long raw = min_val + (long)current_volume * (max_val - min_val) / 100;
        snd_mixer_selem_set_playback_volume_all(master_elem, raw);
    }
}

static int mixer_try_attach(void) {
    if (master_elem) return 0;
    if (mixer_handle) {
        snd_mixer_close(mixer_handle);
        mixer_handle = NULL;
    }

    const char *mixer_card = "default";

    int err = snd_mixer_open(&mixer_handle, 0);
    if (err < 0) { mixer_handle = NULL; return -1; }

    err = snd_mixer_attach(mixer_handle, mixer_card);
    if (err < 0) {
        snd_mixer_close(mixer_handle);
        mixer_handle = NULL;
        return -1;
    }

    snd_mixer_selem_register(mixer_handle, NULL, NULL);
    snd_mixer_load(mixer_handle);

    static const char * const PREFERRED[] = {
        "Master", "Speaker", "Headphone", "PCM", "Front", NULL
    };

    snd_mixer_elem_t *elem = snd_mixer_first_elem(mixer_handle);
    while (elem) {
        const char *name = snd_mixer_selem_get_name(elem);
        int has_vol = snd_mixer_selem_has_playback_volume(elem);
        fprintf(stderr, "audio: mixer elem '%s' playback_vol=%d\n", name, has_vol);

        if (has_vol) {
            if (!master_elem) master_elem = elem;
            for (int i = 0; PREFERRED[i]; i++) {
                if (strcmp(name, PREFERRED[i]) == 0) {
                    master_elem = elem;
                    if (i == 0) goto found;
                }
            }
        }
        elem = snd_mixer_elem_next(elem);
    }

found:
    if (master_elem) {
        fprintf(stderr, "audio: using mixer control '%s' on %s\n",
                snd_mixer_selem_get_name(master_elem), mixer_card);
        apply_volume();
        return 0;
    }
    fprintf(stderr, "audio: no volume control on %s\n", mixer_card);
    return -1;
}

void audio_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    current_volume = percent;
    mixer_try_attach();
    if (master_elem) apply_volume();
}

int audio_get_volume(void) {
    if (!master_elem) return current_volume;
    snd_mixer_handle_events(mixer_handle);

    long min_val, max_val;
    if (snd_mixer_selem_get_playback_dB_range(master_elem, &min_val, &max_val) == 0
        && max_val > min_val) {
        long cur_db;
        if (snd_mixer_selem_get_playback_dB(master_elem, SND_MIXER_SCHN_MONO, &cur_db) < 0)
            return current_volume;
        long floor = (min_val > VOLUME_FLOOR_MB) ? min_val : VOLUME_FLOOR_MB;
        if (cur_db <= floor)       current_volume = 0;
        else if (cur_db >= max_val) current_volume = 100;
        else current_volume = (int)((cur_db - floor) * 100 / (max_val - floor));
        return current_volume;
    }
    if (snd_mixer_selem_get_playback_volume_range(master_elem, &min_val, &max_val) == 0
        && max_val > min_val) {
        long cur_raw;
        if (snd_mixer_selem_get_playback_volume(master_elem, SND_MIXER_SCHN_MONO, &cur_raw) < 0)
            return current_volume;
        current_volume = (int)((cur_raw - min_val) * 100 / (max_val - min_val));
    }
    return current_volume;
}

/* ───────────────────────── monotonic clock ───────────────────────── */

static int64_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* ───────────────────────── playback engine ───────────────────────── */

typedef enum { PB_IDLE, PB_PLAYING, PB_PAUSED } pb_state_t;

static pthread_mutex_t pb_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  pb_resume_cv = PTHREAD_COND_INITIALIZER;
static pb_state_t      pb_state = PB_IDLE;

static pthread_t       pb_thread_id = 0;
static int             pb_stop_request = 0;

static snd_pcm_t      *pb_pcm = NULL;
static FILE           *pb_file = NULL;
static off_t           pb_data_start = 0;
static uint32_t        pb_data_size  = 0;
static uint32_t        pb_byte_rate  = 1;

/* Elapsed clock: position_ms is the authoritative position; it gets
   bumped by (now - play_start_mono_ms) whenever we read or transition. */
static int64_t         pb_position_ms = 0;
static int64_t         pb_play_start_mono_ms = 0;

/* Compute the live position. Caller must hold pb_lock. */
static int64_t pb_live_position_ms_locked(void) {
    if (pb_state == PB_PLAYING) {
        return pb_position_ms + (mono_ms() - pb_play_start_mono_ms);
    }
    return pb_position_ms;
}

/* plug converts the file's rate and channels to what the earphones take. */
static int pb_open_pcm(void) {
    int err = snd_pcm_open(&pb_pcm, "plug:bluealsa", SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0) {
        dlog("play: no earphones (%s)", snd_strerror(err));
        pb_pcm = NULL;
        return -1;
    }
    return 0;
}

/* Parse the WAV header of pb_file. Fills in pb_data_start, pb_data_size,
   pb_byte_rate, and out_channels/out_sample_rate/out_bits. Returns 0 on
   success. On return, pb_file is positioned at the start of audio data. */
static int pb_parse_wav(uint16_t *out_channels, uint32_t *out_sample_rate,
                        uint16_t *out_bits) {
    uint8_t riff[12];
    if (fread(riff, 1, 12, pb_file) < 12) return -1;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0)
        return -1;

    uint16_t channels = 1, bits = 16;
    uint32_t sample_rate = 48000;
    int found_fmt = 0, found_data = 0;

    while (!found_data) {
        uint8_t id[4], sz_buf[4];
        if (fread(id, 1, 4, pb_file) < 4 || fread(sz_buf, 1, 4, pb_file) < 4) break;
        uint32_t sz = (uint32_t)sz_buf[0] | ((uint32_t)sz_buf[1] << 8) |
                      ((uint32_t)sz_buf[2] << 16) | ((uint32_t)sz_buf[3] << 24);

        if (memcmp(id, "fmt ", 4) == 0 && sz >= 16) {
            uint8_t fb[16];
            if (fread(fb, 1, 16, pb_file) < 16) return -1;
            uint16_t afmt = (uint16_t)(fb[0] | (fb[1] << 8));
            if (afmt != 1) return -1; /* PCM only */
            channels    = (uint16_t)(fb[2]  | (fb[3]  << 8));
            sample_rate = (uint32_t)(fb[4]  | (fb[5]  << 8) | (fb[6] << 16) | (fb[7] << 24));
            bits        = (uint16_t)(fb[14] | (fb[15] << 8));
            if (sz > 16) fseek(pb_file, (long)(sz - 16), SEEK_CUR);
            found_fmt = 1;
        } else if (memcmp(id, "data", 4) == 0) {
            pb_data_start = ftello(pb_file);
            pb_data_size  = sz;
            found_data = 1;
        } else {
            fseek(pb_file, (long)sz, SEEK_CUR);
        }
    }
    if (!found_fmt || !found_data) return -1;

    pb_byte_rate = sample_rate * channels * (bits / 8);
    if (pb_byte_rate == 0) return -1;
    *out_channels = channels;
    *out_sample_rate = sample_rate;
    *out_bits = bits;
    return 0;
}

static void *pb_thread_main(void *arg) {
    (void)arg;

    uint16_t channels = 1, bits = 16;
    uint32_t sample_rate = 48000;
    uint8_t *buf = NULL;
    size_t   frame_bytes = 0;
    const size_t period_frames = 1024;

    pthread_mutex_lock(&pb_lock);
    /* pb_file and pb_pcm were opened by play_start under lock before the
       thread was created — they're guaranteed to be valid here. */
    pthread_mutex_unlock(&pb_lock);

    if (pb_parse_wav(&channels, &sample_rate, &bits) != 0) {
        dlog("play: bad WAV header");
        goto cleanup;
    }
    dlog("play: WAV %uHz %uch %ubit, data_size=%u",
         sample_rate, (unsigned)channels, (unsigned)bits, pb_data_size);

    snd_pcm_format_t fmt = (bits == 8)  ? SND_PCM_FORMAT_U8 :
                           (bits == 24) ? SND_PCM_FORMAT_S24_3LE :
                                          SND_PCM_FORMAT_S16_LE;

    int err = snd_pcm_set_params(pb_pcm, fmt, SND_PCM_ACCESS_RW_INTERLEAVED,
                                  channels, sample_rate, 1, 500000);
    if (err < 0) {
        dlog("play: set_params(%uHz %uch): %s",
             sample_rate, (unsigned)channels, snd_strerror(err));
        goto cleanup;
    }

    frame_bytes = (size_t)(channels * (bits / 8));
    if (frame_bytes == 0) { dlog("play: zero frame_bytes"); goto cleanup; }
    buf = malloc(period_frames * frame_bytes);
    if (!buf) goto cleanup;

    while (1) {
        pthread_mutex_lock(&pb_lock);

        /* Block here while paused. */
        while (pb_state == PB_PAUSED && !pb_stop_request) {
            pthread_cond_wait(&pb_resume_cv, &pb_lock);
        }
        if (pb_stop_request) {
            pthread_mutex_unlock(&pb_lock);
            break;
        }

        pthread_mutex_unlock(&pb_lock);



        /* Bound the read to the parsed data-chunk length. Reading to
           physical EOF would play any trailing chunks (LIST/INFO/id3…)
           as noise. Truncating remaining/frame_bytes drops a partial frame. */
        off_t pos = ftello(pb_file);
        off_t data_end = pb_data_start + (off_t)pb_data_size;
        if (pos >= data_end) { dlog("play: end of data chunk"); break; }
        size_t max_frames = (size_t)((data_end - pos) / (off_t)frame_bytes);
        if (max_frames == 0) { dlog("play: end of data chunk"); break; }
        size_t want = (period_frames < max_frames) ? period_frames : max_frames;

        size_t got = fread(buf, frame_bytes, want, pb_file);
        if (got == 0) { dlog("play: EOF reached"); break; }
        snd_pcm_sframes_t w = snd_pcm_writei(pb_pcm, buf, (snd_pcm_uframes_t)got);
        if (w < 0) {
            w = snd_pcm_recover(pb_pcm, (int)w, 0);
            if (w < 0) {
                dlog("play: writei: %s", snd_strerror((int)w));
                break;
            }
        }
    }

    /* Let buffered audio finish unless we were explicitly stopped. */
    pthread_mutex_lock(&pb_lock);
    int stopped = pb_stop_request;
    pthread_mutex_unlock(&pb_lock);
    if (!stopped && pb_pcm) snd_pcm_drain(pb_pcm);

cleanup:
    free(buf);

    pthread_mutex_lock(&pb_lock);
    if (pb_state == PB_PLAYING) {
        /* Natural end-of-track: freeze position at the file's full length. */
        pb_position_ms += (mono_ms() - pb_play_start_mono_ms);
    }
    if (pb_pcm)  { snd_pcm_drop(pb_pcm); snd_pcm_close(pb_pcm); pb_pcm = NULL; }
    if (pb_file) { fclose(pb_file); pb_file = NULL; }
    pb_state = PB_IDLE;
    pb_stop_request = 0;
    pb_play_start_mono_ms = 0;
    pthread_mutex_unlock(&pb_lock);
    return NULL;
}

/* Stop helper that joins the playback thread. Must be called WITHOUT
   pb_lock held — the thread acquires it during cleanup. The snd_pcm_drop
   call has to happen under the lock so it can't race with the thread's
   final snd_pcm_close (which sets pb_pcm = NULL). */
static void pb_join_thread(void) {
    pthread_mutex_lock(&pb_lock);
    pb_stop_request = 1;
    pthread_cond_broadcast(&pb_resume_cv); /* wake up if paused */
    if (pb_pcm) snd_pcm_drop(pb_pcm);      /* unblock any writei in flight */
    pthread_t t = pb_thread_id;
    pb_thread_id = 0;
    pthread_mutex_unlock(&pb_lock);

    if (t != 0) pthread_join(t, NULL);
}

int audio_play_start(const char *path) {
    if (!path) return -1;

    /* Reap any previous playback thread before starting a new one. This
       covers both an explicit stop AND a track that ended naturally:
       pb_thread_main leaves pb_thread_id set until it is joined here, so
       joining unconditionally prevents a leaked pthread per track.
       pb_join_thread is a no-op when nothing is running. */
    pb_join_thread();

    pthread_mutex_lock(&pb_lock);
    dlog("play_start: %s", path);
    pb_file = fopen(path, "rb");
    if (!pb_file) {
        dlog("play_start: cannot open %s: %s", path, strerror(errno));
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }
    if (pb_open_pcm() != 0) {
        fclose(pb_file); pb_file = NULL;
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }

    mixer_try_attach();

    pb_position_ms = 0;
    pb_play_start_mono_ms = mono_ms();
    pb_stop_request = 0;
    pb_state = PB_PLAYING;
    pthread_mutex_unlock(&pb_lock);

    if (pthread_create(&pb_thread_id, NULL, pb_thread_main, NULL) != 0) {
        pthread_mutex_lock(&pb_lock);
        if (pb_pcm)  { snd_pcm_close(pb_pcm); pb_pcm = NULL; }
        if (pb_file) { fclose(pb_file); pb_file = NULL; }
        pb_state = PB_IDLE;
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }
    return 0;
}

int audio_play_pause(void) {
    pthread_mutex_lock(&pb_lock);
    if (pb_state != PB_PLAYING) {
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }
    pb_position_ms += (mono_ms() - pb_play_start_mono_ms);
    pb_state = PB_PAUSED;
    /* Drop under the lock — the thread's cleanup also holds this lock
       when it closes pb_pcm, so we can't race with that. The drop kills
       any in-flight writei so audio stops immediately rather than after
       the kernel buffer drains. */
    if (pb_pcm) snd_pcm_drop(pb_pcm);
    pthread_mutex_unlock(&pb_lock);
    return 0;
}

int audio_play_resume(void) {
    pthread_mutex_lock(&pb_lock);
    if (pb_state != PB_PAUSED) {
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }
    if (pb_pcm) snd_pcm_prepare(pb_pcm);
    pb_play_start_mono_ms = mono_ms();
    pb_state = PB_PLAYING;
    pthread_cond_broadcast(&pb_resume_cv);
    pthread_mutex_unlock(&pb_lock);
    return 0;
}

int audio_play_stop(void) {
    /* Always join. pb_join_thread reaps a naturally-finished thread
       (pb_thread_id stays set until joined) and is a no-op when idle. */
    pb_join_thread();
    return 0;
}

int audio_is_playing(void) {
    pthread_mutex_lock(&pb_lock);
    int r = (pb_state == PB_PLAYING);
    pthread_mutex_unlock(&pb_lock);
    return r;
}

int audio_is_paused(void) {
    pthread_mutex_lock(&pb_lock);
    int r = (pb_state == PB_PAUSED);
    pthread_mutex_unlock(&pb_lock);
    return r;
}

int audio_play_elapsed_ms(void) {
    pthread_mutex_lock(&pb_lock);
    int64_t e = pb_live_position_ms_locked();
    pthread_mutex_unlock(&pb_lock);
    if (e < 0) e = 0;
    return (int)e;
}

/* ───────────────────────── recording engine ───────────────────────── */

#define REC_CHANNELS_DEFAULT  1
#define REC_FORMAT            SND_PCM_FORMAT_S16_LE
#define REC_BITS              16
#define REC_PERIOD            1024

typedef enum { RC_IDLE, RC_RECORDING } rc_state_t;

static pthread_mutex_t rc_lock = PTHREAD_MUTEX_INITIALIZER;
static rc_state_t      rc_state = RC_IDLE;
static int rc_failed = 0;

static pthread_t       rc_thread_id = 0;
static int             rc_stop_request = 0;

static snd_pcm_t      *rc_pcm = NULL;
static FILE           *rc_file = NULL;
static uint32_t        rc_data_bytes = 0;
static uint32_t        rc_sample_rate = 48000;
static uint16_t        rc_channels = REC_CHANNELS_DEFAULT;

/* Elapsed clock — same model as playback. */
static int64_t         rc_position_ms = 0;
static int64_t         rc_record_start_mono_ms = 0;

/* The earphones' microphone (HFP). SCO runs at 16 kHz with mSBC, else 8 kHz. */
static int rc_open_pcm(uint32_t *sample_rate_out, uint16_t *channels_out) {
    static const uint32_t RATES[] = { 16000, 8000 };
    int err = snd_pcm_open(&rc_pcm, "bluealsa:PROFILE=sco", SND_PCM_STREAM_CAPTURE, 0);
    if (err < 0) {
        dlog("rec: no microphone (%s)", snd_strerror(err));
        rc_pcm = NULL;
        return -1;
    }
    for (int i = 0; i < 2; i++) {
        err = snd_pcm_set_params(rc_pcm, REC_FORMAT, SND_PCM_ACCESS_RW_INTERLEAVED,
                                 REC_CHANNELS_DEFAULT, RATES[i], 0, 500000);
        if (err == 0) {
            *sample_rate_out = RATES[i];
            *channels_out    = REC_CHANNELS_DEFAULT;
            return 0;
        }
    }
    dlog("rec: set_params: %s", snd_strerror(err));
    snd_pcm_close(rc_pcm);
    rc_pcm = NULL;
    return -1;
}

static void *rc_thread_main(void *arg) {
    (void)arg;
    uint8_t buf[REC_PERIOD * 4]; /* up to 2 channels * 16-bit */
    int failed = 0;
    int first_bytes_logged = 0;
    int zero_reads = 0;
    /* ~1 s of consecutive empty reads (100 * 10 ms) means the device is
       not delivering frames — stop rather than spin at 100% CPU. */
    const int REC_MAX_ZERO_READS = 100;

    /* Explicitly start the capture stream. snd_pcm_readi will auto-start
       in most cases, but on some bluealsa setups and on a freshly-opened
       USB capture, the first readi blocks indefinitely until start() runs.
       Cheap insurance. */
    int err = snd_pcm_start(rc_pcm);
    if (err < 0 && err != -EBADFD) {
        dlog("rec: snd_pcm_start: %s", snd_strerror(err));
    }

    while (1) {
        pthread_mutex_lock(&rc_lock);
        if (rc_stop_request) {
            pthread_mutex_unlock(&rc_lock);
            break;
        }
        pthread_mutex_unlock(&rc_lock);

        snd_pcm_sframes_t n = snd_pcm_readi(rc_pcm, buf, REC_PERIOD);
        if (n < 0) {
            /* snd_pcm_recover handles EPIPE (overrun), ESTRPIPE (suspend),
               and EINTR. Anything else is fatal. */
            int rec = snd_pcm_recover(rc_pcm, (int)n, 0);
            if (rec < 0) {
                failed = 1;
                dlog("rec: readi: %s (unrecoverable)", snd_strerror((int)n));
                break;
            }
            dlog("rec: readi recovered from %s", snd_strerror((int)n));
            continue;
        }
        if (n == 0) {
            /* Shouldn't happen on a healthy capture device. Back off so we
               don't spin at 100% CPU and flood the log; give up after a
               bounded run of empty reads (e.g. an output-only device). */
            if (++zero_reads >= REC_MAX_ZERO_READS) {
                failed = 1;
                dlog("rec: %d consecutive 0-frame reads — stopping capture",
                     zero_reads);
                break;
            }
            struct timespec backoff = { 0, 10 * 1000 * 1000 }; /* 10 ms */
            nanosleep(&backoff, NULL);
            continue;
        }
        zero_reads = 0;

        size_t bytes = (size_t)n * rc_channels * (REC_BITS / 8);
        if (wav_file_append(rc_file, buf, bytes, rc_channels, &rc_data_bytes) != 0) {
            dlog("rec: write failed; saving captured prefix");
            failed = 1;
            break;
        }

        if (!first_bytes_logged) {
            dlog("rec: first %zu bytes captured (mic is live)", bytes);
            first_bytes_logged = 1;
        }
    }

    pthread_mutex_lock(&rc_lock);
    if (rc_state == RC_RECORDING) {
        rc_position_ms += (mono_ms() - rc_record_start_mono_ms);
    }
    if (rc_file) {
        dlog("rec: stopping, total captured = %u bytes", rc_data_bytes);
        if (wav_file_header(rc_file, rc_data_bytes, rc_channels, rc_sample_rate) != 0) failed = 1;
        if (fclose(rc_file) != 0) failed = 1;
        rc_file = NULL;
    }
    if (rc_pcm) { snd_pcm_drop(rc_pcm); snd_pcm_close(rc_pcm); rc_pcm = NULL; }
    rc_failed = failed;
    rc_state = RC_IDLE;
    rc_stop_request = 0;
    rc_record_start_mono_ms = 0;
    pthread_mutex_unlock(&rc_lock);
    return NULL;
}

int audio_record_start(const char *path) {
    if (!path) return -1;

    pthread_mutex_lock(&rc_lock);
    if (rc_state != RC_IDLE) {
        pthread_mutex_unlock(&rc_lock);
        return -1;
    }

    pthread_t previous = rc_thread_id;
    rc_thread_id = 0;
    pthread_mutex_unlock(&rc_lock);
    if (previous != 0) pthread_join(previous, NULL);
    pthread_mutex_lock(&rc_lock);

    dlog("record_start: %s", path);
    int file_fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    rc_file = file_fd < 0 ? NULL : fdopen(file_fd, "wb");
    if (file_fd >= 0 && !rc_file) { close(file_fd); unlink(path); }
    if (!rc_file) {
        dlog("record_start: cannot create %s: %s", path, strerror(errno));
        pthread_mutex_unlock(&rc_lock);
        return -1;
    }

    setvbuf(rc_file, NULL, _IONBF, 0);

    if (rc_open_pcm(&rc_sample_rate, &rc_channels) != 0) {
        fclose(rc_file); rc_file = NULL;
        remove(path); /* don't leave a zero-byte file behind */
        pthread_mutex_unlock(&rc_lock);
        return -1;
    }

    /* Write a placeholder header. We'll patch it with the final size
       when we close the file. */
    if (wav_file_header(rc_file, 0, rc_channels, rc_sample_rate) != 0) {
        fclose(rc_file); rc_file = NULL;
        snd_pcm_close(rc_pcm); rc_pcm = NULL;
        unlink(path);
        pthread_mutex_unlock(&rc_lock);
        return -1;
    }
    rc_failed = 0;
    rc_data_bytes = 0;

    rc_position_ms = 0;
    rc_record_start_mono_ms = mono_ms();
    rc_stop_request = 0;
    rc_state = RC_RECORDING;
    pthread_mutex_unlock(&rc_lock);

    if (pthread_create(&rc_thread_id, NULL, rc_thread_main, NULL) != 0) {
        pthread_mutex_lock(&rc_lock);
        if (rc_pcm)  { snd_pcm_close(rc_pcm); rc_pcm = NULL; }
        if (rc_file) { fclose(rc_file); rc_file = NULL; }
        rc_state = RC_IDLE;
        pthread_mutex_unlock(&rc_lock);
        return -1;
    }
    return 0;
}

int audio_record_stop(void) {
    pthread_mutex_lock(&rc_lock);
    rc_stop_request = 1;
    /* Drop under the lock so the thread's cleanup can't race with us
       (it also takes rc_lock when it closes rc_pcm). */
    if (rc_pcm) snd_pcm_drop(rc_pcm);
    pthread_t t = rc_thread_id;
    rc_thread_id = 0;
    pthread_mutex_unlock(&rc_lock);

    if (t != 0) pthread_join(t, NULL);
    return audio_record_error() ? -1 : 0;
}

int audio_is_recording(void) {
    pthread_mutex_lock(&rc_lock);
    int r = (rc_state == RC_RECORDING);
    pthread_mutex_unlock(&rc_lock);
    return r;
}

/* ───────────────────────── init ───────────────────────── */

int audio_init(void) {
    dlog("─── audio daemon starting ───");
    mixer_try_attach();
    return 0;
}

int audio_record_error(void) {
    pthread_mutex_lock(&rc_lock);
    int error = rc_failed;
    pthread_mutex_unlock(&rc_lock);
    return error;
}
