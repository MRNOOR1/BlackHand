#include <string.h>

#include "phone.h"
#include "cJSON.h"
#include "config.h"
#include "services/audio_policy.h"
#include "services/comm_service.h"
#include "services/contacts_service.h"
#include "services/settings_service.h"
#include "ui-ipcs/modem_ipc.h"

static long s_health_due, s_status_due, s_sms_due, s_cache_due;
/* Set while a call is live, so audio policy and the screen are restored
 * once it ends. */
static int s_audio_ducked;
static int s_storage_error;
static screen_id s_interrupted = SCREEN_HOME;
static int s_restore_after_call;

void phone_init(void)
{
    contact_service_init();
    comm_service_init();
}

void phone_shutdown(void)
{
    contact_service_shutdown();
    comm_service_shutdown();
}

/* Moves SMS the modem received into the SMS app, named by contact if known. */
static void take_pending_sms(void)
{
    static char sms_buf[16384];
    if (modem_ipc_pop_pending_sms(sms_buf, sizeof(sms_buf)) != 0) return;

    cJSON *arr = cJSON_Parse(sms_buf);
    cJSON *item;
    if (!cJSON_IsArray(arr)) { cJSON_Delete(arr); return; }
    cJSON_ArrayForEach(item, arr) {
        cJSON *sender = cJSON_GetObjectItem(item, "sender");
        cJSON *body   = cJSON_GetObjectItem(item, "body");
        if (!cJSON_IsString(sender) || !cJSON_IsString(body)) continue;

        const char *display = sender->valuestring;
        size_t cc = 0;
        const Contact **all = contact_service_list_all(&cc);
        for (size_t i = 0; i < cc; i++) {
            if (all && all[i] && all[i]->phone_number &&
                strcmp(all[i]->phone_number, sender->valuestring) == 0) {
                display = all[i]->name ? all[i]->name : display;
                break;
            }
        }
        comm_service_message_add_full(display, sender->valuestring, body->valuestring, 0);
    }
    cJSON_Delete(arr);
}

int phone_tick(screen_id *current, long now_ms)
{
    int dirty = 0;

    /* The modem's URC thread tracks state; the UI only samples it. Health
     * every 2 s, incoming calls every 1 s, pending SMS every 5 s. */
    if (now_ms >= s_health_due) {
        s_health_due = now_ms + 2000;
        modem_ipc_refresh_health();
    }
    /* On every screen: a call can arrive while the user is on any of them.
     * screen_calls_set_incoming() ignores repeats while a call UI is up. */
    if (now_ms >= s_status_due && modem_ipc_is_online()) {
        s_status_due = now_ms + 1000;
        ModemStatus st;
        int status_ok = modem_ipc_get_status(&st) == 0;
        if (status_ok) s_storage_error = st.storage_error;
        if (status_ok && st.has_incoming_call) {
            screen_calls_set_incoming(st.incoming_number);
            if (*current != SCREEN_CALLS) {
                s_interrupted = *current;
                s_restore_after_call = 1;
            }
            *current = SCREEN_CALLS;
        }
    }
    /* Every frame, so DIALING→ACTIVE and a remote hangup show up without a
     * key press. */
    screen_calls_tick();
    int live_call = screen_calls_is_live();
    if (live_call && !s_audio_ducked) {
        audio_policy_set_call_active(1);
        s_audio_ducked = 1;
    } else if (!live_call && s_audio_ducked) {
        audio_policy_set_call_active(0);
        s_audio_ducked = 0;
        if (s_restore_after_call) { *current = s_interrupted; s_restore_after_call = 0; }
        if (settings_service_get_bool(SETTINGS_KEY_HAND_WHITE)) *current = SCREEN_HOME;
        dirty = 1;
    }
    /* The modem writes history in the background: refresh it every 10 s
     * while a history screen is open. */
    if (now_ms >= s_cache_due &&
        (*current == SCREEN_CALLS || *current == SCREEN_MESSAGES)) {
        s_cache_due = now_ms + 10000;
        comm_service_sync();
    }
    if (now_ms >= s_sms_due && modem_ipc_is_online()) {
        s_sms_due = now_ms + 5000;
        take_pending_sms();
    }
    return dirty;
}

/* Entering a history or contacts screen re-reads storage, so what the modem
 * wrote in the meantime shows. */
void phone_screen_changed(screen_id prev, screen_id current)
{
    if (current == prev) return;
    if (current == SCREEN_CALLS || current == SCREEN_MESSAGES) comm_service_sync();
    if (current == SCREEN_CONTACTS) contact_service_init();
}

int phone_draw(screen_id current, struct ncplane *screen)
{
    switch (current) {
        case SCREEN_CALLS:    screen_calls_draw(screen);    return 1;
        case SCREEN_MESSAGES: screen_messages_draw(screen); return 1;
        case SCREEN_CONTACTS: screen_contacts_draw(screen); return 1;
        default:              return 0;
    }
}

screen_id phone_input(screen_id current, uint32_t key)
{
    switch (current) {
        case SCREEN_CALLS:    return screen_calls_input(key);
        case SCREEN_MESSAGES: return screen_messages_input(key);
        case SCREEN_CONTACTS: return screen_contacts_input(key);
        default:              return current;
    }
}

int phone_call_live(void)     { return screen_calls_is_live(); }
int phone_flush(void)         { return screen_messages_flush(); }
int phone_storage_error(void) { return s_storage_error; }

int phone_wipe(int *corrupt_found)
{
    int all_ok = 1;
    size_t count = 0;

    const Contact **contacts = contact_service_list_all(&count);
    while (count > 0 && contacts && contacts[0] && contacts[0]->id) {
        /* contact_service_delete() only drops the cache entry on IPC
         * success. If storage is unreachable this keeps failing on the same
         * contact, so stop rather than hang the UI. */
        if (contact_service_delete(contacts[0]->id) != 0) { all_ok = 0; break; }
        contacts = contact_service_list_all(&count);
    }
    /* contacts.list refuses to read a corrupt contacts file, so the loop
     * above can't see one: clear it unconditionally, as a factory reset must. */
    int contacts_rc = contact_service_wipe_all();
    if (contacts_rc < 0) all_ok = 0;
    else if (contacts_rc == 1) *corrupt_found = 1;

    if (comm_service_reset() != 0) all_ok = 0;
    if (screen_messages_reset_draft() != 0) all_ok = 0;
    return all_ok ? 0 : -1;
}
