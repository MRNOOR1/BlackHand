/*
 * bh-ipc: send one request to a daemon and print its reply, for testing a
 * tier on the device without the UI.
 *   bh-ipc storage ping
 *   bh-ipc storage contacts.save '{"name":"Ann","number":"+61400000000"}'
 *   echo '{"group":"sound"}' | ssh root@<ip> bh-ipc storage settings.get -
 * SERVICE is a name (storage -> /run/bh-storage.sock) or a socket path.
 * PARAMS "-" reads the JSON from stdin: over ssh, the device's shell would
 * strip the quotes from JSON given on the command line.
 * Exits 0 if the reply has a result, 1 if it is an error or there is none.
 */
#include "ipc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
	static char reply[IPC_MAX_MSG], in[IPC_MAX_MSG];
	char path[108];
	cJSON *req, *resp;
	char *json;
	int rc, ok;

	if (argc != 3 && argc != 4) {
		fprintf(stderr, "usage: bh-ipc SERVICE METHOD [PARAMS-JSON | -]\n");
		return 2;
	}
	req = cJSON_CreateObject();
	cJSON_AddStringToObject(req, "jsonrpc", "2.0");
	cJSON_AddNumberToObject(req, "id", 1);
	cJSON_AddStringToObject(req, "method", argv[2]);
	if (argc == 4) {
		const char *text = argv[3];
		if (!strcmp(text, "-")) {
			in[fread(in, 1, sizeof(in) - 1, stdin)] = '\0';
			text = in;
		}
		cJSON *params = cJSON_Parse(text);
		if (!params) {
			fprintf(stderr, "bh-ipc: PARAMS is not valid JSON\n");
			return 2;
		}
		cJSON_AddItemToObject(req, "params", params);
	}
	json = cJSON_PrintUnformatted(req);
	snprintf(path, sizeof(path), argv[1][0] == '/' ? "%s" : IPC_RUN_DIR "/bh-%s.sock", argv[1]);
	rc = ipc_request(path, json, reply, sizeof(reply));
	if (rc != IPC_OK) {
		fprintf(stderr, "bh-ipc: no reply from %s (error %d)\n", path, rc);
		return 1;
	}
	puts(reply);
	resp = cJSON_Parse(reply);
	ok = cJSON_GetObjectItem(resp, "result") != NULL;
	cJSON_Delete(resp);
	cJSON_Delete(req);
	free(json);
	return ok ? 0 : 1;
}
