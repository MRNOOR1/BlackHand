#include "storage_ipc.h"
#include "ipc.h"
#include "cJSON.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static int call_ok(const char *method, cJSON *params)
{
    int err;
    cJSON_Delete(ipc_call("storage", method, params, &err));
    return err == IPC_OK ? 0 : -1;
}

static int call_array(const char *method, cJSON *params, char *buf, int buf_size)
{
    int err;
    cJSON *res = ipc_call("storage", method, params, &err);
    if (!res) return err == IPC_ERR_REMOTE ? -2 : -1;

    int rc = -1;
    if (cJSON_IsArray(res) && buf && buf_size > 0) {
        char *str = cJSON_PrintUnformatted(res);
        if (str) {
            size_t len = strlen(str);
            if (len < (size_t)buf_size) {
                memcpy(buf, str, len + 1);
                rc = 0;
            } else {
                buf[0] = '\0';
            }
            free(str);
        }
    }
    cJSON_Delete(res);
    return rc;
}

int storage_ipc_ping(void)
{
    return call_ok("ping", NULL);
}

int storage_ipc_contacts_list(char *buf, int buf_size)
{
    return call_array("contacts.list", NULL, buf, buf_size);
}

int storage_ipc_contacts_save(const char *name, const char *number)
{
    if (!name || !number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "name", name);
    cJSON_AddStringToObject(p, "number", number);
    return call_ok("contacts.save", p);
}

int storage_ipc_contacts_update(const char *original, const char *name, const char *number)
{
    if (!original || !name || !number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "original_number", original);
    cJSON_AddStringToObject(p, "name", name);
    cJSON_AddStringToObject(p, "number", number);
    return call_ok("contacts.save", p);
}

int storage_ipc_contacts_delete(const char *number)
{
    if (!number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", number);
    return call_ok("contacts.delete", p);
}

int storage_ipc_sms_threads(char *buf, int buf_size)
{
    return call_array("history.sms_threads", NULL, buf, buf_size);
}

int storage_ipc_sms_list(const char *number, char *buf, int buf_size)
{
    if (!number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", number);
    return call_array("history.sms_list", p, buf, buf_size);
}

int storage_ipc_mark_read(const char *number)
{
    if (!number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", number);
    return call_ok("history.mark_read", p);
}

int storage_ipc_calls_delete_entry(const char *number, double ts)
{
    if (!number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", number);
    cJSON_AddNumberToObject(p, "ts", ts);
    return call_ok("history.calls_delete_entry", p);
}

int storage_ipc_messages_delete_thread(const char *number)
{
    if (!number) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "number", number);
    return call_ok("history.messages_delete_thread", p);
}

int storage_ipc_calls_recent(int limit, char *buf, int buf_size)
{
    cJSON *p = cJSON_CreateObject();
    cJSON_AddNumberToObject(p, "limit", limit > 0 ? limit : 50);
    return call_array("history.calls_recent", p, buf, buf_size);
}

/* settings.get returns the whole group; this takes one string from it. */
int storage_ipc_settings_get_str(const char *group, const char *key, char *buf, int buf_size)
{
    if (!group || !key || !buf || buf_size <= 0) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", group);
    cJSON *settings = ipc_call("storage", "settings.get", p, NULL);
    cJSON *value = cJSON_GetObjectItem(settings, key);
    int rc = cJSON_IsString(value) && (int)strlen(value->valuestring) < buf_size ? 0 : -1;
    if (rc == 0) snprintf(buf, (size_t)buf_size, "%s", value->valuestring);
    cJSON_Delete(settings);
    return rc;
}

int storage_ipc_settings_set_str(const char *group, const char *key, const char *value)
{
    if (!group || !key || !value) return -1;
    cJSON *p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "group", group);
    cJSON_AddStringToObject(p, "key", key);
    cJSON_AddStringToObject(p, "value", value);
    return call_ok("settings.set", p);
}

int storage_ipc_wipe(void)
{
    return call_ok("storage.wipe", NULL);
}
