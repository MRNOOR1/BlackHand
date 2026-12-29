/* Host unit tests for Tier 4 helpers: multitap, key filter, UTF-8 sanitize/fit,
 * screen registry ordering, settings partial reset failure, and PIN cleanse. */
#include <assert.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ui.h"
#include "draw_utils.h"
#include "ipc.h"
#include "platform/hardware.h"
#include "services/multitap_service.h"
#include "services/pin_service.h"
#include "services/settings_service.h"
#include "ui-ipcs/storage_ipc.h"

/* Stubs required by ui.c when linked without screen_home.c. */
void screen_home_draw(struct ncplane *phone) { (void)phone; }
screen_id screen_home_input(uint32_t key) { (void)key; return SCREEN_HOME; }
void screen_home_on_lock(void) {}

/* Stubs required by screen_settings.c when linked without pin_service.c / storage_ipc.c. */
void pin_service_init(void) {}
bool pin_service_ready(void) { return true; }
bool pin_service_verify(const char *pin) { return pin && strcmp(pin, "0000") == 0; }
int pin_service_update(const char *old_pin, const char *new_pin) {
    (void)old_pin; (void)new_pin; return 0;
}
int pin_service_reset(void) { return 0; }
int pin_service_lockout_remaining_sec(void) { return 0; }
void pin_format_failure(char *buf, size_t size) {
    if (buf && size > 0) snprintf(buf, size, "WRONG PIN");
}
int storage_ipc_wipe(void) { return 0; }
int storage_ipc_settings_set_str(const char *group, const char *key, const char *value) {
    (void)group; (void)key; (void)value; return 0;
}

#include "../blackhand-ui/src/screens/screen_settings.c"

static void test_multitap(void)
{
    multitap_state mt;
    char buf[32] = "";
    multitap_init(&mt);

    /* '1' commits immediately so consecutive '1' presses produce "11" within 1s. */
    assert(multitap_apply_key(&mt, '1', 0, buf, sizeof(buf)) == 1);
    assert(strcmp(buf, "1") == 0);
    assert(multitap_apply_key(&mt, '1', 0, buf, sizeof(buf)) == 1);
    assert(strcmp(buf, "11") == 0);

    /* Every key '2'-'9' cycles through its letters to its digit and wraps. */
    static const struct {
        uint32_t key;
        const char *seq;
    } keys[] = {
        { '2', "abc2" },
        { '3', "def3" },
        { '4', "ghi4" },
        { '5', "jkl5" },
        { '6', "mno6" },
        { '7', "pqrs7" },
        { '8', "tuv8" },
        { '9', "wxyz9" },
    };
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        size_t slen = strlen(keys[k].seq);
        buf[0] = '\0';
        multitap_reset(&mt);
        for (size_t i = 0; i < slen; i++) {
            assert(multitap_apply_key(&mt, keys[k].key, 0, buf, sizeof(buf)) == 1);
            assert(buf[0] == keys[k].seq[i] && buf[1] == '\0');
        }
        assert(buf[0] == (char)keys[k].key);
        assert(multitap_apply_key(&mt, keys[k].key, 0, buf, sizeof(buf)) == 1);
        assert(buf[0] == keys[k].seq[0] && buf[1] == '\0');
    }

    puts("  ok   multitap: '1' immediate commit and '2'-'9' digit cycles");
}

