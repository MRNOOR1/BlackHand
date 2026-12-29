/* blackhand-ui: the phone's screens, drawn with notcurses inside the tmux
 * session bh (tier 2) at the panel's 30x17 text grid. One loop draws the
 * current screen, reads a key and hands it to that screen. */
#include <errno.h>
#include <locale.h>
#include <notcurses/notcurses.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ui.h"
#include "config.h"
#include "draw_utils.h"
#include "ipc.h"
#include "frame_renderer.h"
#include "services/pin_service.h"
#include "services/region_service.h"
#include "services/settings_service.h"
#include "services/theme_service.h"
#include "services/wifi_service.h"

/* The phone canvas, centred in the terminal (an SSH window may be bigger). */
static struct ncplane *create_phone_plane(struct ncplane *std) {
    unsigned term_rows, term_cols;
    ncplane_dim_yx(std, &term_rows, &term_cols);

    int target_rows = PHONE_SCREEN_ROWS;
    int target_cols = PHONE_COLS;

    if (target_rows > (int)term_rows) target_rows = (int)term_rows;
    if (target_cols > (int)term_cols) target_cols = (int)term_cols;

    int origin_y = ((int)term_rows - target_rows) / 2;
    int origin_x = ((int)term_cols - target_cols) / 2;
    if (origin_y < 0) origin_y = 0;
    if (origin_x < 0) origin_x = 0;

    struct ncplane_options opts = {
        .y    = origin_y,
        .x    = origin_x,
        .rows = target_rows,
        .cols = target_cols,
        .name = "phone",
    };

    return ncplane_create(std, &opts);
}

static uint32_t normalize_control_key(uint32_t key) {
    /* The keypad has six control keys, W S A D Q E, plus the number keys.
     * Letters are always controls: text is entered only through the number
     * keys (dial digits, multitap, PIN). They map onto logical actions:
     *
     *   W -> UP      S -> DOWN            (scroll / navigate)
     *   A -> PRIMARY (accept/answer/call/send/confirm)
     *   D -> SECONDARY (reject/end/delete/backspace -- destructive)
     *   Q -> SOFT_LEFT  (back / cancel / discard)
     *   E -> SOFT_RIGHT (open / new / save / options / next)
     *
     * F-key alternates are mapped too, so a host keyboard can drive the UI. */
    if (key == 'w' || key == 'W') return NCKEY_UP;
    if (key == 's' || key == 'S') return NCKEY_DOWN;
    if (key == 'a' || key == 'A') return KEY_ACTION_PRIMARY;
    if (key == 'd' || key == 'D') return KEY_ACTION_SECONDARY;
    if (key == 'q' || key == 'Q') return KEY_SOFT_LEFT_ACTION;
    if (key == 'e' || key == 'E') return KEY_SOFT_RIGHT_ACTION;

    if (key == KEY_BIND_SOFT_LEFT_ALT_1 ||
        key == KEY_BIND_SOFT_LEFT_ALT_2)  return KEY_SOFT_LEFT_ACTION;
    if (key == KEY_BIND_SOFT_RIGHT_ALT_1 ||
        key == KEY_BIND_SOFT_RIGHT_ALT_2) return KEY_SOFT_RIGHT_ACTION;
    if (key == KEY_BIND_ACTION_PRIMARY_ALT)   return KEY_ACTION_PRIMARY;
    if (key == KEY_BIND_ACTION_SECONDARY_ALT) return KEY_ACTION_SECONDARY;
    if (key == KEY_BIND_UP_ALT)   return NCKEY_UP;
    if (key == KEY_BIND_DOWN_ALT) return NCKEY_DOWN;
    return key;
}

static volatile sig_atomic_t shutdown_requested = 0;
static void request_shutdown(int sig) { (void)sig; shutdown_requested = 1; }

