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

#include <stddef.h>

/* /data/media is the audio daemon's: music is copied in by scp, memos are
   recorded here. Storage's wipe empties it too. */
#ifndef MEDIA_DIR
#define MEDIA_DIR "/data/media"
#endif
#define MUSIC_DIR MEDIA_DIR "/music"
#define MEMOS_DIR MEDIA_DIR "/memos"

/* Longer names are not listed, so every list fits one IPC reply. */
#define TRACK_NAME_MAX 120

int audio_init(void);

/* A file that can be played: .mp3 or 16-bit .wav, no path, not hidden. */
int  audio_is_track(const char *name);

/* A folder of music: a real directory in MUSIC_DIR, no path, not hidden,
   short enough to list as "name/". One level: folders in it are not used. */
int  audio_is_folder(const char *name);

/* ── playback ── */

/* Play `name` in `dir` (MUSIC_DIR, a folder in it, or MEMOS_DIR); in music
   the next track in name order in the same folder follows. Stops any current playback first. Returns
   -1 if there are no earphones; a bad file shows in audio_play_track. */
int  audio_play(const char *dir, const char *name);

/* The next (1) or previous (-1) track, while music plays. Before the first is
   the first again; after the last, playing ends. */
void audio_play_skip(int step);

/* What is playing: dir "music", "memos" or "" when idle, its folder in
   music ("" for none), the track's name, and why playing last stopped early
   ("" if it didn't). */
void audio_play_track(char *dir_out, size_t dir_size, char *folder_out, size_t folder_size,
                      char *name_out, size_t name_size, char *error_out, size_t error_size);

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
int  audio_play_length_ms(void);   /* 0 when not known; an MP3's can be an estimate */

/* ── recording ── */

/* Start recording. Returns 0 on success, -1 if already recording or
   there is no microphone. */
int  audio_record_start(const char *path);

/* Stop recording and finalise the WAV header. */
int  audio_record_stop(void);
int  audio_record_error(void);

int  audio_is_recording(void);
int  audio_record_elapsed_ms(void);
int  audio_record_level(void);     /* the loudest since last asked, 0-100 */


/* The volume and earphone buttons, read on a thread of their own. */
void audio_buttons_start(void);

/* ── volume ── */
void audio_set_volume(int percent);
int  audio_get_volume(void);

#endif