static void test_key_filter(void)
{
    bh_key_filter_t f = {0};

    /* PRESS '1' at t=0 -> RELEASE '1' at t=300 drops release. */
    assert(bh_should_dispatch_key(&f, '1', NCTYPE_PRESS, 0) == 1);
    assert(bh_should_dispatch_key(&f, '1', NCTYPE_RELEASE, 300) == 0);

    /* 2-key rollover: PRESS '1', PRESS '2', RELEASE '1' -> RELEASE '1' dropped. */
    assert(bh_should_dispatch_key(&f, '1', NCTYPE_PRESS, 500) == 1);
    assert(bh_should_dispatch_key(&f, '2', NCTYPE_PRESS, 560) == 1);
    assert(bh_should_dispatch_key(&f, '1', NCTYPE_RELEASE, 600) == 0);

    /* REPEAT allowed for SECONDARY ('d'/'D'), BACKSPACE, UP, DOWN; dropped for others. */
    assert(bh_should_dispatch_key(&f, KEY_ACTION_SECONDARY, NCTYPE_REPEAT, 700) == 1);
    assert(bh_should_dispatch_key(&f, NCKEY_BACKSPACE, NCTYPE_REPEAT, 800) == 1);
    assert(bh_should_dispatch_key(&f, NCKEY_UP, NCTYPE_REPEAT, 900) == 1);
    assert(bh_should_dispatch_key(&f, NCKEY_DOWN, NCTYPE_REPEAT, 1000) == 1);
    assert(bh_should_dispatch_key(&f, KEY_ACTION_PRIMARY, NCTYPE_REPEAT, 1100) == 0);
    assert(bh_should_dispatch_key(&f, '1', NCTYPE_REPEAT, 1200) == 0);

    /* Release-only backend (never saw PRESS): RELEASE dispatches with 45 ms debounce. */
    bh_key_filter_t rel = {0};
    assert(bh_should_dispatch_key(&rel, NCKEY_DOWN, NCTYPE_RELEASE, 100) == 1);
    assert(bh_should_dispatch_key(&rel, NCKEY_DOWN, NCTYPE_RELEASE, 120) == 0);
    assert(bh_should_dispatch_key(&rel, NCKEY_DOWN, NCTYPE_RELEASE, 160) == 1);

    puts("  ok   key filter: release suppression, 2-key rollover, repeat");
}

static void test_utf8_sanitize_fit(void)
{
    char out[64];

    /* Strips C0/C1 controls, invalid UTF-8, and Unicode Cf BiDi/zero-width chars. */
    const char *dirty = "ab\x1b[2J\n\xC2\x85\xE2\x80\x8B\xE2\x80\xAE\xE2\x81\xA6\xEF\xBB\xBF\xFF" "cd\x7f";
    bh_sanitize(out, sizeof(out), dirty);
    assert(strcmp(out, "ab[2Jcd") == 0);

    /* max <= 0 clamps cleanly. */
    assert(bh_utf8_fit(out, sizeof(out), "hello", 0) == 0);
    assert(strcmp(out, "") == 0);
    assert(bh_utf8_fit(out, sizeof(out), "hello", -5) == 0);
    assert(strcmp(out, "") == 0);

    /* Multi-byte UTF-8 boundary: no mid-codepoint split. */
    bh_utf8_fit(out, sizeof(out), "caf\xC3\xA9", 4);
    assert(strcmp(out, "caf\xC3\xA9") == 0);
    bh_utf8_fit(out, sizeof(out), "caf\xC3\xA9", 3);
    assert(strcmp(out, "caf") == 0);

    /* Wide CJK U+4E2D ('中') and 4-byte emoji U+1F600 ('😀') clip cleanly by wcwidth(). */
    bh_utf8_fit(out, sizeof(out), "ab\xE4\xB8\xAD" "c", 3);
    assert(strcmp(out, "ab") == 0);
    bh_utf8_fit(out, sizeof(out), "ab\xE4\xB8\xAD" "c", 4);
    assert(strcmp(out, "ab\xE4\xB8\xAD") == 0);
    bh_utf8_fit(out, sizeof(out), "a\xF0\x9F\x98\x80" "b", 2);
    assert(strcmp(out, "a") == 0);
    bh_utf8_fit(out, sizeof(out), "a\xF0\x9F\x98\x80" "b", 3);
    assert(strcmp(out, "a\xF0\x9F\x98\x80") == 0);

    puts("  ok   bh_sanitize & bh_utf8_fit: Cc/Cf strip, wcwidth, UTF-8 boundaries");
}

static const char *const NAMES[] = { "NEW", "Ann", "Jack", "Jill", "kate", "Zoe" };
static const char *name_at(int i) { return NAMES[i]; }

