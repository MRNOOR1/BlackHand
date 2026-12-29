/* Earphones for ui.sh: linked into the real audio daemon with -Wl,--wrap, on
 * ALSA's null device (asound.conf). Playing takes as long as it should, and
 * the microphone hears a square wave, louder and louder. With the file
 * EARPHONES_GONE there, they are not connected. */
#include <alsa/asoundlib.h>
#include <unistd.h>

int __real_snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode);
int __wrap_snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode) {
    return access(EARPHONES_GONE, F_OK) == 0 ? -ENODEV : __real_snd_pcm_open(pcm, name, stream, mode);
}

static void take_the_time(snd_pcm_t *pcm, snd_pcm_uframes_t n) {
    snd_pcm_hw_params_t *p;
    unsigned rate = 0;
    snd_pcm_hw_params_alloca(&p);
    snd_pcm_hw_params_current(pcm, p);
    snd_pcm_hw_params_get_rate(p, &rate, NULL);
    usleep((useconds_t)(n * 1000000 / (rate ? rate : 8000)));
}

snd_pcm_sframes_t __wrap_snd_pcm_writei(snd_pcm_t *pcm, const void *buf, snd_pcm_uframes_t n) {
    (void)buf;
    take_the_time(pcm, n);
    return snd_pcm_state(pcm) == SND_PCM_STATE_SETUP ? -EBADFD : (snd_pcm_sframes_t)n;   /* dropped */
}

int __wrap_snd_pcm_wait(snd_pcm_t *pcm, int ms) { (void)pcm; (void)ms; return 1; }

snd_pcm_sframes_t __wrap_snd_pcm_readi(snd_pcm_t *pcm, void *buf, snd_pcm_uframes_t n) {
    static int loud;
    int16_t *s = buf;
    take_the_time(pcm, n);
    loud = loud >= 16000 ? 100 : loud * 5 / 4 + 100;
    for (snd_pcm_uframes_t i = 0; i < n; i++) s[i] = (int16_t)(i / 8 % 2 ? loud : -loud);
    return (snd_pcm_sframes_t)n;
}
