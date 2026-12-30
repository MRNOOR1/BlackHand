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
 *   PB_IDLE ──play──▶ PB_PLAYING ──pause──▶ PB_PAUSED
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
#include <dirent.h>
#include <mpg123.h>
#include <strings.h>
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

/* ───────────────────────── volume ───────────────────────── */

/* Software volume, on the samples: the earphones' own volume works on top. */
static pthread_mutex_t vol_lock = PTHREAD_MUTEX_INITIALIZER;
static int current_volume = 50;

void audio_set_volume(int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    pthread_mutex_lock(&vol_lock);
    current_volume = percent;
    pthread_mutex_unlock(&vol_lock);
}

int audio_get_volume(void) {
    pthread_mutex_lock(&vol_lock);
    int v = current_volume;
    pthread_mutex_unlock(&vol_lock);
    return v;
}

/* Loudness goes with about the square of the gain: 50% sounds half as loud. */
static void apply_volume(int16_t *s, size_t n) {
    int v = audio_get_volume();
    int64_t gain = (int64_t)v * v * 65536 / 10000;   /* 65536 is 1.0 */
    for (size_t i = 0; i < n; i++) s[i] = (int16_t)((s[i] * gain) >> 16);
}

/* ───────────────────────── monotonic clock ───────────────────────── */

static int64_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

/* ───────────────────────── media files ───────────────────────── */

int audio_is_track(const char *name) {
    size_t n = name ? strlen(name) : 0;
    return n > 4 && n <= TRACK_NAME_MAX && name[0] != '.' && !strchr(name, '/') &&
           (!strcasecmp(name + n - 4, ".mp3") || !strcasecmp(name + n - 4, ".wav"));
}

int audio_is_folder(const char *name) {
    char path[sizeof(MUSIC_DIR) + TRACK_NAME_MAX + 1];
    struct stat st;
    size_t n = name ? strlen(name) : 0;
    if (n < 1 || n >= TRACK_NAME_MAX || name[0] == '.' || strchr(name, '/')) return 0;
    snprintf(path, sizeof(path), "%s/%s", MUSIC_DIR, name);
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* The track after (step 1) or before (step -1) `name` in `dir`, in the
   order music.list gives. Read again each time: files come and go by scp. */
static int neighbour(const char *dir, const char *name, int step, char *out, size_t size) {
    DIR *d = opendir(dir);
    struct dirent *e;
    int found = 0;

    if (!d) return 0;
    while ((e = readdir(d))) {
        int c = strcmp(e->d_name, name) * step;
        if (!audio_is_track(e->d_name) || c <= 0) continue;
        if (!found || strcmp(e->d_name, out) * step < 0) {
            snprintf(out, size, "%.*s", TRACK_NAME_MAX, e->d_name);
            found = 1;
        }
    }
    closedir(d);
    return found;
}

/* One track read as 16-bit samples: MP3 through libmpg123, or a 16-bit PCM
   WAV (what memos are). */
typedef struct {
    mpg123_handle *mh;      /* NULL for a WAV */
    FILE *f;
    uint32_t left;          /* WAV data bytes not read yet */
    long rate;
    int channels;
    int64_t length_ms;      /* 0 when not known */
} track;

static uint32_t le32(const uint8_t *b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }

static int wav_open(track *t, const char *path) {
    uint8_t h[16];
    int fmt = 0;

    if (!(t->f = fopen(path, "rb")) || fread(h, 1, 12, t->f) != 12 ||
        memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4))
        return -1;
    for (;;) {   /* chunks up to "data": "fmt " must say 16-bit PCM */
        if (fread(h, 1, 8, t->f) != 8) return -1;
        uint32_t size = le32(h + 4);
        if (!memcmp(h, "data", 4)) {
            long here = ftell(t->f);
            if (size == 0 && fseek(t->f, 0, SEEK_END) == 0) {   /* a memo cut off by power loss */
                size = (uint32_t)(ftell(t->f) - here);
                fseek(t->f, here, SEEK_SET);
            }
            t->left = size;
            if (!fmt || t->rate <= 0) return -1;
            t->length_ms = (int64_t)size * 1000 / (2 * t->channels * (int64_t)t->rate);
            return 0;
        }
        if (!memcmp(h, "fmt ", 4) && size >= 16) {
            if (fread(h, 1, 16, t->f) != 16) return -1;
            t->channels = h[2] | h[3] << 8;
            t->rate = (long)le32(h + 4);
            fmt = (h[0] | h[1] << 8) == 1 && (h[14] | h[15] << 8) == 16 && t->channels > 0;
            size -= 16;
        }
        if (fseek(t->f, size + (size & 1), SEEK_CUR) != 0) return -1;   /* chunks are padded to even */
    }
}