static void test_jump(void)
{
    assert(multitap_jump('5', name_at, 6, 0) == 2);   /* to the first J */
    assert(multitap_jump('5', name_at, 6, 2) == 4);   /* again: to K, past the other J */
    assert(multitap_jump('5', name_at, 6, 4) == 2);   /* no L: to J again */
    assert(multitap_jump('5', name_at, 6, 5) == 2);   /* from below */
    assert(multitap_jump('8', name_at, 6, 3) == 3);   /* nobody there */
    assert(multitap_jump('a', name_at, 6, 3) == 3 && multitap_jump('1', name_at, 6, 3) == 3);
    assert(multitap_jump('5', name_at, 1, 0) == 0);
    puts("  ok   multitap_jump: letter by letter, around the end, stays when there's none");
}

static void test_battery_percent(void)
{
    assert(battery_percent(0) == 0 && battery_percent(3300) == 0);
    assert(battery_percent(3820) == 50 && battery_percent(4200) == 100);
    for (int mv = 3200; mv < 4300; mv++) assert(battery_percent(mv) <= battery_percent(mv + 1));
    puts("  ok   battery_percent: 0 to 100, never up as the voltage falls");
}

static void dummy_draw(struct ncplane *p) { (void)p; }
static screen_id dummy_input(uint32_t k) { (void)k; return SCREEN_HOME; }

static void test_screen_registry(void)
{
    static const bh_screen_t s_second = {
        .name = "SECOND", .order = 20, .mount = BH_MOUNT_HOME_MENU,
        .draw = dummy_draw, .input = dummy_input,
    };
    static const bh_screen_t s_first = {
        .name = "FIRST", .order = 10, .mount = BH_MOUNT_HOME_MENU,
        .draw = dummy_draw, .input = dummy_input,
    };
    static const bh_screen_t s_sub = {
        .name = "BT", .order = 5, .mount = BH_MOUNT_SETTINGS_SUBMENU,
        .draw = dummy_draw, .input = dummy_input,
    };

    screen_id id2 = bh_register_screen(&s_second);
    screen_id id1 = bh_register_screen(&s_first);
    screen_id id3 = bh_register_screen(&s_sub);
    assert(id2 >= 2 && id1 >= 2 && id3 >= 2);

    screen_id ids[4];
    const bh_screen_t *descs[4];
    int n = bh_screens_for_mount(BH_MOUNT_HOME_MENU, ids, descs, 4);
    assert(n == 2);
    assert(ids[0] == id1 && strcmp(descs[0]->name, "FIRST") == 0);
    assert(ids[1] == id2 && strcmp(descs[1]->name, "SECOND") == 0);

    int sub_n = bh_screens_for_mount(BH_MOUNT_SETTINGS_SUBMENU, ids, descs, 4);
    assert(sub_n == 1 && ids[0] == id3);

    puts("  ok   screen registry: deterministic order sorting & mount filtering");
}

static int s_ringing;
static int ringing(void) { return s_ringing; }

static void test_screen_takes_over(void)
{
    static const bh_screen_t s_call = {
        .name = "CALL", .order = 30, .mount = BH_MOUNT_NONE,
        .draw = dummy_draw, .input = dummy_input, .takes_over = ringing,
    };
    screen_id id = bh_register_screen(&s_call);
    assert(bh_screen_taking_over() == -1);   /* screens without the hook never do */
    s_ringing = 1;
    assert(bh_screen_taking_over() == id);
    s_ringing = 0;
    assert(bh_screen_taking_over() == -1);
    puts("  ok   screen takes_over: only while it asks");
}

