/* The volume buttons (gpio-keys) and the earphones' buttons drive the
 * player. bluetoothd turns AVRCP button presses into an input device
 * through uinput, which comes and goes with the earphones, so /dev/input is
 * looked at again every 2 s. Nothing grabs a device: other readers still
 * get every key. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "audio_alsa.h"

#define MAX_INPUTS 8

/* Volume keys repeat while held (value 2); the others act once. */
static void act(int code, int value) {
    if (code == KEY_VOLUMEUP)   audio_set_volume(audio_get_volume() + 10);
    if (code == KEY_VOLUMEDOWN) audio_set_volume(audio_get_volume() - 10);
    if (value != 1) return;
    if (code == KEY_PLAYPAUSE || code == KEY_PLAYCD || code == KEY_PAUSECD)
        if (audio_play_pause() != 0) audio_play_resume();
    if (code == KEY_STOPCD)        audio_play_stop();
    if (code == KEY_NEXTSONG)      audio_play_skip(1);
    if (code == KEY_PREVIOUSSONG)  audio_play_skip(-1);
}

static void *buttons_main(void *arg) {
    (void)arg;
    struct pollfd fds[MAX_INPUTS];
    char names[MAX_INPUTS][32];
    int n = 0;

    for (;;) {
        DIR *d = opendir("/dev/input");
        struct dirent *e;
        while (d && n < MAX_INPUTS && (e = readdir(d))) {
            int known = strncmp(e->d_name, "event", 5) != 0 || strlen(e->d_name) >= sizeof(names[0]);
            for (int i = 0; i < n && !known; i++) known = !strcmp(names[i], e->d_name);
            if (known) continue;
            char path[300];
            snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
            int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (fd < 0) continue;
            fds[n] = (struct pollfd){ .fd = fd, .events = POLLIN };
            snprintf(names[n++], sizeof(names[0]), "%s", e->d_name);
        }
        if (d) closedir(d);

        if (poll(fds, (nfds_t)n, 2000) <= 0) continue;
        for (int i = 0; i < n; i++) {
            struct input_event ev;
            ssize_t r = 0;
            if (!fds[i].revents) continue;
            while ((r = read(fds[i].fd, &ev, sizeof(ev))) == (ssize_t)sizeof(ev))
                if (ev.type == EV_KEY && ev.value >= 1) act(ev.code, ev.value);
            if (r < 0 && errno == EAGAIN) continue;
            close(fds[i].fd);   /* gone: the earphones went away */
            fds[i] = fds[--n];
            memcpy(names[i], names[n], sizeof(names[0]));
            i--;
        }
    }
    return NULL;
}

void audio_buttons_start(void) {
    pthread_t t;
    if (pthread_create(&t, NULL, buttons_main, NULL) == 0) pthread_detach(t);
}