static int track_open(track *t, const char *path) {
    size_t n = strlen(path);
    int enc;

    memset(t, 0, sizeof(*t));
    if (strcasecmp(path + n - 4, ".mp3")) return wav_open(t, path);
    if (!(t->mh = mpg123_new(NULL, NULL)) || mpg123_open(t->mh, path) != MPG123_OK ||
        mpg123_getformat(t->mh, &t->rate, &t->channels, &enc) != MPG123_OK)
        return -1;
    off_t samples = mpg123_length(t->mh);   /* from the file's size when its header doesn't say */
    if (samples > 0 && t->rate > 0) t->length_ms = (int64_t)samples * 1000 / t->rate;
    mpg123_format_none(t->mh);   /* the same rate and channels, as 16-bit */
    return mpg123_format(t->mh, t->rate, t->channels, MPG123_ENC_SIGNED_16) == MPG123_OK ? 0 : -1;
}

/* Frames read into buf; 0 at the end or on a bad file. */
static size_t track_read(track *t, int16_t *buf, size_t frames) {
    size_t frame = 2 * (size_t)t->channels, bytes = frames * frame, done = 0;

    if (!t->mh) {
        if (bytes > t->left) bytes = t->left;
        done = fread(buf, 1, bytes - bytes % frame, t->f);
        t->left -= (uint32_t)done;
        return done / frame;
    }
    int rc;
    do rc = mpg123_read(t->mh, buf, bytes, &done);
    while (rc == MPG123_NEW_FORMAT && done == 0);
    return rc == MPG123_OK || rc == MPG123_NEW_FORMAT || rc == MPG123_DONE ? done / frame : 0;
}

static void track_close(track *t) {
    if (t->mh) mpg123_delete(t->mh);
    if (t->f) fclose(t->f);
}

/* ───────────────────────── playback engine ───────────────────────── */

typedef enum { PB_IDLE, PB_PLAYING, PB_PAUSED } pb_state_t;

static pthread_mutex_t pb_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  pb_resume_cv = PTHREAD_COND_INITIALIZER;
static pb_state_t      pb_state = PB_IDLE;

static pthread_t       pb_thread_id = 0;
static int             pb_stop_request = 0;
static int             pb_skip = 0;            /* 1 next, -1 previous: a button */

static snd_pcm_t      *pb_pcm = NULL;
static char            pb_dir[sizeof(MUSIC_DIR) + TRACK_NAME_MAX + 1];
static char            pb_name[TRACK_NAME_MAX + 1];
static const char     *pb_error = "";          /* why playing last stopped early */

/* Elapsed clock: position_ms is the authoritative position; it gets
   bumped by (now - play_start_mono_ms) whenever we read or transition. */
static int64_t         pb_position_ms = 0;
static int64_t         pb_play_start_mono_ms = 0;
static int64_t         pb_length_ms = 0;

/* Compute the live position. Caller must hold pb_lock. */
static int64_t pb_live_position_ms_locked(void) {
    if (pb_state == PB_PLAYING) {
        return pb_position_ms + (mono_ms() - pb_play_start_mono_ms);
    }
    return pb_position_ms;
}

/* status reads pb_error from another thread. */
static void pb_set_error(const char *why) {
    pthread_mutex_lock(&pb_lock);
    pb_error = why;
    pthread_mutex_unlock(&pb_lock);
}

/* Plays one track to the end, unless stopped or skipped. Returns -1 when
   the earphones are gone; a file that can't be played is skipped, leaving
   pb_error set for when nothing plays after it. */
static int pb_play_track(const char *path) {
    int16_t buf[1024 * 2];
    track t;
    int rc = 0;

    if (track_open(&t, path) != 0 ||
        snd_pcm_set_params(pb_pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                           (unsigned)t.channels, (unsigned)t.rate, 1, 500000) < 0) {
        dlog("play: cannot play %s", path);
        track_close(&t);
        pb_set_error("CAN'T PLAY");
        return 0;
    }
    pthread_mutex_lock(&pb_lock);
    pb_length_ms = t.length_ms;
    pthread_mutex_unlock(&pb_lock);
    for (;;) {
        pthread_mutex_lock(&pb_lock);
        while (pb_state == PB_PAUSED && !pb_stop_request && !pb_skip)
            pthread_cond_wait(&pb_resume_cv, &pb_lock);
        int done = pb_stop_request || pb_skip;
        pthread_mutex_unlock(&pb_lock);
        if (done) break;

        size_t n = track_read(&t, buf, 1024 * 2 / (size_t)t.channels);
        if (n == 0) {
            snd_pcm_drain(pb_pcm);   /* let the end be heard */
            break;
        }
        apply_volume(buf, n * (size_t)t.channels);
        snd_pcm_sframes_t w = snd_pcm_writei(pb_pcm, buf, n);
        if (w < 0 && snd_pcm_recover(pb_pcm, (int)w, 0) < 0) {
            pthread_mutex_lock(&pb_lock);
            int asked = pb_stop_request || pb_skip || pb_state == PB_PAUSED;  /* a drop, not a failure */
            pthread_mutex_unlock(&pb_lock);
            if (asked) continue;
            dlog("play: writei: %s", snd_strerror((int)w));
            pb_set_error("NO EARPHONES");
            rc = -1;
            break;
        }
    }
    track_close(&t);
    return rc;
}

