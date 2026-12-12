/*
 * blackhand-storage: the only writer of /data, but for /data/media (music and
 * voice memos), which is tier 6's audio daemon's. The wipe takes that too.
 *
 *   /data/content/contacts/contacts.json     [{name, number}]
 *   /data/content/numbers/<E.164>/sms.json   that number's SMS, oldest first
 *   /data/content/numbers/<E.164>/calls.json that number's calls, oldest first
 *   /data/content/draft.json                 the one unsent SMS {number, body}
 *   /data/content/notes.json                 [{id, ts, text}], last edited first
 *   /data/settings/<group>.json              appearance, sound, security, connectivity
 *
 * History is keyed by number, never by contact: a contact only puts a name
 * on a number, so saving, renaming or deleting one never touches history.
 * Every write is atomic (tmp, fsync, rename, fsync dir). A file that exists
 * but does not parse is reported as an error and never overwritten, so it
 * can't silently turn into "no data".
 *
 * JSON-RPC methods (socket /run/bh-storage.sock):
 *   ping
 *   contacts.list | contacts.save {name, number, original_number?} | contacts.delete {number}
 *   history.add_sms {number, direction, body, ts?, read?}
 *   history.sms_list {number} | history.sms_threads | history.mark_read {number}
 *   history.messages_delete_thread {number}
 *   history.add_call {number, direction, outcome, ts?, duration?}
 *   history.calls_list {number} | history.calls_recent {limit?}
 *   history.calls_delete_entry {number, ts}
 *   draft.get | draft.set {number, body}       (empty body clears it)
 *   notes.list (-> [{id, ts, title}]) | notes.get {id}
 *   notes.save {id?, text} (-> id; no id makes a new note) | notes.delete {id}
 *   settings.get {group} | settings.set {group, key, value}
 *   storage.wipe                              everything above and /data/media, gone
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "cJSON.h"
#include "country_codes.h"
#include "ipc.h"

#define STORAGE_SOCK IPC_RUN_DIR "/bh-storage.sock"
/* Overridable so the host test can run the daemon in a temp dir. */
#ifndef DATA_DIR
#define DATA_DIR "/data"
#endif
#define CONTENT_DIR   DATA_DIR "/content"
#define CONTACTS_DIR  CONTENT_DIR "/contacts"
#define CONTACTS_PATH CONTACTS_DIR "/contacts.json"
#define NUMBERS_DIR   CONTENT_DIR "/numbers"
#define DRAFT_PATH    CONTENT_DIR "/draft.json"
#define NOTES_PATH    CONTENT_DIR "/notes.json"
#define SETTINGS_DIR  DATA_DIR "/settings"
#define MEDIA_DIR     DATA_DIR "/media"

/* Every reply must fit one IPC message (IPC_MAX_MSG). A whole sms.json or
 * calls.json is returned at once, so the cap is applied when writing:
 *   SMS  entry ~60 bytes + body                  x 60, then REPLY_BYTES_MAX
 *   call entry <=  ~75 bytes                     x 200 = ~15 KB
 *   calls_recent adds "number" (~108 bytes/entry) x 150 = ~16 KB */
#define SMS_HISTORY_MAX   60
#define CALLS_HISTORY_MAX 200
#define CALLS_RECENT_MAX  150

/* notes.json is read whole: 100 notes of 2 KB is 200 KB. notes.list sends
 * a title of at most 40 bytes per note, ~80 bytes each with id and ts. */
#define NOTES_MAX      100
#define NOTE_BYTES_MAX 2000
#define NOTE_TITLE_MAX 40

/* Entry counts alone don't bound the size (an SMS body can be long, and
 * there is a thread per number), so history and the thread list also drop
 * their oldest entries until they fit one reply, with room for its envelope. */
#define REPLY_BYTES_MAX (IPC_MAX_MSG - 1024)

static size_t json_size(cJSON *item)
{
	char *text = cJSON_PrintUnformatted(item);
	size_t n = text ? strlen(text) : 0;

	free(text);
	return n;
}

static const char *const SETTINGS_GROUPS[] = {
	"appearance", "sound", "security", "connectivity", NULL
};

