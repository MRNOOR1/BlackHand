/*
 * blackhand-bt: the phone's Bluetooth, for the UI. It talks to bluetoothd over
 * D-Bus and answers on /run/bh-bt.sock:
 *   bt.list {scan}       {powered, scanning, devices: [{mac, name, paired,
 *                        connected, state}]}, paired first. state is "busy"
 *                        while an action runs on it, "failed" after one failed.
 *                        scan: true keeps a scan going (see SCAN_KEEP_US).
 *   bt.power {on}        on or off, kept in storage (connectivity.bluetooth)
 *   bt.connect {mac}     pairs and trusts a new device first
 *   bt.disconnect {mac}
 *   bt.forget {mac}      unpairs it: it has to pair again
 * Actions answer at once and run in the background, one at a time.
 * Each time the adapter powers on it is told to send SCO over HCI (sco_over_hci).
 */
#include <gio/gio.h>
#include <glib-unix.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "cJSON.h"
#include "ipc.h"

#define BT_SOCK IPC_RUN_DIR "/bh-bt.sock"
/* Keeps a bt.list reply far below IPC_MAX_MSG; paired devices come first. */
#define MAX_DEVICES 40
/* A scan runs while bt.list {scan} keeps coming and stops this long after the
 * last one, so a UI that died can't leave the radio scanning. */
#define SCAN_KEEP_US (10 * G_USEC_PER_SEC)
#define ACTION_TIMEOUT_MS 30000
#define STEP_DONE 3

static GDBusObjectManager *bluez;
static char busy[18], failed[18];   /* the device an action is on, the last that failed */
static gboolean scanning, power_applied, was_powered;
static gint64 scan_wanted_until;

/* hci0, the CM4's only adapter: a new reference, or NULL while bluetoothd is down. */
static GDBusProxy *adapter(void)
{
	GList *objects = g_dbus_object_manager_get_objects(bluez);
	GDBusInterface *found = NULL;

	for (GList *o = objects; o && !found; o = o->next)
		found = g_dbus_object_get_interface(o->data, "org.bluez.Adapter1");
	g_list_free_full(objects, g_object_unref);
	return found ? G_DBUS_PROXY(found) : NULL;
}

/* "AA:BB:CC:DD:EE:FF", as bt.list gives it. It becomes part of a D-Bus path. */
static int mac_ok(const char *mac)
{
	if (!mac || strlen(mac) != 17)
		return 0;
	for (int i = 0; i < 17; i++)
		if (i % 3 == 2 ? mac[i] != ':' : !strchr("0123456789ABCDEF", mac[i]))
			return 0;
	return 1;
}

static GDBusProxy *device(const char *mac)
{
	GDBusProxy *a = adapter();
	char path[64];

	if (!a)
		return NULL;
	snprintf(path, sizeof(path), "%s/dev_%s", g_dbus_proxy_get_object_path(a), mac);
	g_object_unref(a);
	g_strdelimit(path, ":", '_');
	return (GDBusProxy *)g_dbus_object_manager_get_interface(bluez, path, "org.bluez.Device1");
}

static gboolean prop_bool(GDBusProxy *p, const char *name)
{
	GVariant *v = g_dbus_proxy_get_cached_property(p, name);
	gboolean b = v && g_variant_is_of_type(v, G_VARIANT_TYPE_BOOLEAN) && g_variant_get_boolean(v);

	if (v)
		g_variant_unref(v);
	return b;
}

/* g_free() it. NULL if the device doesn't have it. */
static char *prop_str(GDBusProxy *p, const char *name)
{
	GVariant *v = g_dbus_proxy_get_cached_property(p, name);
	char *s = v && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING) ? g_variant_dup_string(v, NULL) : NULL;

	if (v)
		g_variant_unref(v);
	return s;
}

/* A device names itself: keep only printable text, so a name can't send
 * the UI's terminal control codes. */
static void clean_name(const char *raw, char *out, size_t size)
{
	char *valid = g_utf8_make_valid(raw, -1);
	GString *s = g_string_new(NULL);

	for (const char *p = valid; *p && s->len + 4 < size; p = g_utf8_next_char(p)) {
		gunichar c = g_utf8_get_char(p);
		g_string_append_unichar(s, g_unichar_iscntrl(c) ? '?' : c);
	}
	g_strlcpy(out, s->str, size);
	g_string_free(s, TRUE);
	g_free(valid);
}