int main(void) {
    /* Started by the session with no shell, TERM may be unset, and
     * notcurses_init() fails without it; "linux" is the fbcon console. */
    setenv("TERM", "linux", 0);
    /* TERM=linux advertises only 8 colours: without truecolor notcurses
     * maps the muted greys onto the background and text disappears. */
    setenv("COLORTERM", "truecolor", 0);
    setlocale(LC_ALL, "");

    ipc_wait_ms = 4000;   /* the modem daemon says "busy" after 3 s */
    settings_service_init();
    pin_service_init();
    theme_service_init();

    struct notcurses_options nc_opts = {
        .flags = NCOPTION_SUPPRESS_BANNERS | NCOPTION_NO_QUIT_SIGHANDLERS,
    };
    struct notcurses *nc = notcurses_init(&nc_opts, NULL);
    if (!nc) {
        fprintf(stderr, "Notcurses init failed\n");
        return 1;
    }

    struct ncplane *std = notcurses_stdplane(nc);
    struct ncplane *phone = create_phone_plane(std);
    if (!phone) {
        notcurses_stop(nc);
        return 1;
    }

    screen_id current_screen = SCREEN_HOME;
    /* Redraw only after input or every 250 ms: the Pi composites the whole
     * framebuffer on every render, and a 30 fps idle redraw made the UI slow. */
    int     ui_dirty = 1;
    int     was_locked = 0;
    int64_t last_draw_ms = 0;
    bh_key_filter_t key_filter = {0};

    struct sigaction stop_action = {0};
    stop_action.sa_handler = request_shutdown;
    sigemptyset(&stop_action.sa_mask);
    sigaction(SIGTERM, &stop_action, NULL);
    sigaction(SIGINT, &stop_action, NULL);

    int64_t last_activity_ms = bh_now_ms();

    while (!shutdown_requested) {
        int64_t loop_ms = bh_now_ms();
        wifi_tick();
        region_tick();
        screen_id front = bh_screen_taking_over();
        if (front >= 0 && front != current_screen) {
            bh_notify_leave(current_screen);
            current_screen = front;
            ui_dirty = 1;
        }
        int prevent_lock = bh_any_screen_prevents_autolock();
        if (prevent_lock) last_activity_ms = loop_ms;

        /* Auto-lock after the screen timeout unless an active screen inhibits it. */
        int lock_seconds = settings_service_get_int(SETTINGS_KEY_TIMEOUT_SEC);
        if (lock_seconds > 0 && !prevent_lock &&
            loop_ms - last_activity_ms >= (int64_t)lock_seconds * 1000 &&
            !settings_service_get_bool(SETTINGS_KEY_HAND_WHITE)) {
            settings_service_set_bool(SETTINGS_KEY_HAND_WHITE, true);
            ui_dirty = 1;
        }

        int locked = settings_service_get_bool(SETTINGS_KEY_HAND_WHITE) ? 1 : 0;
        if (locked && !prevent_lock) {
            if (!was_locked || current_screen != SCREEN_HOME) {
                if (current_screen != SCREEN_HOME)
                    bh_notify_leave(current_screen);
                bh_notify_lock();
                current_screen = SCREEN_HOME;
                ui_dirty = 1;
            }
        }
        was_locked = locked;

        int64_t dnow_ms = bh_now_ms();
        if (ui_dirty || dnow_ms - last_draw_ms >= 250) {
            ui_dirty     = 0;
            last_draw_ms = dnow_ms;

            /* Night mode may only load once storage answers, after start-up. */
            theme_service_sync_from_settings();
            draw_frame(phone);
            if (current_screen == SCREEN_HOME) {
                screen_home_draw(phone);
            } else if (current_screen == SCREEN_SETTINGS) {
                screen_settings_draw(phone);
            } else {
                const bh_screen_t *s = bh_screen_get(current_screen);
                if (s && s->draw) s->draw(phone);
                else screen_home_draw(phone);
            }

            if (settings_service_save_failed())
                ghost_text(phone, PHONE_SCREEN_ROWS - 4, CONTENT_COL,
                           theme_destruct_text(), "SETTINGS NOT SAVED");

            notcurses_render(nc);
        }

        ncinput ni;
        struct timespec timeout = { .tv_sec = 0, .tv_nsec = 33000000L };
        uint32_t key = notcurses_get(nc, &timeout, &ni);

        if (key == (uint32_t)-1) {
            if (shutdown_requested || feof(stdin)) break;
            struct timespec backoff = {0, 33000000L};
            nanosleep(&backoff, NULL);
            continue;
        }
        if (key == 0) {
            /* Some backends return immediately instead of waiting the timeout. */
            int64_t spent = bh_now_ms() - loop_ms;
            if (spent < 33) {
                struct timespec rest = {0, (long)(33 - spent) * 1000000L};
                nanosleep(&rest, NULL);
            }
            continue;
        }
        ui_dirty = 1;

        key = normalize_control_key(key);
        int64_t now_ms = bh_now_ms();
        if (!bh_should_dispatch_key(&key_filter, key, (int)ni.evtype, now_ms))
            continue;
        last_activity_ms = now_ms;

        if (key == NCKEY_RESIZE) {
            ncplane_destroy(phone);
            phone = create_phone_plane(std);
            if (!phone) break;
            continue;
        }

        screen_id prev_screen = current_screen;
        if (current_screen == SCREEN_HOME) {
            current_screen = screen_home_input(key);
        } else if (current_screen == SCREEN_SETTINGS) {
            current_screen = screen_settings_input(key);
        } else {
            const bh_screen_t *s = bh_screen_get(current_screen);
            if (s && s->input) current_screen = s->input(key);
            else current_screen = SCREEN_HOME;
        }

        if (prev_screen != current_screen)
            bh_notify_leave(prev_screen);

        if (screen_settings_take_poweroff_request()) {
#ifdef __linux__
            /* PID 1 (blackhand-init) powers off on SIGUSR2. */
            if (kill(1, SIGUSR2) == 0) shutdown_requested = 1;
            else screen_settings_poweroff_failed();
#else
            screen_settings_poweroff_failed();
#endif
        }
    }

    ncplane_destroy(phone);
    notcurses_stop(nc);
    return 0;
}