/* Kept free so history can still be written when /data fills up. */
#define RESERVE_PATH  DATA_DIR "/.reserve"
#define RESERVE_BYTES (256 * 1024)

static void replenish_reserve(void)
{
	struct statvfs st;
	char zeros[4096] = { 0 };
	int fd, ok = 1;

	if (access(RESERVE_PATH, F_OK) == 0 || statvfs(DATA_DIR, &st) != 0 ||
	    (unsigned long long)st.f_bavail * st.f_frsize < 2 * RESERVE_BYTES)
		return;
	fd = open(RESERVE_PATH, O_WRONLY | O_CREAT | O_EXCL, 0600);
	if (fd < 0)
		return;
	for (int n = 0; ok && n < RESERVE_BYTES; n += sizeof(zeros))
		ok = write(fd, zeros, sizeof(zeros)) == sizeof(zeros);
	if (fsync(fd) != 0)
		ok = 0;
	close(fd);
	if (!ok)
		unlink(RESERVE_PATH);
}

/* ── files ───────────────────────────────────────────────────────────── */

/* A missing or empty file is an empty array/object. A present file that
 * does not parse sets *bad and must not be written back. */
static cJSON *load_json(const char *path, int want_array, int *bad)
{
	cJSON *root = NULL;
	FILE *f = fopen(path, "r");

	*bad = 0;
	if (f) {
		char *buf = NULL;
		long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;

		rewind(f);
		if (size > 0 && (buf = malloc(size + 1)) && fread(buf, 1, size, f) == (size_t)size) {
			buf[size] = '\0';
			root = cJSON_Parse(buf);
			if (!root || (want_array ? !cJSON_IsArray(root) : !cJSON_IsObject(root))) {
				fprintf(stderr, "storage: %s is corrupt\n", path);
				cJSON_Delete(root);
				root = NULL;
				*bad = 1;
			}
		} else if (size != 0) {
			fprintf(stderr, "storage: cannot read %s\n", path);
			*bad = 1;
		}
		free(buf);
		fclose(f);
	}
	if (!root)
		root = want_array ? cJSON_CreateArray() : cJSON_CreateObject();
	return root;
}

