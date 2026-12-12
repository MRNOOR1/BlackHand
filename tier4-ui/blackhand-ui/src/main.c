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

#include "ui.h"
#include "config.h"
#include "draw_utils.h"
#include "frame_renderer.h"
#include "services/pin_service.h"
#include "services/settings_service.h"
#include "services/theme_service.h"

#ifdef BLACKHAND_BT
#include "bluetooth.h"
#endif
#ifdef BLACKHAND_APPS
#include "apps.h"
#endif
#ifdef BLACKHAND_PHONE
#include "phone.h"
#else
/* Without tier 7 there are no phone apps and no calls. */
static void phone_init(void) {}
static void phone_shutdown(void) {}
static int  phone_tick(screen_id *current, long now_ms) { (void)current; (void)now_ms; return 0; }
static void phone_screen_changed(screen_id prev, screen_id current) { (void)prev; (void)current; }
static int  phone_draw(screen_id current, struct ncplane *screen) { (void)current; (void)screen; return 0; }
static screen_id phone_input(screen_id current, uint32_t key) { (void)key; return current; }
static int  phone_call_live(void) { return 0; }
static int  phone_flush(void) { return 0; }
static int  phone_storage_error(void) { return 0; }
#endif

/* The phone canvas, centred in the terminal (an SSH window may be bigger). */
static struct ncplane *create_phone_plane(struct ncplane *std) {
    unsigned term_rows, term_cols;
    ncplane_dim_yx(std, &term_rows, &term_cols);

    int target_rows = PHONE_ROWS;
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

/* The screen the draw and input functions see, a child of the phone plane. */
static struct ncplane *create_screen_plane(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);

    struct ncplane_options opts = {
        .y    = 0,
        .x    = 0,
        .rows = (int)rows,
        .cols = (int)cols,
        .name = "screen",
    };
    return ncplane_create(phone, &opts);
}

