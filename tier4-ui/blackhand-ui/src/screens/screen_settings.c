#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <notcurses/notcurses.h>
#include <openssl/crypto.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include "config.h"
#include "draw_utils.h"
#include "bh_skin.h"
#include "ui.h"
#include "services/settings_service.h"
#include "services/theme_service.h"
#include "services/pin_service.h"
#include "services/region_service.h"
#include "services/wifi_service.h"
#include "platform/hardware.h"
#include "ipc.h"
#include "ui-ipcs/storage_ipc.h"
#include "screens/screen_region.h"

#define MAX_SUBMENU_ITEMS 8
#ifndef DATA_DIR
#define DATA_DIR "/data"
#endif

typedef enum {
    SETT_MODE_MAIN,
    SETT_MODE_APPEARANCE,
    SETT_MODE_SECURITY,
    SETT_MODE_SOUND,
    SETT_MODE_INFO,
    SETT_MODE_PIN_ENTRY,
    SETT_MODE_WIPE_CONFIRM,
    SETT_MODE_WIPE_RESULT,
    SETT_MODE_POWEROFF_CONFIRM,
    SETT_MODE_RESTART_CONFIRM,
    SETT_MODE_CONNECTIVITY,
    SETT_MODE_REGION,
} settings_mode_t;

typedef struct {
    const char      *label;
    settings_mode_t  mode;
} main_item_t;

typedef enum {
    SEC_HAND_WHITE,
    SEC_WHITE_WIPE,
    SEC_UPDATE_PIN,
} security_item_t;

static const int TIMEOUT_STEPS[] = { 15, 30, 60, 120, 300, 600 };
#define TIMEOUT_STEP_COUNT ((int)(sizeof(TIMEOUT_STEPS) / sizeof(TIMEOUT_STEPS[0])))

static settings_mode_t mode = SETT_MODE_MAIN;
static int s_selected = 0;
static int s_sub_selected = 0;

static char pin_buf[8] = {0};
static int pin_len = 0;
static int pin_purpose = 0;   /* 0 = wipe verify, 1 = old PIN, 2 = new PIN, 3 = confirm new PIN */
static char pin_new_buf[8] = {0};
static char pin_old_buf[8] = {0};
static char pin_error[64] = {0};

static const char *s_power_request;   /* the command to run */
static int s_power_error = 0;

static int build_main_items(main_item_t *out, int max) {
    screen_id sub_ids[MAX_SUBMENU_ITEMS];
    const bh_screen_t *sub_descs[MAX_SUBMENU_ITEMS];
    int has_conn = bh_screens_for_mount(BH_MOUNT_SETTINGS_SUBMENU, sub_ids, sub_descs, MAX_SUBMENU_ITEMS) > 0;

    int n = 0;
    if (n < max) out[n++] = (main_item_t){ "APPEARANCE",  SETT_MODE_APPEARANCE };
    if (n < max) out[n++] = (main_item_t){ "SECURITY",    SETT_MODE_SECURITY };
    if (n < max) out[n++] = (main_item_t){ "SOUND",       SETT_MODE_SOUND };
    if (has_conn && n < max)
                 out[n++] = (main_item_t){ "CONNECTIVITY", SETT_MODE_CONNECTIVITY };
    if (n < max) out[n++] = (main_item_t){ "REGION",      SETT_MODE_REGION };
    if (n < max) out[n++] = (main_item_t){ "SYSTEM INFO", SETT_MODE_INFO };
    if (n < max) out[n++] = (main_item_t){ "RESTART",     SETT_MODE_RESTART_CONFIRM };
    if (n < max) out[n++] = (main_item_t){ "POWER OFF",   SETT_MODE_POWEROFF_CONFIRM };
    return n;
}

static void reset_pin_entry(void) {
    OPENSSL_cleanse(pin_buf, sizeof(pin_buf));
    pin_len = 0;
    pin_error[0] = '\0';
}