static int fsync_dir_of(const char *path)
{
	char dir[256];
	char *slash;
	int fd, rc;

	snprintf(dir, sizeof(dir), "%s", path);
	slash = strrchr(dir, '/');
	if (!slash)
		return -1;
	*slash = '\0';
	fd = open(dir, O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return -1;
	rc = fsync(fd);
	close(fd);
	return rc;
}

static int write_file(const char *path, const char *text)
{
	char tmp[256];
	FILE *f;
	int err = 0;

	snprintf(tmp, sizeof(tmp), "%s.tmp", path);
	f = fopen(tmp, "w");
	if (!f)
		return -1;
	if (fputs(text, f) < 0 || fflush(f) != 0 || fsync(fileno(f)) != 0)
		err = errno;
	if (fclose(f) != 0 && !err)
		err = errno;
	if (err || rename(tmp, path) != 0) {
		err = err ? err : errno;
		unlink(tmp);
		errno = err;
		return -1;
	}
	return fsync_dir_of(path);
}

static int save_json(const char *path, cJSON *root)
{
	char *text = cJSON_PrintUnformatted(root);
	int rc;

	if (!text)
		return -1;
	rc = write_file(path, text);
	/* Disk full: give up the reserve once, so the message is not lost. */
	if (rc != 0 && errno == ENOSPC && unlink(RESERVE_PATH) == 0) {
		fprintf(stderr, "storage: /data is full, used the reserve\n");
		rc = write_file(path, text);
	}
	free(text);
	return rc;
}

/* Deletes everything inside `dir` but not `dir` itself. Never follows a
 * symlink out of the tree. */
static int empty_dir(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	int ok = 1;

	if (!d)
		return errno == ENOENT ? 0 : -1;
	while ((e = readdir(d))) {
		char path[512];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		if (lstat(path, &st) != 0)
			ok = 0;
		else if (S_ISDIR(st.st_mode))
			ok &= empty_dir(path) == 0 && rmdir(path) == 0;
		else
			ok &= unlink(path) == 0;
	}
	closedir(d);
	return ok ? 0 : -1;
}

static void make_dirs(void)
{
	mkdir(DATA_DIR, 0700);
	chmod(DATA_DIR, 0700); /* the image creates /data 0755 */
	mkdir(CONTENT_DIR, 0700);
	mkdir(CONTACTS_DIR, 0700);
	mkdir(NUMBERS_DIR, 0700);
	mkdir(SETTINGS_DIR, 0700);
}

/* Every number is stored in E.164, normalised here with the home country
 * (connectivity.country_iso), so "0412 345 678" from one writer and
 * "+61412345678" from another are the same history and the same contact.
 * Without a home country, national numbers are kept as they are. */
static const char *e164(const char *number, char *out, size_t size)
{
	int bad;
	cJSON *settings = load_json(SETTINGS_DIR "/connectivity.json", 0, &bad);
	cJSON *iso = cJSON_GetObjectItem(settings, "country_iso");
	const CountryCode *cc = cJSON_IsString(iso) ? country_by_iso(iso->valuestring) : NULL;
	int ok = number && phone_normalize(number, cc, out, size) == 0;

	cJSON_Delete(settings);
	return ok ? out : number;
}

/* Path of a number's file. The number becomes a directory name, so only an
 * optional leading '+' and digits are kept. */
static int number_file(const char *number, const char *name, char *out, size_t size, int create)
{
	char clean[24], normal[32];
	size_t n = 0;

	number = e164(number, normal, sizeof(normal));
	for (const char *p = number; p && *p && n < 20; p++)
		if ((*p == '+' && n == 0) || (*p >= '0' && *p <= '9'))
			clean[n++] = *p;
	clean[n] = '\0';
	if (n < 3)
		return -1;
	snprintf(out, size, NUMBERS_DIR "/%s", clean);
	if (create)
		mkdir(out, 0700);
	snprintf(out + strlen(out), size - strlen(out), "/%s", name);
	return 0;
}

static int settings_file(const char *group, char *out, size_t size)
{
	for (int i = 0; group && SETTINGS_GROUPS[i]; i++)
		if (!strcmp(group, SETTINGS_GROUPS[i])) {
			snprintf(out, size, SETTINGS_DIR "/%s.json", group);
			return 0;
		}
	return -1;
}

/* ── replies ─────────────────────────────────────────────────────────── */

static const char *param_str(cJSON *params, const char *key)
{
	cJSON *it = cJSON_GetObjectItem(params, key);
	return cJSON_IsString(it) ? it->valuestring : NULL;
}

static double param_num(cJSON *params, const char *key, double fallback)
{
	cJSON *it = cJSON_GetObjectItem(params, key);
	return cJSON_IsNumber(it) ? it->valuedouble : fallback;
}

/* Reply with the result of a save: "ok", or why it failed. */
static void reply_saved(int fd, int id, int rc)
{
	if (rc == 0)
		ipc_reply(fd, id, cJSON_CreateString("ok"));
	else
		ipc_reply_error(fd, id, "write failed");
}

/* Load one file the caller asked for; NULL (already replied) if corrupt. */
static cJSON *load_or_reply(int fd, int id, const char *path, int want_array)
{
	int bad;
	cJSON *root = load_json(path, want_array, &bad);

	if (bad) {
		cJSON_Delete(root);
		ipc_reply_error(fd, id, "file unreadable");
		return NULL;
	}
	return root;
}

/* ── contacts ────────────────────────────────────────────────────────── */

static void contacts_list(int fd, int id, cJSON *params)
{
	(void)params;
	cJSON *arr = load_or_reply(fd, id, CONTACTS_PATH, 1);
	if (arr)
		ipc_reply(fd, id, arr);
}

/* Upsert by number. With original_number, edits that contact (and may
 * change its number); a number belongs to at most one contact. */
static void contacts_save(int fd, int id, cJSON *params)
{
	char n1[32], n2[32];
	const char *name = param_str(params, "name");
	const char *number = e164(param_str(params, "number"), n1, sizeof(n1));
	const char *original = param_str(params, "original_number");
	cJSON *arr, *it, *target = NULL;

	if (original)
		original = e164(original, n2, sizeof(n2));
	if (!name || !number || !*name || !*number) {
		ipc_reply_error(fd, id, "missing name or number");
		return;
	}
	if (!(arr = load_or_reply(fd, id, CONTACTS_PATH, 1)))
		return;
	cJSON_ArrayForEach(it, arr) {
		const char *n = param_str(it, "number");
		if (!n)
			continue;
		if (original && !strcmp(n, original))
			target = it;
		else if (!strcmp(n, number) && !original)
			target = it;
		else if (!strcmp(n, number)) {
			cJSON_Delete(arr);
			ipc_reply_error(fd, id, "number already belongs to a contact");
			return;
		}
	}
	if (original && !target) {
		cJSON_Delete(arr);
		ipc_reply_error(fd, id, "contact no longer exists");
		return;
	}
	if (!target) {
		target = cJSON_CreateObject();
		cJSON_AddItemToArray(arr, target);
	}
	cJSON_DeleteItemFromObject(target, "name");
	cJSON_DeleteItemFromObject(target, "number");
	cJSON_AddStringToObject(target, "name", name);
	cJSON_AddStringToObject(target, "number", number);
	reply_saved(fd, id, save_json(CONTACTS_PATH, arr));
	cJSON_Delete(arr);
}

static void contacts_delete(int fd, int id, cJSON *params)
{
	char normal[32];
	const char *number = e164(param_str(params, "number"), normal, sizeof(normal));
	cJSON *arr;
	int i = 0;

	if (!number) {
		ipc_reply_error(fd, id, "missing number");
		return;
	}
	if (!(arr = load_or_reply(fd, id, CONTACTS_PATH, 1)))
		return;
	for (cJSON *it = arr->child; it; it = it->next, i++)
		if (param_str(it, "number") && !strcmp(param_str(it, "number"), number)) {
			cJSON_DeleteItemFromArray(arr, i);
			break;
		}
	reply_saved(fd, id, save_json(CONTACTS_PATH, arr));
	cJSON_Delete(arr);
}

/* ── history ─────────────────────────────────────────────────────────── */

/* Append `entry` (owned) to a number's file, dropping the oldest past `cap`. */
static void history_append(int fd, int id, const char *number, const char *file,
			   cJSON *entry, int cap)
{
	char path[160];
	cJSON *arr;

	if (number_file(number, file, path, sizeof(path), 1) != 0) {
		cJSON_Delete(entry);
		ipc_reply_error(fd, id, "bad number");
		return;
	}
	if (!(arr = load_or_reply(fd, id, path, 1))) {
		cJSON_Delete(entry);
		return;
	}
	cJSON_AddItemToArray(arr, entry);
	while (cJSON_GetArraySize(arr) > cap ||
	       (cJSON_GetArraySize(arr) > 1 && json_size(arr) > REPLY_BYTES_MAX))
		cJSON_DeleteItemFromArray(arr, 0);
	reply_saved(fd, id, save_json(path, arr));
	cJSON_Delete(arr);
}

static void history_add_sms(int fd, int id, cJSON *params)
{
	const char *number = param_str(params, "number");
	const char *dir = param_str(params, "direction");
	const char *body = param_str(params, "body");
	cJSON *e;

	if (!number || !dir || !body) {
		ipc_reply_error(fd, id, "missing number, direction or body");
		return;
	}
	e = cJSON_CreateObject();
	cJSON_AddStringToObject(e, "direction", dir);
	cJSON_AddStringToObject(e, "body", body);
	cJSON_AddNumberToObject(e, "ts", param_num(params, "ts", time(NULL)));
	/* Outgoing messages are born read. */
	cJSON_AddNumberToObject(e, "read", param_num(params, "read", !strcmp(dir, "out")));
	history_append(fd, id, number, "sms.json", e, SMS_HISTORY_MAX);
}

static void history_add_call(int fd, int id, cJSON *params)
{
	const char *number = param_str(params, "number");
	const char *dir = param_str(params, "direction");
	const char *outcome = param_str(params, "outcome");
	cJSON *e;

	if (!number || !dir || !outcome) {
		ipc_reply_error(fd, id, "missing number, direction or outcome");
		return;
	}
	e = cJSON_CreateObject();
	cJSON_AddStringToObject(e, "direction", dir);
	cJSON_AddStringToObject(e, "outcome", outcome);
	cJSON_AddNumberToObject(e, "ts", param_num(params, "ts", time(NULL)));
	cJSON_AddNumberToObject(e, "duration", param_num(params, "duration", 0));
	history_append(fd, id, number, "calls.json", e, CALLS_HISTORY_MAX);
}

static void history_list(int fd, int id, cJSON *params, const char *file)
{
	char path[160];
	cJSON *arr;

	if (number_file(param_str(params, "number"), file, path, sizeof(path), 0) != 0) {
		ipc_reply_error(fd, id, "bad number");
		return;
	}
	if ((arr = load_or_reply(fd, id, path, 1)))
		ipc_reply(fd, id, arr);
}

static void history_sms_list(int fd, int id, cJSON *params) { history_list(fd, id, params, "sms.json"); }
static void history_calls_list(int fd, int id, cJSON *params) { history_list(fd, id, params, "calls.json"); }

static void history_mark_read(int fd, int id, cJSON *params)
{
	char path[160];
	cJSON *arr, *it;
	int dirty = 0;

	if (number_file(param_str(params, "number"), "sms.json", path, sizeof(path), 0) != 0) {
		ipc_reply_error(fd, id, "bad number");
		return;
	}
	if (!(arr = load_or_reply(fd, id, path, 1)))
		return;
	cJSON_ArrayForEach(it, arr) {
		cJSON *r = cJSON_GetObjectItem(it, "read");
		if (cJSON_IsNumber(r) && r->valueint == 0) {
			cJSON_SetNumberValue(r, 1);
			dirty = 1;
		}
	}
	reply_saved(fd, id, dirty ? save_json(path, arr) : 0);
	cJSON_Delete(arr);
}

static void history_delete_thread(int fd, int id, cJSON *params)
{
	char path[160];

	if (number_file(param_str(params, "number"), "sms.json", path, sizeof(path), 0) != 0) {
		ipc_reply_error(fd, id, "bad number");
		return;
	}
	reply_saved(fd, id, unlink(path) == 0 || errno == ENOENT ? 0 : -1);
}

static void history_calls_delete_entry(int fd, int id, cJSON *params)
{
	double ts = param_num(params, "ts", -1);
	char path[160];
	cJSON *arr;
	int i = 0, found = 0;

	if (ts < 0 || number_file(param_str(params, "number"), "calls.json", path, sizeof(path), 0) != 0) {
		ipc_reply_error(fd, id, "missing number or ts");
		return;
	}
	if (!(arr = load_or_reply(fd, id, path, 1)))
		return;
	for (cJSON *it = arr->child; it; it = it->next, i++)
		if (param_num(it, "ts", -1) == ts) {
			cJSON_DeleteItemFromArray(arr, i);
			found = 1;
			break;
		}
	reply_saved(fd, id, found ? save_json(path, arr) : 0);
	cJSON_Delete(arr);
}

/* Moves the entry with the largest `key` from `from` to the end of `to`. */
static int move_newest(cJSON *from, cJSON *to, const char *key)
{
	int i = 0, best = -1;
	double best_ts = -1;

	for (cJSON *it = from->child; it; it = it->next, i++)
		if (param_num(it, key, 0) > best_ts) {
			best_ts = param_num(it, key, 0);
			best = i;
		}
	if (best < 0)
		return 0;
	cJSON_AddItemToArray(to, cJSON_DetachItemFromArray(from, best));
	return 1;
}

/* Calls `fn` on each number folder's `file`. A corrupt file is skipped
 * (and logged by load_json): one bad thread must not hide all the others. */
static void each_number(const char *file, void (*fn)(const char *number, cJSON *arr, cJSON *out), cJSON *out)
{
	DIR *d = opendir(NUMBERS_DIR);
	struct dirent *e;

	while (d && (e = readdir(d))) {
		char path[512];
		int bad;

		if (e->d_name[0] == '.')
			continue;
		snprintf(path, sizeof(path), NUMBERS_DIR "/%s/%s", e->d_name, file);
		cJSON *arr = load_json(path, 1, &bad);
		fn(e->d_name, arr, out);
		cJSON_Delete(arr);
	}
	if (d)
		closedir(d);
}

static void add_thread(const char *number, cJSON *arr, cJSON *out)
{
	int count = cJSON_GetArraySize(arr), unread = 0;
	cJSON *it, *last, *t;

	if (count == 0)
		return;
	cJSON_ArrayForEach(it, arr)
		unread += param_num(it, "read", 1) == 0;
	last = cJSON_GetArrayItem(arr, count - 1);
	t = cJSON_CreateObject();
	cJSON_AddStringToObject(t, "number", number);
	cJSON_AddStringToObject(t, "last_body", param_str(last, "body") ? param_str(last, "body") : "");
	cJSON_AddNumberToObject(t, "last_ts", param_num(last, "ts", 0));
	cJSON_AddNumberToObject(t, "unread", unread);
	cJSON_AddNumberToObject(t, "count", count);
	cJSON_AddItemToArray(out, t);
}

static void history_sms_threads(int fd, int id, cJSON *params)
{
	cJSON *all = cJSON_CreateArray(), *sorted = cJSON_CreateArray();

	(void)params;
	each_number("sms.json", add_thread, all);
	while (move_newest(all, sorted, "last_ts"))
		;
	while (cJSON_GetArraySize(sorted) > 1 && json_size(sorted) > REPLY_BYTES_MAX)
		cJSON_DeleteItemFromArray(sorted, cJSON_GetArraySize(sorted) - 1);
	cJSON_Delete(all);
	ipc_reply(fd, id, sorted);
}

static void add_calls(const char *number, cJSON *arr, cJSON *out)
{
	cJSON *it;

	cJSON_ArrayForEach(it, arr) {
		cJSON *e = cJSON_Duplicate(it, 1);
		cJSON_AddStringToObject(e, "number", number);
		cJSON_AddItemToArray(out, e);
	}
}

static void history_calls_recent(int fd, int id, cJSON *params)
{
	int limit = param_num(params, "limit", 50);
	cJSON *all = cJSON_CreateArray(), *sorted = cJSON_CreateArray();

	if (limit <= 0 || limit > CALLS_RECENT_MAX)
		limit = CALLS_RECENT_MAX;
	each_number("calls.json", add_calls, all);
	for (int i = 0; i < limit && move_newest(all, sorted, "ts"); i++)
		;
	cJSON_Delete(all);
	ipc_reply(fd, id, sorted);
}

/* ── notes ───────────────────────────────────────────────────────────── */

/* The note with params' id in notes, or NULL. *at is its index. */
static cJSON *find_note(cJSON *notes, cJSON *params, int *at)
{
	double want = param_num(params, "id", -1);
	cJSON *n;
	int i = 0;

	cJSON_ArrayForEach(n, notes) {
		if (param_num(n, "id", -2) == want) {
			*at = i;
			return n;
		}
		i++;
	}
	return NULL;
}

/* A note's first line, cut at a character boundary: the list shows it. */
static void add_title(cJSON *out, const char *text)
{
	size_t n = strcspn(text, "\n");

	if (n > NOTE_TITLE_MAX) {
		n = NOTE_TITLE_MAX;
		while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80)
			n--;
	}
	char title[NOTE_TITLE_MAX + 1];
	memcpy(title, text, n);
	title[n] = '\0';
	cJSON_AddStringToObject(out, "title", title);
}