static uint32_t normalize_control_key(uint32_t key) {
    /* The keypad has six control keys, W S A D Q E, plus the number keys.
     * Letters are always controls: text is entered only through the number
     * keys (dial digits, multitap, PIN). They map onto logical actions:
     *
     *   W → UP      S → DOWN            (scroll / navigate)
     *   A → PRIMARY (accept/answer/call/send/confirm)
     *   D → SECONDARY (reject/end/delete/backspace — destructive)
     *   Q → SOFT_LEFT  (back / cancel / discard)
     *   E → SOFT_RIGHT (open / new / save / options / next)
     *
     * Arrow, F-key and Enter bindings are alternates, so a host keyboard can
     * drive the UI too. Both cases, in case Shift or CapsLock is on. */
    if (key == 'w' || key == 'W') return NCKEY_UP;
    if (key == 's' || key == 'S') return NCKEY_DOWN;
    if (key == 'a' || key == 'A') return KEY_ACTION_PRIMARY;
    if (key == 'd' || key == 'D') return KEY_ACTION_SECONDARY;
    if (key == 'q' || key == 'Q') return KEY_SOFT_LEFT_ACTION;
    if (key == 'e' || key == 'E') return KEY_SOFT_RIGHT_ACTION;

    if (key == KEY_BIND_UP)     return NCKEY_UP;
    if (key == KEY_BIND_DOWN)   return NCKEY_DOWN;
    if (key == KEY_BIND_LEFT)   return NCKEY_LEFT;
    if (key == KEY_BIND_RIGHT)  return NCKEY_RIGHT;
    if (key == KEY_BIND_SELECT) return NCKEY_ENTER;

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

    settings_service_init();
    pin_service_init();
    theme_service_init();
    phone_init();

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
    struct ncplane *screen = create_screen_plane(phone);
    if (!screen) {
        ncplane_destroy(phone);
        notcurses_stop(nc);
        return 1;
    }

    screen_id current_screen = SCREEN_HOME;
    int tick = 0;
    /* Redraw only after input or every 250 ms: the Pi composites the whole
     * framebuffer on every render, and a 30 fps idle redraw made the UI slow. */
    int  ui_dirty = 1;
    long last_draw_ms = 0;
    uint32_t last_dispatch_key = 0;
    struct timespec last_dispatch_ts = {0};
    struct sigaction stop_action = {0};
    stop_action.sa_handler = request_shutdown;
    sigemptyset(&stop_action.sa_mask);
    sigaction(SIGTERM, &stop_action, NULL);
    sigaction(SIGINT, &stop_action, NULL);
    struct timespec activity_time;
    clock_gettime(CLOCK_MONOTONIC, &activity_time);
    long last_activity_ms = activity_time.tv_sec * 1000L + activity_time.tv_nsec / 1000000L;
    long last_flush_ms = last_activity_ms;

    while (!shutdown_requested) {
        struct timespec loop_time;
        clock_gettime(CLOCK_MONOTONIC, &loop_time);
        long loop_ms = loop_time.tv_sec * 1000L + loop_time.tv_nsec / 1000000L;
        /* Auto-lock after the screen timeout, never during a call. */
        int lock_seconds = settings_service_get_timeout_sec();
        if (lock_seconds > 0 && !phone_call_live() &&
            loop_ms - last_activity_ms >= lock_seconds * 1000L &&
            !settings_service_get_bool(SETTINGS_KEY_HAND_WHITE)) {
            settings_service_set_bool(SETTINGS_KEY_HAND_WHITE, true);
            ui_dirty = 1;
        }
        if (settings_service_get_bool(SETTINGS_KEY_HAND_WHITE) && !phone_call_live()) {
            current_screen = SCREEN_HOME;
        }
        if (loop_ms - last_flush_ms >= 5000) {
            phone_flush();
            last_flush_ms = loop_ms;
        }

        tick = (tick + 1) % 1000000;
        if (phone_tick(&current_screen, loop_ms)) ui_dirty = 1;

        struct timespec dnow;
        clock_gettime(CLOCK_MONOTONIC, &dnow);
        long dnow_ms = dnow.tv_sec * 1000L + dnow.tv_nsec / 1000000L;
        if (ui_dirty || dnow_ms - last_draw_ms >= 250) {
            ui_dirty     = 0;
            last_draw_ms = dnow_ms;

            /* Night mode may only load once storage answers, after start-up. */
            theme_service_sync_from_settings();
            draw_frame(screen, tick);
            switch (current_screen) {
                case SCREEN_HOME:       screen_home_draw(screen);       break;
                case SCREEN_SETTINGS:   screen_settings_draw(screen);   break;
#ifdef BLACKHAND_BT
                case SCREEN_BLUETOOTH:  screen_bluetooth_draw(screen);  break;
#endif
#ifdef BLACKHAND_APPS
                case SCREEN_NOTES:      screen_notes_draw(screen);      break;
                case SCREEN_MUSIC:      screen_music_draw(screen);      break;
                case SCREEN_MEMOS:      screen_memos_draw(screen);      break;
#endif
                default:
                    if (phone_draw(current_screen, screen)) break;
                    ghost_text(screen, 4, 3, COL_PLACEHOLDER, TEXT_COMING_SOON);
                    ghost_text(screen, 6, 3, COL_HINT,        TEXT_GO_HOME);
                    break;
            }

            if (settings_service_save_failed())
                ghost_text(screen, PHONE_SCREEN_ROWS - 3, CONTENT_COL, theme_destruct_text(), "SETTINGS NOT SAVED");
            if (phone_storage_error())
                ghost_text(screen, PHONE_SCREEN_ROWS - 3, CONTENT_COL, theme_destruct_border(), "COMM DATA NOT SAVED");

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
            struct timespec after; clock_gettime(CLOCK_MONOTONIC, &after);
            long spent = after.tv_sec * 1000L + after.tv_nsec / 1000000L - loop_ms;
            if (spent < 33) {
                struct timespec rest = {0, (33 - spent) * 1000000L};
                nanosleep(&rest, NULL);
            }
            continue;
        }
        ui_dirty = 1;

        key = normalize_control_key(key);
        if (key == 0) continue;

        /* Held W/S auto-repeat for list scrolling; other repeats are dropped. */
        if (ni.evtype == NCTYPE_REPEAT &&
            !(key == NCKEY_UP || key == NCKEY_DOWN)) {
            continue;
        }

        struct timespec now_ts;
        clock_gettime(CLOCK_MONOTONIC, &now_ts);
        long delta_ms = (now_ts.tv_sec - last_dispatch_ts.tv_sec) * 1000L +
                        (now_ts.tv_nsec - last_dispatch_ts.tv_nsec) / 1000000L;

        /* Some input stacks send both PRESS and RELEASE for one tap: keep
         * RELEASE (some keypads need it) but drop it right after the same
         * key's PRESS, and drop any same key repeated within 45 ms. */
        if (ni.evtype == NCTYPE_RELEASE && key == last_dispatch_key &&
            delta_ms >= 0 && delta_ms < 250) {
            continue;
        }
        if (key == last_dispatch_key && delta_ms >= 0 && delta_ms < 45) {
            continue;
        }
        last_activity_ms = now_ts.tv_sec * 1000L + now_ts.tv_nsec / 1000000L;
        last_dispatch_key = key;
        last_dispatch_ts = now_ts;

        if (key == NCKEY_RESIZE) {
            ncplane_destroy(phone);
            phone = create_phone_plane(std);
            if (!phone) break;
            screen = create_screen_plane(phone);
            if (!screen) {
                ncplane_destroy(phone);
                break;
            }
            continue;
        }

        screen_id prev_screen = current_screen;
        switch (current_screen) {
            case SCREEN_HOME:       current_screen = screen_home_input(key);       break;
            case SCREEN_SETTINGS:   current_screen = screen_settings_input(key);   break;
#ifdef BLACKHAND_BT
            case SCREEN_BLUETOOTH:  current_screen = screen_bluetooth_input(key);  break;
#endif
#ifdef BLACKHAND_APPS
            case SCREEN_NOTES:      current_screen = screen_notes_input(key);      break;
            case SCREEN_MUSIC:      current_screen = screen_music_input(key);      break;
            case SCREEN_MEMOS:      current_screen = screen_memos_input(key);      break;
#endif
            default: current_screen = phone_input(current_screen, key); break;
        }

        if (screen_settings_take_poweroff_request()) {
            int ok = phone_flush() == 0;
#ifdef __linux__
            /* PID 1 (blackhand-init) powers off on SIGUSR2. */
            if (ok && kill(1, SIGUSR2) == 0) shutdown_requested = 1;
            else screen_settings_poweroff_failed();
#else
            (void)ok;
            screen_settings_poweroff_failed();
#endif
        }

        phone_screen_changed(prev_screen, current_screen);
    }

    phone_flush();
    ncplane_destroy(phone);   /* and its child, the screen plane */
    notcurses_stop(nc);
    phone_shutdown();
    return 0;
}
