#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ipc.h"
#include "modem_storage.h"
static int mode;
int ipc_request(const char *path, const char *json, char *out, size_t size) {
    (void)path; (void)json;
    if (mode == 0) snprintf(out, size, "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":\"ok\"}");
    else if (mode == 1) snprintf(out, size, "{\"jsonrpc\":\"2.0\",\"id\":1,\"error\":{\"message\":\"disk full\"}}");
    else if (mode == 2) snprintf(out, size, "not JSON");
    else return IPC_ERR_TIMEOUT;
    return IPC_OK;
}
static const char *sound;   /* storage's sound settings, NULL when it is down */
cJSON *ipc_call(const char *service, const char *method, cJSON *params, int *error) {
    (void)service; (void)method; (void)error;
    cJSON_Delete(params);
    return sound ? cJSON_Parse(sound) : NULL;
}
int main(void) {
    assert(storage_ringer() == 3);
    sound = "{}";
    assert(storage_ringer() == 3);
    sound = "{\"ringer\":1,\"silent\":false}";
    assert(storage_ringer() == 1);
    sound = "{\"ringer\":9}";
    assert(storage_ringer() == 3);
    sound = "{\"ringer\":2,\"silent\":true}";
    assert(storage_ringer() == 0);
    puts("  ok   the ringer: its level, silent, high when storage can't say");
    assert(storage_record_sms("+1234", "in", "hello", 0) == 0);
    for (mode = 1; mode < 4; mode++) assert(storage_record_sms("+1234", "in", "hello", 1700000000) != 0);
    puts("PASS: modem distinguishes transport, RPC, and malformed-response failures");
}