static void notes_list(int fd, int id, cJSON *params)
{
	(void)params;
	cJSON *notes = load_or_reply(fd, id, NOTES_PATH, 1), *n;
	if (!notes)
		return;
	cJSON *out = cJSON_CreateArray();
	cJSON_ArrayForEach(n, notes) {
		cJSON *e = cJSON_CreateObject();
		cJSON_AddNumberToObject(e, "id", param_num(n, "id", 0));
		cJSON_AddNumberToObject(e, "ts", param_num(n, "ts", 0));
		add_title(e, param_str(n, "text") ? param_str(n, "text") : "");
		cJSON_AddItemToArray(out, e);
	}
	cJSON_Delete(notes);
	ipc_reply(fd, id, out);
}

static void notes_get(int fd, int id, cJSON *params)
{
	cJSON *notes = load_or_reply(fd, id, NOTES_PATH, 1), *n;
	int at;

	if (!notes)
		return;
	if ((n = find_note(notes, params, &at)))
		ipc_reply(fd, id, cJSON_DetachItemFromArray(notes, at));
	else
		ipc_reply_error(fd, id, "no such note");
	cJSON_Delete(notes);
}

/* The saved note moves to the front: the list is last edited first. */
static void notes_save(int fd, int id, cJSON *params)
{
	const char *text = param_str(params, "text");
	cJSON *notes, *n;
	double note_id = 1;
	int at;

	if (!text || !*text || strlen(text) > NOTE_BYTES_MAX) {
		ipc_reply_error(fd, id, text && *text ? "note too long" : "missing text");
		return;
	}
	if (!(notes = load_or_reply(fd, id, NOTES_PATH, 1)))
		return;
	if (cJSON_GetObjectItem(params, "id")) {
		if (!(n = find_note(notes, params, &at))) {
			ipc_reply_error(fd, id, "no such note");
			cJSON_Delete(notes);
			return;
		}
		note_id = param_num(n, "id", 0);
		cJSON_DeleteItemFromArray(notes, at);
	} else if (cJSON_GetArraySize(notes) >= NOTES_MAX) {
		ipc_reply_error(fd, id, "too many notes");
		cJSON_Delete(notes);
		return;
	} else {
		cJSON_ArrayForEach(n, notes)
			if (param_num(n, "id", 0) >= note_id)
				note_id = param_num(n, "id", 0) + 1;
	}
	n = cJSON_CreateObject();
	cJSON_AddNumberToObject(n, "id", note_id);
	cJSON_AddNumberToObject(n, "ts", time(NULL));
	cJSON_AddStringToObject(n, "text", text);
	cJSON_InsertItemInArray(notes, 0, n);
	if (save_json(NOTES_PATH, notes) == 0)
		ipc_reply(fd, id, cJSON_CreateNumber(note_id));
	else
		ipc_reply_error(fd, id, "write failed");
	cJSON_Delete(notes);
}