static void test_settings_reset_partial_failure(void)
{
    const char *sock = IPC_RUN_DIR "/bh-storage.sock";
    int sfd = ipc_server_listen(sock);
    assert(sfd >= 0);

    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        char req[IPC_MAX_MSG];
        for (int i = 0; i < 10; i++) {   /* two resets of five settings */
            int cfd = ipc_server_accept(sfd);
            if (cfd < 0) _exit(1);
            if (recv_msg(cfd, req, sizeof(req)) < 0) { close(cfd); _exit(1); }
            /* Fail the 2nd settings.set call while the others succeed. */
            if (i == 1) ipc_reply_error(cfd, 1, "simulated write error");
            else        ipc_reply(cfd, 1, cJSON_CreateObject());
            close(cfd);
        }
        close(sfd);
        _exit(0);
    }
    close(sfd);

    /* Partial failure must persist across the subsequent successful save(). */
    assert(settings_service_reset_defaults() == -1);
    assert(settings_service_save_failed() == 1);

    /* Full success clears save_failed. */
    assert(settings_service_reset_defaults() == 0);
    assert(settings_service_save_failed() == 0);

    int status = 0;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    unlink(sock);

    puts("  ok   settings_service_reset_defaults: preserves partial save failure");
}

static int buf_all_zero(const char *buf, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (buf[i] != 0) return 0;
    }
    return 1;
}

static void enter_update_pin_confirm_partial(void)
{
    screen_settings_on_lock();
    /* Main -> SECURITY -> UPDATE PIN */
    assert(screen_settings_input(NCKEY_DOWN) == SCREEN_SETTINGS);
    assert(screen_settings_input(KEY_ACTION_PRIMARY) == SCREEN_SETTINGS);
    assert(screen_settings_input(NCKEY_DOWN) == SCREEN_SETTINGS);
    assert(screen_settings_input(NCKEY_DOWN) == SCREEN_SETTINGS);
    assert(screen_settings_input(KEY_ACTION_PRIMARY) == SCREEN_SETTINGS);
    assert(mode == SETT_MODE_PIN_ENTRY && pin_purpose == 1);

    /* Enter current PIN "0000" -> NEW PIN (step 2). */
    for (int i = 0; i < 4; i++) screen_settings_input('0');
    assert(pin_purpose == 2 && strcmp(pin_old_buf, "0000") == 0);

    /* Enter new PIN "1357" -> CONFIRM PIN (step 3). */
    screen_settings_input('1'); screen_settings_input('3');
    screen_settings_input('5'); screen_settings_input('7');
    assert(pin_purpose == 3 && strcmp(pin_new_buf, "1357") == 0);

    /* Enter partial confirm digits "13" into pin_buf. */
    screen_settings_input('1'); screen_settings_input('3');
    assert(strcmp(pin_buf, "13") == 0);
}

static void test_pin_cleanse_on_cancel(void)
{
    enter_update_pin_confirm_partial();
    /* Cancel via Q (KEY_SOFT_LEFT_ACTION). */
    assert(screen_settings_input(KEY_SOFT_LEFT_ACTION) == SCREEN_SETTINGS);
    assert(mode == SETT_MODE_SECURITY && pin_len == 0);
    assert(buf_all_zero(pin_buf, sizeof(pin_buf)));
    assert(buf_all_zero(pin_old_buf, sizeof(pin_old_buf)));
    assert(buf_all_zero(pin_new_buf, sizeof(pin_new_buf)));

    /* Lock while mid-entry also cleanses all PIN buffers and resets mode. */
    enter_update_pin_confirm_partial();
    screen_settings_on_lock();
    assert(mode == SETT_MODE_MAIN && pin_len == 0);
    assert(buf_all_zero(pin_buf, sizeof(pin_buf)));
    assert(buf_all_zero(pin_old_buf, sizeof(pin_old_buf)));
    assert(buf_all_zero(pin_new_buf, sizeof(pin_new_buf)));

    puts("  ok   UPDATE PIN cancel & lock cleanse all PIN buffers");
}

int main(void)
{
    setlocale(LC_ALL, "");
    test_multitap();
    test_key_filter();
    test_utf8_sanitize_fit();
    test_jump();
    test_battery_percent();
    test_screen_registry();
    test_screen_takes_over();
    test_settings_reset_partial_failure();
    test_pin_cleanse_on_cancel();
    puts("PASS: Tier 4 unit tests");
    return 0;
}
