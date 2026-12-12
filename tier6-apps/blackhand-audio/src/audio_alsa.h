#ifndef AUDIO_ALSA_H
#define AUDIO_ALSA_H

/*
 * audio_alsa.h — daemon-owned audio engine.
 *
 * blackhand-audio is the sole owner of ALSA, the recording PID, the
 * playback thread, and the elapsed clock. The UI process never opens
 * a PCM device, never forks arecord/aplay/mpg123, and never tracks
 * playback position with its own timer — it just sends commands and
 * reads back what the daemon reports.
 *
 * Pause is REAL pause: the playback thread waits on a condvar. No
 * restart-from-zero. Playback and recording are the earphones'.
 */

int audio_init(void);

/* ── playback ── */

/* Start playing a WAV file. Stops any current playback first. Returns 0
   on success, -1 on error (no earphones, or no such file). */
int  audio_play_start(const char *path);

/* SIGSTOP-style pause: thread parks on a condvar, PCM buffer is dropped
   so audio stops immediately (not after the buffer drains). Returns 0
   on success, -1 if nothing is playing. */
int  audio_play_pause(void);

/* Resume from the byte offset where pause held. PCM is re-prepared
   so frames flow again. Returns 0 on success, -1 if not paused. */
int  audio_play_resume(void);

/* Stop playback entirely. Joins the thread, closes the PCM. */
int  audio_play_stop(void);


/* Status accessors — UI polls these via the status verb. */
int  audio_is_playing(void);
int  audio_is_paused(void);
int  audio_play_elapsed_ms(void);

/* ── recording ── */

/* Start recording. Returns 0 on success, -1 if already recording or
   there is no microphone. */
int  audio_record_start(const char *path);

/* Stop recording and finalise the WAV header. */
int  audio_record_stop(void);
int  audio_record_error(void);

int  audio_is_recording(void);


/* ── volume ── */
void audio_set_volume(int percent);
int  audio_get_volume(void);

#endif