static void reset_all_pin_state(void) {
    reset_pin_entry();
    OPENSSL_cleanse(pin_old_buf, sizeof(pin_old_buf));
    OPENSSL_cleanse(pin_new_buf, sizeof(pin_new_buf));
}

void screen_settings_on_lock(void) {
    reset_all_pin_state();
    mode = SETT_MODE_MAIN;
    s_selected = 0;
    s_sub_selected = 0;
    s_power_error = 0;
}

static int truncate_logs(void) {
    const char *dir_path = "/var/log/blackhand";
    DIR *d = opendir(dir_path);
    if (!d) return (errno == ENOENT) ? 0 : -1;

    int rc = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        size_t len = strlen(de->d_name);
        if (len < 4 || strcmp(de->d_name + len - 4, ".log") != 0) continue;
        char path[256];
        if ((size_t)snprintf(path, sizeof(path), "%s/%s", dir_path, de->d_name) >= sizeof(path)) {
            rc = -1;
            continue;
        }
        int fd = open(path, O_WRONLY | O_TRUNC | O_NOFOLLOW);
        if (fd >= 0) {
            close(fd);
        } else if (errno != ENOENT && errno != EISDIR) {
            rc = -1;
        }
    }
    closedir(d);
    return rc;
}

/* Returns 1 if the wipe completed, 0 if anything was left behind: a caller
 * must tell the user, never report a wipe that half-happened. */
static int wipe_phone_data(void) {
    int wait = ipc_wait_ms;
    bh_run_pre_wipe();

    ipc_wait_ms = 0;   /* a card full of music takes a while: wait for the real answer */
    int all_ok = storage_ipc_wipe() == 0;
    if (bh_run_wipe() != 0) all_ok = 0;
    ipc_wait_ms = wait;
    if (truncate_logs() != 0) all_ok = 0;

    if (all_ok) {
        if (settings_service_reset_defaults() != 0) all_ok = 0;
        if (pin_service_reset() != 0) all_ok = 0;
    }
    theme_service_sync_from_settings();
    region_reload();
    return all_ok;
}

static void draw_main(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int footer = (int)rows - FOOTER_ROW_OFFSET;
    int width = INNER_WIDTH(cols);

    bh_header(phone, "SETTINGS");

    ghost_text(phone, CONTENT_START_ROW + 2, CONTENT_COL, theme_text_muted(),
               settings_service_get_bool(SETTINGS_KEY_NIGHT_MODE) ? "Night: ON" : "Night: OFF");

    main_item_t items[8];
    int count = build_main_items(items, 8);
    if (s_selected < 0) s_selected = 0;
    if (s_selected >= count) s_selected = count - 1;

    for (int i = 0; i < count; i++) {
        int row = CONTENT_START_ROW + 3 + i;
        if (row >= footer) break;
        bh_list_item(phone, row, CONTENT_COL, width, items[i].label, "", i == s_selected);
    }

    ghost_softkeys(phone, "[Back]", "[Open]");
}

static void draw_appearance(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int footer = (int)rows - FOOTER_ROW_OFFSET;
    int width = INNER_WIDTH(cols);

    bh_header(phone, "APPEARANCE");

    if (s_sub_selected < 0) s_sub_selected = 0;
    if (s_sub_selected > 1) s_sub_selected = 1;

    int row = CONTENT_START_ROW + 3;
    if (row < footer)
        bh_list_item(phone, row, CONTENT_COL, width, "DARK MODE",
                     settings_service_get_bool(SETTINGS_KEY_NIGHT_MODE) ? "ON" : "OFF",
                     s_sub_selected == 0);
    if (row + 1 < footer) {
        char tbuf[16];
        snprintf(tbuf, sizeof(tbuf), "%ds", settings_service_get_int(SETTINGS_KEY_TIMEOUT_SEC));
        bh_list_item(phone, row + 1, CONTENT_COL, width, "TIMEOUT",
                     tbuf, s_sub_selected == 1);
    }

    ghost_softkeys(phone, "[Back]", "[Select]");
}

