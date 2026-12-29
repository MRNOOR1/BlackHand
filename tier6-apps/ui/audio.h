/* What the MUSIC and MEMOS screens share: the audio daemon's status, and the
 * line that shows how far a track is. */
#ifndef BH_AUDIO_H
#define BH_AUDIO_H

#include <notcurses/notcurses.h>

typedef struct {
    int  reachable, paused, recording, record_error;
    int  elapsed_ms, length_ms;       /* the track playing; length 0: not known */
    int  record_ms, level;            /* the loudest sound since last asked, 0-100 */
    int  volume;
    char music[121], folder[121];     /* the music track playing, "" if none, and its folder */
    char memo[121];                   /* or the memo playing */
    char error[32];                   /* why playing stopped */
} audio_status_t;

/* The status, asked again when it is older than max_age_ms. */
const audio_status_t *audio_status(int max_age_ms);
/* One request; name and folder may be NULL. 0 or -1. The next status is new. */
int  audio_call(const char *method, const char *name, const char *folder);

/* "1:12 ██████░░░░░░░░░░ 3:21" */
void audio_progress(struct ncplane *n, int row, int width, const audio_status_t *s);
void audio_bar(struct ncplane *n, int row, int col, int width, int done, int total);

#endif