static void notes_delete(int fd, int id, cJSON *params)
{
	cJSON *notes = load_or_reply(fd, id, NOTES_PATH, 1);
	int at;

	if (!notes)
		return;
	if (find_note(notes, params, &at)) {
		cJSON_DeleteItemFromArray(notes, at);
		reply_saved(fd, id, save_json(NOTES_PATH, notes));
	} else {
		ipc_reply_error(fd, id, "no such note");
	}
	cJSON_Delete(notes);
}

/* ── draft, settings, wipe ───────────────────────────────────────────── */

static void draft_get(int fd, int id, cJSON *params)
{
	(void)params;
	cJSON *obj = load_or_reply(fd, id, DRAFT_PATH, 0);
	if (obj)
		ipc_reply(fd, id, obj);
}

static void draft_set(int fd, int id, cJSON *params)
{
	const char *number = param_str(params, "number");
	const char *body = param_str(params, "body");
	cJSON *obj;

	if (!number || !body) {
		ipc_reply_error(fd, id, "missing number or body");
		return;
	}
	if (!*body) {
		reply_saved(fd, id, unlink(DRAFT_PATH) == 0 || errno == ENOENT ? 0 : -1);
		return;
	}
	obj = cJSON_CreateObject();
	cJSON_AddStringToObject(obj, "number", number);
	cJSON_AddStringToObject(obj, "body", body);
	reply_saved(fd, id, save_json(DRAFT_PATH, obj));
	cJSON_Delete(obj);
}