/* Sets the media volume (-1: leaves it) and returns it, or -1 without the
 * audio daemon (tier 6), which keeps it: the volume buttons change it too. */
static int media_volume(int set) {
    static int volume = -1;
    static int64_t next_ms;
    if (set >= 0) {
        cJSON *p = cJSON_CreateObject();
        cJSON_AddNumberToObject(p, "volume", set);
        cJSON_Delete(ipc_call("audio", "volume", p, NULL));
        next_ms = 0;
    }
    if (bh_now_ms() >= next_ms) {
        cJSON *r = ipc_call("audio", "status", NULL, NULL), *v = cJSON_GetObjectItem(r, "volume");
        volume = cJSON_IsNumber(v) ? v->valueint : -1;
        cJSON_Delete(r);
        next_ms = bh_now_ms() + 1000;
    }
    return volume;
}

static void draw_sound(struct ncplane *phone) {
    static const char *const LEVELS[] = { "LOW", "MEDIUM", "HIGH" };
    unsigned cols;
    ncplane_dim_yx(phone, NULL, &cols);
    int width = INNER_WIDTH(cols), row = CONTENT_START_ROW + 3, media = media_volume(-1);
    char mbuf[16] = "-";

    bh_header(phone, "SOUND");
    bh_list_item(phone, row, CONTENT_COL, width, "SILENT",
                 settings_service_get_bool(SETTINGS_KEY_SILENT) ? "ON" : "OFF", s_sub_selected == 0);
    bh_list_item(phone, row + 1, CONTENT_COL, width, "RINGER",
                 LEVELS[settings_service_get_int(SETTINGS_KEY_RINGER) - 1], s_sub_selected == 1);
    if (media >= 0) snprintf(mbuf, sizeof(mbuf), "%d%%", media);
    bh_list_item(phone, row + 2, CONTENT_COL, width, "MEDIA", mbuf, s_sub_selected == 2);
    ghost_softkeys(phone, "[Back]", "[Select]");
}

static void draw_security(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int footer = (int)rows - FOOTER_ROW_OFFSET;
    int width = INNER_WIDTH(cols);

    bh_header(phone, "SECURITY");

    int total = 3;
    if (s_sub_selected >= total) s_sub_selected = total - 1;
    if (s_sub_selected < 0) s_sub_selected = 0;

    const char *sec_labels[] = { "HAND WHITE", "WHITE WIPE", "UPDATE PIN" };
    const char *sec_meta[]   = {
        settings_service_get_bool(SETTINGS_KEY_HAND_WHITE) ? "ON" : "OFF",
        "RUN", "OPEN",
    };

    for (int i = 0; i < total; i++) {
        int row = CONTENT_START_ROW + 3 + i;
        if (row >= footer) break;
        bh_list_item(phone, row, CONTENT_COL, width, sec_labels[i], sec_meta[i],
                     i == s_sub_selected);
    }

    ghost_softkeys(phone, "[Back]", "[Select]");
}

static void draw_connectivity(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int footer = (int)rows - FOOTER_ROW_OFFSET;
    int width = INNER_WIDTH(cols);

    bh_header(phone, "CONNECTIVITY");

    screen_id sub_ids[MAX_SUBMENU_ITEMS];
    const bh_screen_t *sub_descs[MAX_SUBMENU_ITEMS];
    int count = bh_screens_for_mount(BH_MOUNT_SETTINGS_SUBMENU, sub_ids, sub_descs, MAX_SUBMENU_ITEMS);
    if (count == 0) {
        ghost_text(phone, CONTENT_START_ROW + 3, CONTENT_COL, theme_text_muted(), "NONE");
        ghost_softkeys(phone, "[Back]", "");
        return;
    }
    if (s_sub_selected < 0) s_sub_selected = 0;
    if (s_sub_selected >= count) s_sub_selected = count - 1;

    for (int i = 0; i < count; i++) {
        int row = CONTENT_START_ROW + 3 + i;
        if (row >= footer) break;
        bh_list_item(phone, row, CONTENT_COL, width, sub_descs[i]->name, "OPEN", i == s_sub_selected);
    }
    ghost_softkeys(phone, "[Back]", "[Open]");
}