static void logged(GObject *src, GAsyncResult *res, gpointer what)
{
	GError *err = NULL;
	GVariant *r = g_dbus_proxy_call_finish(G_DBUS_PROXY(src), res, &err);

	if (r)
		g_variant_unref(r);
	if (err) {
		fprintf(stderr, "blackhand-bt: %s: %s\n", (const char *)what, err->message);
		if (!strcmp(what, "scan"))
			scanning = FALSE;   /* tried again on the next tick */
		g_error_free(err);
	}
}

static void set_powered(GDBusProxy *a, gboolean on)
{
	g_dbus_proxy_call(a, "org.freedesktop.DBus.Properties.Set",
	                  g_variant_new("(ssv)", "org.bluez.Adapter1", "Powered", g_variant_new_boolean(on)),
	                  G_DBUS_CALL_FLAGS_NONE, -1, NULL, logged, "power");
}

static void scan(GDBusProxy *a, gboolean on)
{
	if (on == scanning)
		return;
	scanning = on;
	g_dbus_proxy_call(a, on ? "StartDiscovery" : "StopDiscovery", NULL,
	                  G_DBUS_CALL_FLAGS_NONE, -1, NULL, logged, "scan");
}

static void step(GDBusProxy *dev, int n);

static void step_done(GObject *src, GAsyncResult *res, gpointer next)
{
	GError *err = NULL;
	GVariant *r = g_dbus_proxy_call_finish(G_DBUS_PROXY(src), res, &err);

	if (r)
		g_variant_unref(r);
	if (err) {
		fprintf(stderr, "blackhand-bt: %s: %s\n", busy, err->message);
		g_strlcpy(failed, busy, sizeof(failed));
		busy[0] = '\0';
		g_error_free(err);
		return;
	}
	step(G_DBUS_PROXY(src), GPOINTER_TO_INT(next));
}

/* bt.connect: Pair (a new device only), Trusted (so it may reconnect by
 * itself), Connect, each once the one before succeeded. Pairing without an
 * agent is "no input, no output", as earphones pair. */
static void step(GDBusProxy *dev, int n)
{
	if (n == 0 && prop_bool(dev, "Paired"))
		n = 1;
	if (n == 0)
		g_dbus_proxy_call(dev, "Pair", NULL, G_DBUS_CALL_FLAGS_NONE,
		                  ACTION_TIMEOUT_MS, NULL, step_done, GINT_TO_POINTER(1));
	else if (n == 1)
		g_dbus_proxy_call(dev, "org.freedesktop.DBus.Properties.Set",
		                  g_variant_new("(ssv)", "org.bluez.Device1", "Trusted", g_variant_new_boolean(TRUE)),
		                  G_DBUS_CALL_FLAGS_NONE, ACTION_TIMEOUT_MS, NULL, step_done, GINT_TO_POINTER(2));
	else if (n == 2)
		g_dbus_proxy_call(dev, "Connect", NULL, G_DBUS_CALL_FLAGS_NONE,
		                  ACTION_TIMEOUT_MS, NULL, step_done, GINT_TO_POINTER(STEP_DONE));
	else
		busy[0] = '\0';
}

/* bluetoothd starts with the adapter off (BlueZ keeps no on/off across a
 * reboot): turn it on unless the user turned it off. Tried again until
 * storage answers; a settings file storage can't read means on. */
static void apply_saved_power(GDBusProxy *a)
{
	int err;
	cJSON *params = cJSON_CreateObject();
	cJSON_AddStringToObject(params, "group", "connectivity");
	cJSON *s = ipc_call("storage", "settings.get", params, &err);

	if (!s && err != IPC_ERR_REMOTE)
		return;
	set_powered(a, !cJSON_IsFalse(cJSON_GetObjectItem(s, "bluetooth")));
	cJSON_Delete(s);
	power_applied = TRUE;
}

/* The CM4's Broadcom chip sends SCO audio (the earphones' microphone) to its
 * PCM pins, which go nowhere, unless told to send it over HCI, where bluealsa
 * reads it. It forgets at power off. Vendor command Write_SCO_PCM_Int_Param
 * (OGF 0x3f, OCF 0x1c), routing 1: transport; the PCM settings after it are
 * then unused. Sent on a raw HCI socket, as hcitool would. */
static void sco_over_hci(void)
{
	struct { sa_family_t family; unsigned short dev, channel; } hci0 = { AF_BLUETOOTH, 0, 0 };
	static const unsigned char cmd[] = { 0x01, 0x1c, 0xfc, 5, 0x01, 0x02, 0x00, 0x01, 0x01 };
	int fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, 1 /* BTPROTO_HCI */);

	if (fd < 0 || bind(fd, (struct sockaddr *)&hci0, sizeof(hci0)) < 0 ||
	    write(fd, cmd, sizeof(cmd)) != (ssize_t)sizeof(cmd))
		perror("blackhand-bt: SCO over HCI");
	if (fd >= 0)
		close(fd);
}