static void settings_get(int fd, int id, cJSON *params)
{
	char path[160];
	cJSON *obj;

	if (settings_file(param_str(params, "group"), path, sizeof(path)) != 0) {
		ipc_reply_error(fd, id, "unknown settings group");
		return;
	}
	if ((obj = load_or_reply(fd, id, path, 0)))
		ipc_reply(fd, id, obj);
}

static void settings_set(int fd, int id, cJSON *params)
{
	const char *key = param_str(params, "key");
	cJSON *value = cJSON_GetObjectItem(params, "value");
	char path[160];
	cJSON *obj;

	if (settings_file(param_str(params, "group"), path, sizeof(path)) != 0 || !key || !value) {
		ipc_reply_error(fd, id, "need a known group, key and value");
		return;
	}
	if (!(obj = load_or_reply(fd, id, path, 0)))
		return;
	cJSON_DeleteItemFromObject(obj, key);
	cJSON_AddItemToObject(obj, key, cJSON_Duplicate(value, 1));
	reply_saved(fd, id, save_json(path, obj));
	cJSON_Delete(obj);
}

/* Factory reset. Corrupt files go too: a wipe the user confirmed must not
 * be stopped by data that can't be read. */
static void storage_wipe(int fd, int id, cJSON *params)
{
	(void)params;
	int rc = empty_dir(CONTENT_DIR) | empty_dir(SETTINGS_DIR) | empty_dir(MEDIA_DIR);

	make_dirs();
	sync();
	if (rc != 0)
		ipc_reply_error(fd, id, "wipe incomplete");
	else
		ipc_reply(fd, id, cJSON_CreateString("ok"));
}