static void read_build_id(char *version, size_t version_size, char *built, size_t built_size) {
    char line[64], tier[8] = "-", commit[32] = "", date[11] = "-";
    FILE *f = fopen("/etc/blackhand/build-id", "r");
    while (f && fgets(line, sizeof(line), f)) {
        sscanf(line, "tier=%7s", tier);
        sscanf(line, "commit=%31s", commit);
        sscanf(line, "built=%10s", date);
    }
    if (f) fclose(f);
    snprintf(version, version_size, "T%s %s", tier, commit);
    snprintf(built, built_size, "%s", date);
}

static void draw_info(struct ncplane *phone) {
    static char version[48], built[16], ip[16], space[16];
    static int64_t next_ms;
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    char shown[64];

    if (bh_now_ms() >= next_ms) {
        struct statvfs v;
        next_ms = bh_now_ms() + 2000;
        read_build_id(version, sizeof(version), built, sizeof(built));
        snprintf(ip, sizeof(ip), "%s", wifi_status().ip);
        if (statvfs(DATA_DIR, &v) == 0)
            snprintf(space, sizeof(space), "%.1f GB", (double)v.f_bavail * (double)v.f_frsize / 1e9);
        else
            snprintf(space, sizeof(space), "-");
    }
    bh_header(phone, "SYSTEM INFO");
    bh_utf8_fit(shown, sizeof(shown), version, INNER_WIDTH(cols) - 12);

    int row = CONTENT_START_ROW + 3;
    ghost_label_value(phone, row,     CONTENT_COL, CONTENT_COL + 12, "MODEL", "BlackHand OS");
    ghost_label_value(phone, row + 1, CONTENT_COL, CONTENT_COL + 12, "PLATFORM", "CM4");
    ghost_label_value(phone, row + 2, CONTENT_COL, CONTENT_COL + 12, "VERSION", shown);
    ghost_label_value(phone, row + 3, CONTENT_COL, CONTENT_COL + 12, "BUILT", built);
    ghost_label_value(phone, row + 4, CONTENT_COL, CONTENT_COL + 12, "ADDRESS", ip[0] ? ip : "-");
    ghost_label_value(phone, row + 5, CONTENT_COL, CONTENT_COL + 12, "FREE", space);
    battery_status_t b = hardware_get_battery();
    snprintf(shown, sizeof(shown), "%d%%%s", b.percent, b.charging ? " CHARGING" : "");
    ghost_label_value(phone, row + 6, CONTENT_COL, CONTENT_COL + 12, "BATTERY", b.percent < 0 ? "-" : shown);

    ghost_softkeys(phone, "[Back]", "");
}

static void draw_pin_entry(struct ncplane *phone) {
    int top = 0, left = 0;
    ghost_popup_box(phone, SETTINGS_PIN_POPUP_WIDTH, SETTINGS_PIN_POPUP_HEIGHT, &top, &left);

    const char *title = "ENTER PIN";
    if (pin_purpose == 1) title = "CURRENT PIN";
    else if (pin_purpose == 2) title = "NEW PIN";
    else if (pin_purpose == 3) title = "CONFIRM PIN";

    ghost_text(phone, top + UI_POPUP_TITLE_ROW_OFFSET, left + UI_POPUP_TEXT_INSET_X, theme_text_primary(), title);

    char dots[8] = "----";
    for (int i = 0; i < pin_len && i < 4; i++) dots[i] = '*';
    ghost_text(phone, top + UI_POPUP_INPUT_ROW_OFFSET, left + 10, theme_text_primary(), dots);

    const char *err = NULL;
    char live_err[32];
    if (pin_purpose == 0 || pin_purpose == 1) {
        if (!pin_service_ready()) {
            err = "STORAGE UNAVAILABLE";
        } else {
            int lockout = pin_service_lockout_remaining_sec();
            if (lockout > 0) {
                snprintf(live_err, sizeof(live_err), "LOCKED %ds", lockout);
                err = live_err;
            } else {
                if (strncmp(pin_error, "LOCKED ", 7) == 0) pin_error[0] = '\0';
                if (pin_error[0]) err = pin_error;
            }
        }
    } else if (pin_error[0]) {
        err = pin_error;
    }
    if (err) {
        ghost_text(phone, top + UI_POPUP_HINT_ROW_OFFSET, left + UI_POPUP_TEXT_INSET_X,
                   theme_destruct_text(), err);
    }

    ghost_softkeys(phone, "[Cancel]", "");
}