static gboolean tick(gpointer unused)
{
	(void)unused;
	GDBusProxy *a = adapter();

	if (!a) {
		power_applied = scanning = was_powered = FALSE;
		return G_SOURCE_CONTINUE;
	}
	if (!power_applied)
		apply_saved_power(a);
	gboolean powered = prop_bool(a, "Powered");
	if (powered && !was_powered)
		sco_over_hci();
	was_powered = powered;
	if (!powered)
		scanning = FALSE;   /* powering off ends a scan */
	else   /* not while an action runs: scanning slows pairing and connecting */
		scan(a, !busy[0] && g_get_monotonic_time() < scan_wanted_until);
	g_object_unref(a);
	return G_SOURCE_CONTINUE;
}

typedef struct {
	char mac[18], name[64];
	gboolean paired, connected;
} bt_device;

static int paired_then_name(gconstpointer x, gconstpointer y)
{
	const bt_device *a = x, *b = y;

	if (a->paired != b->paired)
		return a->paired ? -1 : 1;
	int c = g_ascii_strcasecmp(a->name, b->name);
	return c ? c : strcmp(a->mac, b->mac);
}

static void bt_list(int fd, int id, cJSON *params)
{
	if (cJSON_IsTrue(cJSON_GetObjectItem(params, "scan"))) {
		scan_wanted_until = g_get_monotonic_time() + SCAN_KEEP_US;
		tick(NULL);
	}

	GArray *devs = g_array_new(FALSE, FALSE, sizeof(bt_device));
	GList *objects = g_dbus_object_manager_get_objects(bluez);
	for (GList *o = objects; o; o = o->next) {
		GDBusProxy *d = (GDBusProxy *)g_dbus_object_get_interface(o->data, "org.bluez.Device1");
		if (!d)
			continue;
		char *mac = prop_str(d, "Address"), *name = prop_str(d, "Name"), *alias = prop_str(d, "Alias");
		bt_device dev = { .paired = prop_bool(d, "Paired"), .connected = prop_bool(d, "Connected") };
		/* Unpaired devices without a name are beacons and the like. */
		if (mac_ok(mac) && alias && (dev.paired || name)) {
			g_strlcpy(dev.mac, mac, sizeof(dev.mac));
			clean_name(alias, dev.name, sizeof(dev.name));
			g_array_append_val(devs, dev);
		}
		g_free(mac);
		g_free(name);
		g_free(alias);
		g_object_unref(d);
	}
	g_list_free_full(objects, g_object_unref);
	g_array_sort(devs, paired_then_name);

	GDBusProxy *a = adapter();
	cJSON *r = cJSON_CreateObject();
	cJSON_AddBoolToObject(r, "powered", a && prop_bool(a, "Powered"));
	cJSON_AddBoolToObject(r, "scanning", scanning);
	cJSON *list = cJSON_AddArrayToObject(r, "devices");
	for (guint i = 0; i < devs->len && i < MAX_DEVICES; i++) {
		bt_device *d = &g_array_index(devs, bt_device, i);
		cJSON *j = cJSON_CreateObject();
		cJSON_AddStringToObject(j, "mac", d->mac);
		cJSON_AddStringToObject(j, "name", d->name);
		cJSON_AddBoolToObject(j, "paired", d->paired);
		cJSON_AddBoolToObject(j, "connected", d->connected);
		cJSON_AddStringToObject(j, "state", !strcmp(d->mac, busy) ? "busy" :
		                                    !strcmp(d->mac, failed) ? "failed" : "");
		cJSON_AddItemToArray(list, j);
	}
	if (a)
		g_object_unref(a);
	g_array_free(devs, TRUE);
	ipc_reply(fd, id, r);
}

static void bt_power(int fd, int id, cJSON *params)
{
	cJSON *on = cJSON_GetObjectItem(params, "on");
	GDBusProxy *a = adapter();

	if (!cJSON_IsBool(on) || !a) {
		ipc_reply_error(fd, id, a ? "need on: true or false" : "no adapter");
		if (a)
			g_object_unref(a);
		return;
	}
	set_powered(a, cJSON_IsTrue(on));
	power_applied = TRUE;
	g_object_unref(a);

	cJSON *p = cJSON_CreateObject();
	cJSON_AddStringToObject(p, "group", "connectivity");
	cJSON_AddStringToObject(p, "key", "bluetooth");
	cJSON_AddBoolToObject(p, "value", cJSON_IsTrue(on));
	cJSON *saved = ipc_call("storage", "settings.set", p, NULL);
	if (saved)
		ipc_reply(fd, id, cJSON_CreateString("ok"));
	else
		ipc_reply_error(fd, id, "switched, but not saved");
	cJSON_Delete(saved);
}