/* The folder in music pb_dir is ("" for MUSIC_DIR itself), or NULL when it
   is not music. Called with pb_lock held. */
static const char *pb_music_folder(void) {
    size_t n = strlen(MUSIC_DIR);
    if (strncmp(pb_dir, MUSIC_DIR, n)) return NULL;
    if (pb_dir[n] == '/') return pb_dir + n + 1;
    return pb_dir[n] ? NULL : "";
}

/* The first track, then in music the ones after it in its folder, until
   the list ends, stop is asked, or the earphones go. */
static void *pb_thread_main(void *arg) {
    (void)arg;
    char path[sizeof(pb_dir) + TRACK_NAME_MAX + 2];

    for (;;) {
        pthread_mutex_lock(&pb_lock);
        snprintf(path, sizeof(path), "%s/%s", pb_dir, pb_name);
        pthread_mutex_unlock(&pb_lock);

        int ok = pb_play_track(path) == 0;

        pthread_mutex_lock(&pb_lock);
        char next[TRACK_NAME_MAX + 1];
        int go_on = ok && !pb_stop_request && pb_music_folder() &&
                    neighbour(pb_dir, pb_name, pb_skip < 0 ? -1 : 1, next, sizeof(next));
        if (!go_on && ok && !pb_stop_request && pb_skip < 0) {   /* back from the first: it again */
            snprintf(next, sizeof(next), "%s", pb_name);
            go_on = 1;
        }
        if (go_on) {
            snprintf(pb_name, sizeof(pb_name), "%s", next);
            /* A skip while paused plays. A pause in the track's last moments
               (it ends the drain) stays: the next track waits for resume. */
            if (pb_skip) pb_state = PB_PLAYING;
            pb_skip = 0;
            pb_position_ms = pb_length_ms = 0;
            pb_play_start_mono_ms = mono_ms();
        }
        pthread_mutex_unlock(&pb_lock);
        if (!go_on) break;
    }

    pthread_mutex_lock(&pb_lock);
    if (pb_pcm)  { snd_pcm_drop(pb_pcm); snd_pcm_close(pb_pcm); pb_pcm = NULL; }
    pb_state = PB_IDLE;
    pb_stop_request = 0;
    pb_skip = 0;
    pb_position_ms = 0;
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

int audio_play(const char *dir, const char *name) {
    if (!audio_is_track(name)) return -1;

    /* Reap any previous playback thread, stopped or finished, before
       starting a new one. A no-op when nothing ever ran. */
    pb_join_thread();

    pthread_mutex_lock(&pb_lock);
    dlog("play: %s/%s", dir, name);
    /* plug converts the file's rate and channels to what the earphones take. */
    int err = snd_pcm_open(&pb_pcm, "plug:bluealsa", SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0) {
        dlog("play: no earphones (%s)", snd_strerror(err));
        pb_pcm = NULL;
        pb_error = "NO EARPHONES";
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }
    snprintf(pb_dir, sizeof(pb_dir), "%s", dir);
    snprintf(pb_name, sizeof(pb_name), "%s", name);
    pb_error = "";
    pb_position_ms = pb_length_ms = 0;
    pb_play_start_mono_ms = mono_ms();
    pb_stop_request = 0;
    pb_skip = 0;
    pb_state = PB_PLAYING;
    pthread_mutex_unlock(&pb_lock);

    if (pthread_create(&pb_thread_id, NULL, pb_thread_main, NULL) != 0) {
        pthread_mutex_lock(&pb_lock);
        if (pb_pcm)  { snd_pcm_close(pb_pcm); pb_pcm = NULL; }
        pb_thread_id = 0;
        pb_state = PB_IDLE;
        pthread_mutex_unlock(&pb_lock);
        return -1;
    }
    return 0;
}

void audio_play_skip(int step) {
    pthread_mutex_lock(&pb_lock);
    if (pb_state != PB_IDLE && pb_music_folder()) {
        pb_skip = step < 0 ? -1 : 1;
        pthread_cond_broadcast(&pb_resume_cv);
        if (pb_pcm) snd_pcm_drop(pb_pcm);
    }
    pthread_mutex_unlock(&pb_lock);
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
    pb_set_error("");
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

int audio_play_length_ms(void) {
    pthread_mutex_lock(&pb_lock);
    int64_t l = pb_state == PB_IDLE ? 0 : pb_length_ms;
    pthread_mutex_unlock(&pb_lock);
    return (int)l;
}

void audio_play_track(char *dir_out, size_t dir_size, char *folder_out, size_t folder_size,
                      char *name_out, size_t name_size, char *error_out, size_t error_size) {
    pthread_mutex_lock(&pb_lock);
    int idle = pb_state == PB_IDLE;
    const char *folder = pb_music_folder();
    snprintf(dir_out, dir_size, "%s", idle ? "" : folder ? "music" : "memos");
    snprintf(folder_out, folder_size, "%s", idle || !folder ? "" : folder);
    snprintf(name_out, name_size, "%s", idle ? "" : pb_name);
    snprintf(error_out, error_size, "%s", pb_error);
    pthread_mutex_unlock(&pb_lock);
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
static int rc_peak = 0;   /* the loudest sample since audio_record_level() */

static pthread_t       rc_thread_id = 0;
static int             rc_stop_request = 0;

static snd_pcm_t      *rc_pcm = NULL;
static FILE           *rc_file = NULL;
static uint32_t        rc_data_bytes = 0;
static uint32_t        rc_sample_rate = 48000;
static uint16_t        rc_channels = REC_CHANNELS_DEFAULT;

/* Elapsed clock — same model as playback. */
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
    int16_t buf[REC_PERIOD * 2]; /* up to 2 channels */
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

        /* Earphones can drop their microphone link with the stream still
           open; readi would then wait forever while the memo seems to record.
           No sound for 2 s ends the memo, keeping what came before. */
        if (snd_pcm_wait(rc_pcm, 2000) == 0) {
            pthread_mutex_lock(&rc_lock);
            int asked = rc_stop_request;
            pthread_mutex_unlock(&rc_lock);
            if (!asked) {
                failed = 1;
                dlog("rec: no sound for 2 s; the microphone was lost");
            }
            break;
        }
        snd_pcm_sframes_t n = snd_pcm_readi(rc_pcm, buf, REC_PERIOD);
        if (n < 0) {
            /* snd_pcm_recover handles EPIPE (overrun), ESTRPIPE (suspend),
               and EINTR. Anything else is fatal. */
            int rec = snd_pcm_recover(rc_pcm, (int)n, 0);
            if (rec < 0) {
                /* record_stop drops the PCM under a waiting readi: not a failure. */
                pthread_mutex_lock(&rc_lock);
                int asked = rc_stop_request;
                pthread_mutex_unlock(&rc_lock);
                if (!asked) {
                    failed = 1;
                    dlog("rec: readi: %s (unrecoverable)", snd_strerror((int)n));
                }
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

        int peak = 0;
        for (snd_pcm_sframes_t i = 0; i < n * rc_channels; i++)
            if (abs(buf[i]) > peak) peak = abs(buf[i]);
        pthread_mutex_lock(&rc_lock);
        if (peak > rc_peak) rc_peak = peak;
        pthread_mutex_unlock(&rc_lock);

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

int audio_record_elapsed_ms(void) {
    pthread_mutex_lock(&rc_lock);
    int64_t e = rc_state == RC_RECORDING ? mono_ms() - rc_record_start_mono_ms : 0;
    pthread_mutex_unlock(&rc_lock);
    return (int)e;
}

int audio_record_level(void) {
    pthread_mutex_lock(&rc_lock);
    int level = rc_peak * 100 / 32768;
    rc_peak = 0;
    pthread_mutex_unlock(&rc_lock);
    return level;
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
    mpg123_init();   /* needed before libmpg123 1.27; harmless after */
    mkdir(MEDIA_DIR, 0700);
    mkdir(MUSIC_DIR, 0700);
    mkdir(MEMOS_DIR, 0700);
    audio_buttons_start();
    return 0;
}

int audio_record_error(void) {
    pthread_mutex_lock(&rc_lock);
    int error = rc_failed;
    pthread_mutex_unlock(&rc_lock);
    return error;
}