static void draw_wipe_confirm(struct ncplane *phone) {
    bh_header(phone, "WIPE PRIVATE DATA");
    ghost_text(phone, CONTENT_START_ROW + 2, CONTENT_COL, theme_text_muted(), "Notes, media, calls, SMS");
    ghost_text(phone, CONTENT_START_ROW + 3, CONTENT_COL, theme_text_muted(), "Contacts, Settings and PIN");
    ghost_text(phone, CONTENT_START_ROW + 6, CONTENT_COL, theme_destruct_text(), "[A] YES");
    ghost_text(phone, CONTENT_START_ROW + 6, CONTENT_COL + 11, theme_text_muted(), "[Q] NO");
    ghost_softkeys(phone, NULL, NULL);
}

/* Shown when the wipe stopped partway, so the user never assumes a clean
 * wipe that half-happened. */
static void draw_wipe_result(struct ncplane *phone) {
    int top = 0, left = 0;
    ghost_popup_box(phone, SETTINGS_PIN_POPUP_WIDTH, SETTINGS_PIN_POPUP_HEIGHT, &top, &left);
    ghost_text(phone, top + UI_POPUP_TITLE_ROW_OFFSET, left + UI_POPUP_TEXT_INSET_X,
               theme_text_primary(), "WIPE INCOMPLETE");
    ghost_text(phone, top + UI_POPUP_INPUT_ROW_OFFSET, left + UI_POPUP_TEXT_INSET_X,
               theme_text_muted(), "some data remains");
    ghost_softkeys(phone, "", "[OK]");
}

void screen_settings_draw(struct ncplane *phone) {
    switch (mode) {
        case SETT_MODE_MAIN:         draw_main(phone); break;
        case SETT_MODE_APPEARANCE:   draw_appearance(phone); break;
        case SETT_MODE_SECURITY:     draw_security(phone); break;
        case SETT_MODE_SOUND:        draw_sound(phone); break;
        case SETT_MODE_INFO:         draw_info(phone); break;
        case SETT_MODE_CONNECTIVITY: draw_connectivity(phone); break;
        case SETT_MODE_REGION:       screen_region_draw(phone); break;
        case SETT_MODE_PIN_ENTRY:
            draw_security(phone);
            draw_pin_entry(phone);
            break;
        case SETT_MODE_POWEROFF_CONFIRM:
        case SETT_MODE_RESTART_CONFIRM:
            ghost_confirm_popup(phone, s_power_error ? "FAILED. TRY AGAIN?"
                                : mode == SETT_MODE_RESTART_CONFIRM ? "RESTART?" : "POWER OFF?", 1);
            break;
        case SETT_MODE_WIPE_CONFIRM:
            draw_wipe_confirm(phone);
            break;
        case SETT_MODE_WIPE_RESULT:
            draw_security(phone);
            draw_wipe_result(phone);
            break;
    }
}