/* bt.connect, bt.disconnect, bt.forget */
static void bt_action(int fd, int id, const char *method, cJSON *params)
{
	const char *mac = cJSON_GetStringValue(cJSON_GetObjectItem(params, "mac"));
	GDBusProxy *dev = mac_ok(mac) ? device(mac) : NULL;

	if (!dev || busy[0]) {
		ipc_reply_error(fd, id, dev ? "busy" : "unknown device");
		if (dev)
			g_object_unref(dev);
		return;
	}
	g_strlcpy(busy, mac, sizeof(busy));
	failed[0] = '\0';
	tick(NULL);   /* stops a scan */

	if (!strcmp(method, "bt.connect")) {
		step(dev, 0);
	} else if (!strcmp(method, "bt.disconnect")) {
		g_dbus_proxy_call(dev, "Disconnect", NULL, G_DBUS_CALL_FLAGS_NONE,
		                  ACTION_TIMEOUT_MS, NULL, step_done, GINT_TO_POINTER(STEP_DONE));
	} else {
		GDBusProxy *a = adapter();   /* there: device() found the device under it */
		g_dbus_proxy_call(a, "RemoveDevice", g_variant_new("(o)", g_dbus_proxy_get_object_path(dev)),
		                  G_DBUS_CALL_FLAGS_NONE, ACTION_TIMEOUT_MS, NULL, step_done,
		                  GINT_TO_POINTER(STEP_DONE));
		g_object_unref(a);
	}
	g_object_unref(dev);
	ipc_reply(fd, id, cJSON_CreateString("ok"));
}

static void handle(int fd, const char *json)
{
	cJSON *req = cJSON_Parse(json);
	cJSON *params = cJSON_GetObjectItem(req, "params");
	cJSON *idj = cJSON_GetObjectItem(req, "id");
	const char *m = cJSON_GetStringValue(cJSON_GetObjectItem(req, "method"));
	int id = cJSON_IsNumber(idj) ? idj->valueint : 0;

	if (!m)
		ipc_reply_error(fd, id, "invalid request");
	else if (!strcmp(m, "bt.list"))
		bt_list(fd, id, params);
	else if (!strcmp(m, "bt.power"))
		bt_power(fd, id, params);
	else if (!strcmp(m, "bt.connect") || !strcmp(m, "bt.disconnect") || !strcmp(m, "bt.forget"))
		bt_action(fd, id, m, params);
	else
		ipc_reply_error(fd, id, "unknown method");
	cJSON_Delete(req);
}

/* Requests are answered from what BlueZ last told us, so one client at a
 * time is quick; ipc_server_accept bounds a stuck one to 2 s. */
static gboolean on_client(gint server, GIOCondition cond, gpointer unused)
{
	(void)cond;
	(void)unused;
	static char buf[IPC_MAX_MSG];
	int fd = ipc_server_accept(server);

	if (fd >= 0) {
		while (recv_msg(fd, buf, sizeof(buf)) >= 0)
			handle(fd, buf);
		close(fd);
	}
	return G_SOURCE_CONTINUE;
}

int main(void)
{
	GError *err = NULL;

	signal(SIGPIPE, SIG_IGN);   /* a client that hung up must not kill us */
	/* Fails while the system bus is down; the service manager starts us
	 * again. bluetoothd itself may come and go: the manager follows it. */
	bluez = g_dbus_object_manager_client_new_for_bus_sync(
		G_BUS_TYPE_SYSTEM, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
		"org.bluez", "/", NULL, NULL, NULL, NULL, &err);
	if (!bluez) {
		fprintf(stderr, "blackhand-bt: %s\n", err->message);
		return 1;
	}
	int server = ipc_server_listen(BT_SOCK);
	if (server < 0) {
		fprintf(stderr, "blackhand-bt: cannot listen on %s\n", BT_SOCK);
		return 1;
	}
	g_unix_fd_add(server, G_IO_IN, on_client, NULL);
	g_timeout_add_seconds(1, tick, NULL);
	fprintf(stderr, "blackhand-bt: listening on %s\n", BT_SOCK);
	g_main_loop_run(g_main_loop_new(NULL, FALSE));
	return 0;
}