static void ping(int fd, int id, cJSON *params)
{
	(void)params;
	ipc_reply(fd, id, cJSON_CreateString("pong"));
}

static const struct { const char *method; void (*fn)(int, int, cJSON *); } METHODS[] = {
	{ "ping", ping },
	{ "contacts.list", contacts_list },
	{ "contacts.save", contacts_save },
	{ "contacts.delete", contacts_delete },
	{ "history.add_sms", history_add_sms },
	{ "history.sms_list", history_sms_list },
	{ "history.sms_threads", history_sms_threads },
	{ "history.mark_read", history_mark_read },
	{ "history.messages_delete_thread", history_delete_thread },
	{ "history.add_call", history_add_call },
	{ "history.calls_list", history_calls_list },
	{ "history.calls_recent", history_calls_recent },
	{ "history.calls_delete_entry", history_calls_delete_entry },
	{ "draft.get", draft_get },
	{ "draft.set", draft_set },
	{ "notes.list", notes_list },
	{ "notes.get", notes_get },
	{ "notes.save", notes_save },
	{ "notes.delete", notes_delete },
	{ "settings.get", settings_get },
	{ "settings.set", settings_set },
	{ "storage.wipe", storage_wipe },
};

static void handle(int fd, const char *json)
{
	cJSON *req = cJSON_Parse(json);
	cJSON *method = cJSON_GetObjectItem(req, "method");
	int id = (int)param_num(req, "id", 0);
	size_t i;

	for (i = 0; cJSON_IsString(method) && i < sizeof(METHODS) / sizeof(METHODS[0]); i++)
		if (!strcmp(METHODS[i].method, method->valuestring)) {
			METHODS[i].fn(fd, id, cJSON_GetObjectItem(req, "params"));
			break;
		}
	if (!cJSON_IsString(method) || i == sizeof(METHODS) / sizeof(METHODS[0]))
		ipc_reply_error(fd, id, req ? "unknown method" : "invalid json");
	cJSON_Delete(req);
}

int main(void)
{
	static char buf[IPC_MAX_MSG];
	int server;

	umask(077); /* user data: owner-only, whatever was inherited */
	make_dirs();
	replenish_reserve();
	server = ipc_server_listen(STORAGE_SOCK);
	if (server < 0) {
		fprintf(stderr, "storage: cannot listen on %s\n", STORAGE_SOCK);
		return 1;
	}
	fprintf(stderr, "storage: listening on %s\n", STORAGE_SOCK);
	for (;;) {
		int fd = ipc_server_accept(server);

		if (fd < 0)
			continue;
		while (recv_msg(fd, buf, sizeof(buf)) >= 0)
			handle(fd, buf);
		close(fd);
		replenish_reserve();
	}
}