static screen_id handle_pin_input(uint32_t key) {
    switch (key) {
        case KEY_SOFT_LEFT_ACTION:          /* Q = cancel */
            reset_all_pin_state();
            mode = SETT_MODE_SECURITY;
            return SCREEN_SETTINGS;
        case KEY_ACTION_SECONDARY:          /* D = backspace */
        case NCKEY_BACKSPACE:
        case 127:
            if (pin_len > 0) {
                pin_len--;
                pin_buf[pin_len] = '\0';
            }
            pin_error[0] = '\0';
            return SCREEN_SETTINGS;
        default:
            if (key >= '0' && key <= '9') {
                pin_error[0] = '\0';
                if (pin_len < 4) {
                    pin_buf[pin_len++] = (char)key;
                    pin_buf[pin_len] = '\0';
                }
                if (pin_len == 4) {
                    if (pin_purpose == 0) {
                        if (pin_service_verify(pin_buf)) {
                            reset_pin_entry();
                            mode = SETT_MODE_WIPE_CONFIRM;
                        } else {
                            pin_format_failure(pin_error, sizeof(pin_error));
                            OPENSSL_cleanse(pin_buf, sizeof(pin_buf));
                            pin_len = 0;
                        }
                    } else if (pin_purpose == 1) {
                        if (pin_service_verify(pin_buf)) {
                            memcpy(pin_old_buf, pin_buf, sizeof(pin_old_buf));
                            reset_pin_entry();
                            pin_purpose = 2;
                        } else {
                            pin_format_failure(pin_error, sizeof(pin_error));
                            OPENSSL_cleanse(pin_buf, sizeof(pin_buf));
                            pin_len = 0;
                        }
                    } else if (pin_purpose == 2) {
                        memcpy(pin_new_buf, pin_buf, 5);
                        reset_pin_entry();
                        pin_purpose = 3;
                    } else if (pin_purpose == 3) {
                        if (strcmp(pin_buf, pin_new_buf) == 0) {
                            if (pin_service_update(pin_old_buf, pin_new_buf) != 0) {
                                snprintf(pin_error, sizeof(pin_error), "PIN SAVE FAILED");
                                OPENSSL_cleanse(pin_buf, sizeof(pin_buf));
                                pin_len = 0;
                                return SCREEN_SETTINGS;
                            }
                            reset_all_pin_state();
                            mode = SETT_MODE_SECURITY;
                        } else {
                            snprintf(pin_error, sizeof(pin_error), "PINS DON'T MATCH");
                            OPENSSL_cleanse(pin_buf, sizeof(pin_buf));
                            OPENSSL_cleanse(pin_new_buf, sizeof(pin_new_buf));
                            pin_len = 0;
                            pin_purpose = 2;
                        }
                    }
                }
            }
            return SCREEN_SETTINGS;
    }
}

static int next_timeout_step(int cur) {
    for (int i = 0; i < TIMEOUT_STEP_COUNT; i++) {
        if (TIMEOUT_STEPS[i] > cur) return TIMEOUT_STEPS[i];
    }
    return TIMEOUT_STEPS[0];
}

screen_id screen_settings_input(uint32_t key) {
    if (mode == SETT_MODE_POWEROFF_CONFIRM || mode == SETT_MODE_RESTART_CONFIRM) {
        if (key == KEY_ACTION_PRIMARY || key == NCKEY_ENTER || key == '\n')
            s_power_request = mode == SETT_MODE_RESTART_CONFIRM ? "reboot" : "poweroff";
        if (key == KEY_SOFT_LEFT_ACTION) mode = SETT_MODE_MAIN;
        return SCREEN_SETTINGS;
    }

    if (mode == SETT_MODE_PIN_ENTRY) {
        return handle_pin_input(key);
    }

    if (mode == SETT_MODE_WIPE_RESULT) {
        switch (key) {
            case NCKEY_ENTER:
            case '\n':
            case KEY_SOFT_LEFT_ACTION:
            case KEY_SOFT_RIGHT_ACTION:
            case KEY_ACTION_PRIMARY:
            case KEY_ACTION_SECONDARY:
                mode = SETT_MODE_MAIN;
                s_selected = 0;
                return SCREEN_HOME;
            default:
                return SCREEN_SETTINGS;
        }
    }

    if (mode == SETT_MODE_WIPE_CONFIRM) {
        switch (key) {
            case NCKEY_ENTER:
            case '\n':
            case KEY_ACTION_PRIMARY:         /* A = confirm wipe */
                if (wipe_phone_data() == 0) {
                    mode = SETT_MODE_WIPE_RESULT;
                    return SCREEN_SETTINGS;
                }
                mode = SETT_MODE_MAIN;
                s_selected = 0;
                return SCREEN_HOME;
            case KEY_SOFT_LEFT_ACTION:       /* Q = cancel */
                mode = SETT_MODE_SECURITY;
                return SCREEN_SETTINGS;
            default:
                return SCREEN_SETTINGS;
        }
    }

    if (mode == SETT_MODE_APPEARANCE) {
        switch (key) {
            case NCKEY_UP:
                if (s_sub_selected > 0) s_sub_selected--;
                return SCREEN_SETTINGS;
            case NCKEY_DOWN:
                if (s_sub_selected < 1) s_sub_selected++;
                return SCREEN_SETTINGS;
            case NCKEY_ENTER:
            case '\n':
            case KEY_SOFT_RIGHT_ACTION:      /* E = select / toggle */
            case KEY_ACTION_PRIMARY:         /* A = select / toggle */
                if (s_sub_selected == 0) {
                    settings_service_toggle_by_key(SETTINGS_KEY_NIGHT_MODE);
                    theme_service_sync_from_settings();
                } else {
                    int cur = settings_service_get_int(SETTINGS_KEY_TIMEOUT_SEC);
                    settings_service_set_int(SETTINGS_KEY_TIMEOUT_SEC, next_timeout_step(cur));
                }
                return SCREEN_SETTINGS;
            case KEY_ACTION_SECONDARY:       /* D = reset to default */
                if (s_sub_selected == 0) {
                    settings_service_set_bool(SETTINGS_KEY_NIGHT_MODE,
                                              SETTINGS_DEFAULT_NIGHT_MODE);
                    theme_service_sync_from_settings();
                } else {
                    settings_service_set_int(SETTINGS_KEY_TIMEOUT_SEC, SETTINGS_DEFAULT_TIMEOUT_SEC);
                }
                return SCREEN_SETTINGS;
            case KEY_SOFT_LEFT_ACTION:       /* Q = back a level */
                mode = SETT_MODE_MAIN;
                s_sub_selected = 0;
                return SCREEN_SETTINGS;
            default:
                return SCREEN_SETTINGS;
        }
    }

    if (mode == SETT_MODE_SOUND) {
        int media = media_volume(-1);
        switch (key) {
            case NCKEY_UP:
                if (s_sub_selected > 0) s_sub_selected--;
                return SCREEN_SETTINGS;
            case NCKEY_DOWN:
                if (s_sub_selected < 2) s_sub_selected++;
                return SCREEN_SETTINGS;
            case NCKEY_ENTER:
            case '\n':
            case KEY_SOFT_RIGHT_ACTION:      /* E = the next value */
            case KEY_ACTION_PRIMARY:         /* A = the next value */
                if (s_sub_selected == 0)
                    settings_service_toggle_by_key(SETTINGS_KEY_SILENT);
                else if (s_sub_selected == 1)
                    settings_service_set_int(SETTINGS_KEY_RINGER,
                                             settings_service_get_int(SETTINGS_KEY_RINGER) % 3 + 1);
                else if (media >= 0)
                    media_volume(media >= 100 ? 0 : media >= 90 ? 100 : media + 10);
                return SCREEN_SETTINGS;
            case KEY_SOFT_LEFT_ACTION:       /* Q = back a level */
                mode = SETT_MODE_MAIN;
                s_sub_selected = 0;
                return SCREEN_SETTINGS;
            default:
                return SCREEN_SETTINGS;
        }
    }

    if (mode == SETT_MODE_SECURITY) {
        switch (key) {
            case NCKEY_UP:
                if (s_sub_selected > 0) s_sub_selected--;
                return SCREEN_SETTINGS;
            case NCKEY_DOWN:
                if (s_sub_selected < 2) s_sub_selected++;
                return SCREEN_SETTINGS;
            case NCKEY_ENTER:
            case '\n':
            case KEY_SOFT_RIGHT_ACTION:      /* E = enter submenu / select */
            case KEY_ACTION_PRIMARY:         /* A = select / toggle */
                if (s_sub_selected == SEC_HAND_WHITE) {
                    settings_service_toggle_by_key(SETTINGS_KEY_HAND_WHITE);
                    theme_service_sync_from_settings();
                } else if (s_sub_selected == SEC_WHITE_WIPE) {
                    reset_all_pin_state();
                    pin_purpose = 0;
                    mode = SETT_MODE_PIN_ENTRY;
                } else if (s_sub_selected == SEC_UPDATE_PIN) {
                    reset_all_pin_state();
                    pin_purpose = 1;
                    mode = SETT_MODE_PIN_ENTRY;
                }
                return SCREEN_SETTINGS;
            case KEY_SOFT_LEFT_ACTION:       /* Q = back a level */
                mode = SETT_MODE_MAIN;
                s_sub_selected = 0;
                return SCREEN_SETTINGS;
            default:
                return SCREEN_SETTINGS;
        }
    }

    if (mode == SETT_MODE_CONNECTIVITY) {
        screen_id sub_ids[MAX_SUBMENU_ITEMS];
        const bh_screen_t *sub_descs[MAX_SUBMENU_ITEMS];
        int count = bh_screens_for_mount(BH_MOUNT_SETTINGS_SUBMENU, sub_ids, sub_descs, MAX_SUBMENU_ITEMS);
        switch (key) {
            case NCKEY_UP:
                if (s_sub_selected > 0) s_sub_selected--;
                return SCREEN_SETTINGS;
            case NCKEY_DOWN:
                if (s_sub_selected < count - 1) s_sub_selected++;
                return SCREEN_SETTINGS;
            case NCKEY_ENTER:
            case '\n':
            case KEY_SOFT_RIGHT_ACTION:
            case KEY_ACTION_PRIMARY:
                if (count > 0 && s_sub_selected >= 0 && s_sub_selected < count)
                    return sub_ids[s_sub_selected];
                return SCREEN_SETTINGS;
            case KEY_SOFT_LEFT_ACTION:
                mode = SETT_MODE_MAIN;
                s_sub_selected = 0;
                return SCREEN_SETTINGS;
            default:
                return SCREEN_SETTINGS;
        }
    }

    if (mode == SETT_MODE_REGION) {
        if (!screen_region_input(key)) mode = SETT_MODE_MAIN;
        return SCREEN_SETTINGS;
    }

    if (mode == SETT_MODE_INFO) {
        if (key == KEY_SOFT_LEFT_ACTION) {
            mode = SETT_MODE_MAIN;
        }
        return SCREEN_SETTINGS;
    }

    main_item_t items[8];
    int count = build_main_items(items, 8);
    if (s_selected < 0) s_selected = 0;
    if (s_selected >= count) s_selected = count - 1;

    switch (key) {
        case NCKEY_UP:
            if (s_selected > 0) s_selected--;
            return SCREEN_SETTINGS;
        case NCKEY_DOWN:
            if (s_selected < count - 1) s_selected++;
            return SCREEN_SETTINGS;
        case NCKEY_ENTER:
        case '\n':
        case KEY_SOFT_RIGHT_ACTION:      /* E = enter submenu */
        case KEY_ACTION_PRIMARY:         /* A = select */
            s_sub_selected = 0;
            mode = items[s_selected].mode;
            if (mode == SETT_MODE_REGION) screen_region_open();
            s_power_error = 0;
            return SCREEN_SETTINGS;
        case KEY_SOFT_LEFT_ACTION:       /* Q = back a level (to Home) */
            return SCREEN_HOME;
        default:
            return SCREEN_SETTINGS;
    }
}

const char *screen_settings_take_power_request(void) {
    const char *command = s_power_request; s_power_request = NULL; return command;
}
void screen_settings_power_failed(void) { s_power_error = 1; }
