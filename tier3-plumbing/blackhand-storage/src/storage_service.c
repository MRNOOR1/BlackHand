/*
 * blackhand-storage: the only writer of /data, but for /data/media (music and
 * voice memos), which is tier 6's audio daemon's. The wipe takes that too.
 *
 *   /data/content/contacts/contacts.json     [{name, number}]
 *   /data/content/numbers/<E.164>/sms.json   that number's SMS, oldest first
 *   /data/content/numbers/<E.164>/calls.json that number's calls, oldest first
 *   /data/content/numbers/@<hex>/sms.json    SMS from a name ("Vodafone"), in hex
 *   /data/content/draft.json                 the one unsent SMS {number, body}
 *   /data/content/notes.json                 [{id, ts, text}], last edited first
 *   /data/settings/<group>.json              appearance, sound, security, connectivity, phone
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
 *   settings.get {group} | settings.set {group, key, value}   (null removes the key)
 *   storage.wipe                              everything above and /data/media, gone
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "cJSON.h"
#include "country_codes.h"
#include "ipc.h"

#define STORAGE_SOCK IPC_RUN_DIR "/bh-storage.sock"
/* Overridable so the host test can run the daemon in a temp dir. */
#ifdef DATA_DIR
#define BH_HOST_TEST 1
#else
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

#define JSON_FILE_MAX       (512 * 1024)
#define CONTACTS_MAX        256
#define CONTACT_NAME_MAX    128
#define SMS_BODY_MAX        4096
#define SENDER_MAX          47
#define CALL_OUTCOME_MAX    32
#define DRAFT_BODY_MAX      1024
#define SETTINGS_KEY_MAX    64
#define SETTINGS_VAL_MAX    512
#define NUMBERS_MAX         1000
#define EMPTY_DIR_MAX_DEPTH 32

static volatile sig_atomic_t g_stop;
static void on_stop(int sig) { (void)sig; g_stop = 1; }

static int peer_uid_allowed(uid_t peer_uid, uid_t self_uid)
{
	if (peer_uid == 0)
		return 1;
	if (self_uid != 0 && peer_uid == self_uid)
		return 1;
	return 0;
}

static int peer_authorized(int fd)
{
#ifdef SO_PEERCRED
	struct ucred cred;
	socklen_t len = sizeof(cred);
	uid_t peer_uid;

	if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
	    len < sizeof(cred))
		return 0;
	peer_uid = cred.uid;
#ifdef BH_HOST_TEST
	{
		const char *fake = getenv("BH_TEST_PEER_UID");
		if (fake && *fake) {
			char *end = NULL;
			unsigned long v = strtoul(fake, &end, 10);
			if (end != fake && *end == '\0')
				peer_uid = (uid_t)v;
		}
	}
#endif
	return peer_uid_allowed(peer_uid, geteuid());
#else
	(void)fd;
	return 1;
#endif
}

static size_t json_size(cJSON *item)
{
	char *text = cJSON_PrintUnformatted(item);
	size_t n = text ? strlen(text) : 0;

	free(text);
	return n;
}

static const char *const SETTINGS_GROUPS[] = {
	"appearance", "sound", "security", "connectivity", "phone", NULL
};

static int fsync_dir_of(const char *path)
{
	char dir[512];
	char *slash;
	int fd, rc, saved;
	int n = snprintf(dir, sizeof(dir), "%s", path);

	if (n < 0 || (size_t)n >= sizeof(dir)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	slash = strrchr(dir, '/');
	if (!slash)
		return -1;
	*slash = '\0';
	fd = open(dir[0] ? dir : "/", O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return -1;
	rc = fsync(fd);
	saved = errno;
	close(fd);
	errno = saved;
	return rc;
}

/* Kept free so history can still be written when /data fills up. */
#define RESERVE_PATH  DATA_DIR "/.reserve"
#define RESERVE_BYTES (256 * 1024)

static void replenish_reserve(void)
{
	struct stat sb;
	struct statvfs st;
	char tmp[512];
	char zeros[4096] = { 0 };
	int fd, ok = 1, n;

	if (lstat(RESERVE_PATH, &sb) == 0 && S_ISREG(sb.st_mode) && sb.st_size >= RESERVE_BYTES)
		return;
	if (statvfs(DATA_DIR, &st) != 0 ||
	    (unsigned long long)st.f_bavail * st.f_frsize < 2 * RESERVE_BYTES)
		return;
	n = snprintf(tmp, sizeof(tmp), "%s.tmp", RESERVE_PATH);
	if (n < 0 || (size_t)n >= sizeof(tmp))
		return;
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
	if (fd < 0)
		return;
	for (int total = 0; ok && total < RESERVE_BYTES; ) {
		size_t chunk = (size_t)(RESERVE_BYTES - total);
		if (chunk > sizeof(zeros))
			chunk = sizeof(zeros);
		ssize_t w = write(fd, zeros, chunk);
		if (w < 0) {
			if (errno == EINTR)
				continue;
			ok = 0;
		} else if (w == 0) {
			ok = 0;
		} else {
			total += (int)w;
		}
	}
	if (ok && fsync(fd) != 0)
		ok = 0;
	if (close(fd) != 0)
		ok = 0;
	if (!ok || rename(tmp, RESERVE_PATH) != 0 || fsync_dir_of(RESERVE_PATH) != 0)
		unlink(tmp);
}

/* ── files ───────────────────────────────────────────────────────────── */

/* A missing file is an empty array/object. Any present file that is empty,
 * oversized, unreadable, or corrupt sets *bad and must not be overwritten. */
static cJSON *load_json(const char *path, int want_array, int *bad)
{
	cJSON *root = NULL;
	FILE *f = fopen(path, "r");

	*bad = 0;
	if (!f) {
		if (errno != ENOENT) {
			fprintf(stderr, "storage: cannot open %s: %s\n", path, strerror(errno));
			*bad = 1;
		}
	} else {
		struct stat st;
		char *buf = NULL;

		if (fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode) ||
		    st.st_size <= 0 || st.st_size > JSON_FILE_MAX) {
			fprintf(stderr, "storage: cannot read %s\n", path);
			*bad = 1;
		} else {
			size_t size = (size_t)st.st_size;
			if ((buf = malloc(size + 1)) && fread(buf, 1, size, f) == size) {
				buf[size] = '\0';
				root = cJSON_Parse(buf);
				if (!root || (want_array ? !cJSON_IsArray(root) : !cJSON_IsObject(root))) {
					fprintf(stderr, "storage: %s is corrupt\n", path);
					cJSON_Delete(root);
					root = NULL;
					*bad = 1;
				}
			} else {
				fprintf(stderr, "storage: cannot read %s\n", path);
				*bad = 1;
			}
		}
		free(buf);
		fclose(f);
	}
	if (!root)
		root = want_array ? cJSON_CreateArray() : cJSON_CreateObject();
	return root;
}

static int write_file(const char *path, const char *text)
{
	char tmp[512];
	FILE *f;
	int fd, err = 0;
	int n = snprintf(tmp, sizeof(tmp), "%s.tmp", path);

	if (n < 0 || (size_t)n >= sizeof(tmp)) {
		errno = ENAMETOOLONG;
		return -1;
	}
	fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
	if (fd < 0)
		return -1;
	f = fdopen(fd, "w");
	if (!f) {
		err = errno;
		close(fd);
		unlink(tmp);
		errno = err;
		return -1;
	}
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
		fsync_dir_of(RESERVE_PATH);
		fprintf(stderr, "storage: /data is full, used the reserve\n");
		rc = write_file(path, text);
	}
	free(text);
	return rc;
}

/* Deletes everything inside `dir` but not `dir` itself. Never follows a
 * symlink out of the tree. */
static int empty_dir_depth(const char *dir, int depth)
{
	if (depth > EMPTY_DIR_MAX_DEPTH)
		return -1;
	DIR *d = opendir(dir);
	struct dirent *e;
	int ok = 1;

	if (!d)
		return errno == ENOENT ? 0 : -1;
	while ((e = readdir(d))) {
		char path[1024];
		struct stat st;
		int n;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		n = snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
		if (n < 0 || (size_t)n >= sizeof(path)) {
			ok = 0;
			continue;
		}
		if (lstat(path, &st) != 0)
			ok = 0;
		else if (S_ISDIR(st.st_mode))
			ok &= empty_dir_depth(path, depth + 1) == 0 && rmdir(path) == 0;
		else
			ok &= unlink(path) == 0;
	}
	fsync(dirfd(d));
	closedir(d);
	return ok ? 0 : -1;
}

static int empty_dir(const char *dir)
{
	return empty_dir_depth(dir, 0);
}

static int ensure_dir(const char *path)
{
	if (mkdir(path, 0700) != 0 && errno != EEXIST)
		return -1;
	if (chmod(path, 0700) != 0)
		return -1;
	return 0;
}

static int make_dirs(void)
{
	int rc = 0;
	rc |= ensure_dir(DATA_DIR);
	rc |= ensure_dir(CONTENT_DIR);
	rc |= ensure_dir(CONTACTS_DIR);
	rc |= ensure_dir(NUMBERS_DIR);
	rc |= ensure_dir(SETTINGS_DIR);
	return rc ? -1 : 0;
}

static const CountryCode *load_home_country(int *bad)
{
	cJSON *settings = load_json(SETTINGS_DIR "/connectivity.json", 0, bad);
	const CountryCode *cc = NULL;

	if (!*bad) {
		cJSON *iso = cJSON_GetObjectItem(settings, "country_iso");
		if (cJSON_IsString(iso))
			cc = country_by_iso(iso->valuestring);
	}
	cJSON_Delete(settings);
	return cc;
}

static int valid_number_str(const char *s)
{
	size_t n = 0, digits = 0;

	if (!s || !*s)
		return 0;
	for (const char *p = s; *p; p++) {
		if (*p == '+' && n == 0) {
			n++;
		} else if (*p >= '0' && *p <= '9') {
			n++;
			digits++;
		} else {
			return 0;
		}
		if (n > 20)
			return 0;
	}
	return digits >= 3;
}

static int normalize_number(const char *raw, const CountryCode *cc, char *out, size_t out_sz)
{
	if (!raw || phone_normalize(raw, cc, out, out_sz) != 0)
		return -1;
	return valid_number_str(out) ? 0 : -1;
}

/* Normalise `raw` to E.164 using connectivity.country_iso.
 * Propagates `bad` if connectivity.json is unreadable/corrupt. */
static int e164_checked(const char *raw, char *out, size_t out_sz,
			const CountryCode **cc_out, int *bad)
{
	const CountryCode *cc = load_home_country(bad);

	if (cc_out)
		*cc_out = cc;
	if (*bad)
		return -1;
	return normalize_number(raw, cc, out, out_sz);
}

/* An SMS can come from a name ("Vodafone"). Its folder is '@' and the name in
 * hex, so whatever the name is, it can't be a path or a number. */
static int name_key(const char *name, char *out, size_t size)
{
	size_t n = name ? strlen(name) : 0;

	if (n == 0 || n > SENDER_MAX || 2 * n + 2 > size)
		return -1;
	out[0] = '@';
	for (size_t i = 0; i < n; i++)
		snprintf(out + 1 + 2 * i, 3, "%02x", (unsigned char)name[i]);
	return 0;
}

static int count_number_dirs(void)
{
	DIR *d = opendir(NUMBERS_DIR);
	struct dirent *e;
	int count = 0;

	if (!d)
		return 0;
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		count++;
	}
	closedir(d);
	return count;
}

static int number_file_for_key(const char *key, const char *name, char *out, size_t size, int create)
{
	int n1, n2;

	if (key[0] != '@' && !valid_number_str(key))   /* '@': from name_key */
		return -1;
	n1 = snprintf(out, size, NUMBERS_DIR "/%s", key);
	if (n1 < 0 || (size_t)n1 >= size)
		return -1;
	if (create) {
		struct stat st;
		if (lstat(out, &st) != 0) {
			if (errno != ENOENT)
				return -1;
			if (count_number_dirs() >= NUMBERS_MAX)
				return -2;
			if (mkdir(out, 0700) == 0) {
				if (fsync_dir_of(out) != 0)
					return -1;
			} else if (errno != EEXIST) {
				return -1;
			}
		}
	}
	n2 = snprintf(out + n1, size - (size_t)n1, "/%s", name);
	if (n2 < 0 || (size_t)n2 >= size - (size_t)n1)
		return -1;
	return 0;
}

/* Path of a number's file for writes (normalised to E.164), or a name's. */
static int number_file(const char *number, const char *name, char *out, size_t size, int create, int *bad)
{
	char normal[2 * SENDER_MAX + 2];

	if (e164_checked(number, normal, sizeof(normal), NULL, bad) != 0 &&
	    (*bad || strcmp(name, "sms.json") || name_key(number, normal, sizeof(normal)) != 0))
		return -1;
	return number_file_for_key(normal, name, out, size, create);
}

/* Path of an existing number's file for read/mark/delete: tries E.164 first,
 * and if missing (ENOENT) when country_iso is set, falls back to the raw
 * national number key so pre-existing threads are never orphaned. */
static int resolve_existing_number_file(const char *number, const char *name,
					char *out, size_t size, int *bad)
{
	char normal[2 * SENDER_MAX + 2], nat[32], nat_path[512];
	const CountryCode *cc = NULL;
	struct stat st;

	if (e164_checked(number, normal, sizeof(normal), &cc, bad) != 0 &&
	    (*bad || strcmp(name, "sms.json") || name_key(number, normal, sizeof(normal)) != 0))
		return -1;
	if (number_file_for_key(normal, name, out, size, 0) != 0)
		return -1;
	if (cc && lstat(out, &st) != 0 && errno == ENOENT) {
		if (normalize_number(number, NULL, nat, sizeof(nat)) == 0 &&
		    strcmp(nat, normal) != 0 &&
		    number_file_for_key(nat, name, nat_path, sizeof(nat_path), 0) == 0 &&
		    (lstat(nat_path, &st) == 0 || errno != ENOENT)) {
			int n = snprintf(out, size, "%s", nat_path);
			if (n < 0 || (size_t)n >= size)
				return -1;
		}
	}
	return 0;
}

static int settings_file(const char *group, char *out, size_t size)
{
	for (int i = 0; group && SETTINGS_GROUPS[i]; i++)
		if (!strcmp(group, SETTINGS_GROUPS[i])) {
			int n = snprintf(out, size, SETTINGS_DIR "/%s.json", group);
			return (n < 0 || (size_t)n >= size) ? -1 : 0;
		}
	return -1;
}

static int valid_printable_ascii(const char *s, size_t max_len)
{
	size_t n = 0;

	if (!s || !*s)
		return 0;
	for (const char *p = s; *p; p++, n++) {
		unsigned char c = (unsigned char)*p;
		if (n >= max_len || c < 0x20 || c > 0x7e)
			return 0;
	}
	return 1;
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
	char n1[32], n2[32], nat2[32];
	const char *name = param_str(params, "name");
	const char *raw_num = param_str(params, "number");
	const char *raw_orig = param_str(params, "original_number");
	const char *number = NULL, *original = NULL, *orig_nat = NULL;
	const CountryCode *cc = NULL;
	cJSON *arr, *it, *target = NULL;
	int bad = 0;

	if (!name || !raw_num || !*name || !*raw_num) {
		ipc_reply_error(fd, id, "missing name or number");
		return;
	}
	if (strlen(name) > CONTACT_NAME_MAX) {
		ipc_reply_error(fd, id, "name too long");
		return;
	}
	if (e164_checked(raw_num, n1, sizeof(n1), &cc, &bad) != 0) {
		ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
		return;
	}
	number = n1;
	if (raw_orig) {
		if (e164_checked(raw_orig, n2, sizeof(n2), NULL, &bad) != 0) {
			ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
			return;
		}
		original = n2;
		if (cc && normalize_number(raw_orig, NULL, nat2, sizeof(nat2)) == 0 &&
		    strcmp(nat2, original) != 0)
			orig_nat = nat2;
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
	if (original && !target && orig_nat) {
		cJSON_ArrayForEach(it, arr) {
			const char *n = param_str(it, "number");
			if (n && !strcmp(n, orig_nat)) {
				target = it;
				break;
			}
		}
	}
	if (original && !target) {
		cJSON_Delete(arr);
		ipc_reply_error(fd, id, "contact no longer exists");
		return;
	}
	if (!target && cJSON_GetArraySize(arr) >= CONTACTS_MAX) {
		cJSON_Delete(arr);
		ipc_reply_error(fd, id, "too many contacts");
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
	if (json_size(arr) > REPLY_BYTES_MAX) {
		cJSON_Delete(arr);
		ipc_reply_error(fd, id, "contacts too large");
		return;
	}
	reply_saved(fd, id, save_json(CONTACTS_PATH, arr));
	cJSON_Delete(arr);
}

static void contacts_delete(int fd, int id, cJSON *params)
{
	char normal[32], nat[32];
	const char *raw_num = param_str(params, "number");
	const CountryCode *cc = NULL;
	cJSON *arr;
	int i = 0, bad = 0, found = 0;

	if (!raw_num || !*raw_num) {
		ipc_reply_error(fd, id, "missing number");
		return;
	}
	if (e164_checked(raw_num, normal, sizeof(normal), &cc, &bad) != 0) {
		ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
		return;
	}
	if (!(arr = load_or_reply(fd, id, CONTACTS_PATH, 1)))
		return;
	for (cJSON *it = arr->child; it; it = it->next, i++) {
		const char *n = param_str(it, "number");
		if (n && !strcmp(n, normal)) {
			cJSON_DeleteItemFromArray(arr, i);
			found = 1;
			break;
		}
	}
	if (!found && cc && normalize_number(raw_num, NULL, nat, sizeof(nat)) == 0 &&
	    strcmp(nat, normal) != 0) {
		i = 0;
		for (cJSON *it = arr->child; it; it = it->next, i++) {
			const char *n = param_str(it, "number");
			if (n && !strcmp(n, nat)) {
				cJSON_DeleteItemFromArray(arr, i);
				found = 1;
				break;
			}
		}
	}
	reply_saved(fd, id, found ? save_json(CONTACTS_PATH, arr) : 0);
	cJSON_Delete(arr);
}

/* ── history ─────────────────────────────────────────────────────────── */

/* Append `entry` (owned) to a number's file, dropping the oldest past `cap`. */
static void history_append(int fd, int id, const char *number, const char *file,
			   cJSON *entry, int cap)
{
	char path[512];
	cJSON *arr;
	int bad = 0;
	int nf = number_file(number, file, path, sizeof(path), 1, &bad);

	if (nf != 0) {
		cJSON_Delete(entry);
		if (bad)
			ipc_reply_error(fd, id, "file unreadable");
		else if (nf == -2)
			ipc_reply_error(fd, id, "too many numbers");
		else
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
	cJSON *ts_item = cJSON_GetObjectItem(params, "ts");
	cJSON *read_item = cJSON_GetObjectItem(params, "read");
	double ts;
	int read_val;
	cJSON *e;

	if (!number || !dir || !body) {
		ipc_reply_error(fd, id, "missing number, direction or body");
		return;
	}
	if (strcmp(dir, "in") != 0 && strcmp(dir, "out") != 0) {
		ipc_reply_error(fd, id, "invalid direction");
		return;
	}
	if (strlen(body) > SMS_BODY_MAX) {
		ipc_reply_error(fd, id, "body too long");
		return;
	}
	if (ts_item) {
		if (!cJSON_IsNumber(ts_item) || !isfinite(ts_item->valuedouble) ||
		    ts_item->valuedouble < 0) {
			ipc_reply_error(fd, id, "invalid timestamp");
			return;
		}
		ts = ts_item->valuedouble;
	} else {
		ts = (double)time(NULL);
	}
	if (!read_item) {
		read_val = !strcmp(dir, "out") ? 1 : 0;
	} else if (cJSON_IsBool(read_item)) {
		read_val = cJSON_IsTrue(read_item) ? 1 : 0;
	} else if (cJSON_IsNumber(read_item) && isfinite(read_item->valuedouble)) {
		read_val = read_item->valuedouble != 0 ? 1 : 0;
	} else {
		ipc_reply_error(fd, id, "invalid read flag");
		return;
	}
	e = cJSON_CreateObject();
	cJSON_AddStringToObject(e, "direction", dir);
	cJSON_AddStringToObject(e, "body", body);
	cJSON_AddNumberToObject(e, "ts", ts);
	/* Outgoing messages are born read. */
	cJSON_AddNumberToObject(e, "read", read_val);
	history_append(fd, id, number, "sms.json", e, SMS_HISTORY_MAX);
}

static void history_add_call(int fd, int id, cJSON *params)
{
	const char *number = param_str(params, "number");
	const char *dir = param_str(params, "direction");
	const char *outcome = param_str(params, "outcome");
	cJSON *ts_item = cJSON_GetObjectItem(params, "ts");
	cJSON *dur_item = cJSON_GetObjectItem(params, "duration");
	double ts, duration;
	cJSON *e;

	if (!number || !dir || !outcome) {
		ipc_reply_error(fd, id, "missing number, direction or outcome");
		return;
	}
	if (strcmp(dir, "in") != 0 && strcmp(dir, "out") != 0) {
		ipc_reply_error(fd, id, "invalid direction");
		return;
	}
	if (!valid_printable_ascii(outcome, CALL_OUTCOME_MAX)) {
		ipc_reply_error(fd, id, "invalid outcome");
		return;
	}
	if (ts_item) {
		if (!cJSON_IsNumber(ts_item) || !isfinite(ts_item->valuedouble) ||
		    ts_item->valuedouble < 0) {
			ipc_reply_error(fd, id, "invalid timestamp");
			return;
		}
		ts = ts_item->valuedouble;
	} else {
		ts = (double)time(NULL);
	}
	if (dur_item) {
		if (!cJSON_IsNumber(dur_item) || !isfinite(dur_item->valuedouble) ||
		    dur_item->valuedouble < 0) {
			ipc_reply_error(fd, id, "invalid duration");
			return;
		}
		duration = dur_item->valuedouble;
	} else {
		duration = 0;
	}
	e = cJSON_CreateObject();
	cJSON_AddStringToObject(e, "direction", dir);
	cJSON_AddStringToObject(e, "outcome", outcome);
	cJSON_AddNumberToObject(e, "ts", ts);
	cJSON_AddNumberToObject(e, "duration", duration);
	history_append(fd, id, number, "calls.json", e, CALLS_HISTORY_MAX);
}

static void history_list(int fd, int id, cJSON *params, const char *file)
{
	char path[512];
	cJSON *arr;
	int bad = 0;

	if (resolve_existing_number_file(param_str(params, "number"), file, path, sizeof(path), &bad) != 0) {
		ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
		return;
	}
	if ((arr = load_or_reply(fd, id, path, 1)))
		ipc_reply(fd, id, arr);
}

static void history_sms_list(int fd, int id, cJSON *params) { history_list(fd, id, params, "sms.json"); }
static void history_calls_list(int fd, int id, cJSON *params) { history_list(fd, id, params, "calls.json"); }

static void history_mark_read(int fd, int id, cJSON *params)
{
	char path[512];
	cJSON *arr, *it;
	int dirty = 0, bad = 0;

	if (resolve_existing_number_file(param_str(params, "number"), "sms.json", path, sizeof(path), &bad) != 0) {
		ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
		return;
	}
	if (!(arr = load_or_reply(fd, id, path, 1)))
		return;
	cJSON_ArrayForEach(it, arr) {
		cJSON *r = cJSON_GetObjectItem(it, "read");
		if (cJSON_IsNumber(r) && r->valuedouble == 0) {
			cJSON_SetNumberValue(r, 1);
			dirty = 1;
		} else if (cJSON_IsBool(r) && !cJSON_IsTrue(r)) {
			cJSON_ReplaceItemInObject(it, "read", cJSON_CreateNumber(1));
			dirty = 1;
		}
	}
	reply_saved(fd, id, dirty ? save_json(path, arr) : 0);
	cJSON_Delete(arr);
}

static void history_delete_thread(int fd, int id, cJSON *params)
{
	char path[512];
	int bad = 0, rc = 0;

	if (resolve_existing_number_file(param_str(params, "number"), "sms.json", path, sizeof(path), &bad) != 0) {
		ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
		return;
	}
	if (unlink(path) == 0) {
		char dir[512];
		int n;
		if (fsync_dir_of(path) != 0)
			rc = -1;
		n = snprintf(dir, sizeof(dir), "%s", path);
		if (n > 0 && (size_t)n < sizeof(dir)) {
			char *slash = strrchr(dir, '/');
			if (slash) {
				*slash = '\0';
				if (rmdir(dir) == 0)
					fsync_dir_of(dir);
			}
		}
	} else if (errno != ENOENT) {
		rc = -1;
	}
	reply_saved(fd, id, rc);
}

static void history_calls_delete_entry(int fd, int id, cJSON *params)
{
	cJSON *ts_item = cJSON_GetObjectItem(params, "ts");
	char path[512];
	cJSON *arr;
	int i = 0, found = 0, bad = 0;
	double ts;

	if (resolve_existing_number_file(param_str(params, "number"), "calls.json", path, sizeof(path), &bad) != 0) {
		ipc_reply_error(fd, id, bad ? "file unreadable" : "missing number or ts");
		return;
	}
	if (!cJSON_IsNumber(ts_item) || !isfinite(ts_item->valuedouble) || ts_item->valuedouble < 0) {
		ipc_reply_error(fd, id, "missing number or ts");
		return;
	}
	ts = ts_item->valuedouble;
	if (!(arr = load_or_reply(fd, id, path, 1)))
		return;
	for (cJSON *it = arr->child; it; it = it->next, i++) {
		cJSON *ets = cJSON_GetObjectItem(it, "ts");
		if (cJSON_IsNumber(ets) && isfinite(ets->valuedouble) && ets->valuedouble == ts) {
			cJSON_DeleteItemFromArray(arr, i);
			found = 1;
			break;
		}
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
		char path[512], name[SENDER_MAX + 1] = "";
		int bad, n;
		unsigned v;

		if (e->d_name[0] == '.')
			continue;
		if (e->d_name[0] == '@')
			for (n = 0; n < SENDER_MAX && sscanf(e->d_name + 1 + 2 * n, "%2x", &v) == 1; n++)
				name[n] = (char)v;
		n = snprintf(path, sizeof(path), NUMBERS_DIR "/%s/%s", e->d_name, file);
		if (n < 0 || (size_t)n >= sizeof(path))
			continue;
		cJSON *arr = load_json(path, 1, &bad);
		fn(name[0] ? name : e->d_name, arr, out);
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
	double raw_limit = param_num(params, "limit", 50);
	int limit = CALLS_RECENT_MAX;
	cJSON *all = cJSON_CreateArray(), *sorted = cJSON_CreateArray();

	if (isfinite(raw_limit) && raw_limit >= 1 && raw_limit <= CALLS_RECENT_MAX)
		limit = (int)raw_limit;
	each_number("calls.json", add_calls, all);
	for (int i = 0; i < limit && move_newest(all, sorted, "ts"); i++)
		;
	while (cJSON_GetArraySize(sorted) > 1 && json_size(sorted) > REPLY_BYTES_MAX)
		cJSON_DeleteItemFromArray(sorted, cJSON_GetArraySize(sorted) - 1);
	cJSON_Delete(all);
	ipc_reply(fd, id, sorted);
}

/* ── notes ───────────────────────────────────────────────────────────── */

/* The note with params' id in notes, or NULL. *at is its index. */
static cJSON *find_note(cJSON *notes, cJSON *params, int *at)
{
	cJSON *id_it = cJSON_GetObjectItem(params, "id");
	double want;
	cJSON *n;
	int i = 0;

	if (!cJSON_IsNumber(id_it) || !isfinite(id_it->valuedouble) || id_it->valuedouble < 1)
		return NULL;
	want = id_it->valuedouble;
	cJSON_ArrayForEach(n, notes) {
		cJSON *nid = cJSON_GetObjectItem(n, "id");
		if (cJSON_IsNumber(nid) && isfinite(nid->valuedouble) && nid->valuedouble == want) {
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
	cJSON *id_item = cJSON_GetObjectItem(params, "id");
	cJSON *notes, *n;
	double note_id = 1;
	int at;

	if (!text || !*text || strlen(text) > NOTE_BYTES_MAX) {
		ipc_reply_error(fd, id, text && *text ? "note too long" : "missing text");
		return;
	}
	if (!(notes = load_or_reply(fd, id, NOTES_PATH, 1)))
		return;
	if (id_item && !cJSON_IsNull(id_item)) {
		if (!cJSON_IsNumber(id_item) || !isfinite(id_item->valuedouble) ||
		    id_item->valuedouble < 1) {
			ipc_reply_error(fd, id, "invalid note id");
			cJSON_Delete(notes);
			return;
		}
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
	char normal[32];
	cJSON *obj;

	if (!number || !body) {
		ipc_reply_error(fd, id, "missing number or body");
		return;
	}
	if (!*body) {
		int rc = 0;
		if (unlink(DRAFT_PATH) == 0) {
			if (fsync_dir_of(DRAFT_PATH) != 0)
				rc = -1;
		} else if (errno != ENOENT) {
			rc = -1;
		}
		reply_saved(fd, id, rc);
		return;
	}
	if (strlen(body) > DRAFT_BODY_MAX) {
		ipc_reply_error(fd, id, "draft too long");
		return;
	}
	if (*number) {
		int bad = 0;
		if (e164_checked(number, normal, sizeof(normal), NULL, &bad) != 0) {
			ipc_reply_error(fd, id, bad ? "file unreadable" : "bad number");
			return;
		}
		number = normal;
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
	const char *group = param_str(params, "group");
	const char *key = param_str(params, "key");
	cJSON *value = cJSON_GetObjectItem(params, "value");
	char path[160];
	cJSON *obj;

	if (settings_file(group, path, sizeof(path)) != 0 || !key || !*key || !value) {
		ipc_reply_error(fd, id, "need a known group, key and value");
		return;
	}
	if (!strcmp(group, "security") && !peer_authorized(fd)) {
		ipc_reply_error(fd, id, "permission denied");
		return;
	}
	if (strlen(key) > SETTINGS_KEY_MAX) {
		ipc_reply_error(fd, id, "setting key too long");
		return;
	}
	if (cJSON_IsString(value) ? strlen(value->valuestring) > SETTINGS_VAL_MAX
				  : json_size(value) > SETTINGS_VAL_MAX) {
		ipc_reply_error(fd, id, "setting value too long");
		return;
	}
	if (!(obj = load_or_reply(fd, id, path, 0)))
		return;
	cJSON_DeleteItemFromObject(obj, key);
	if (!cJSON_IsNull(value))   /* null removes the key */
		cJSON_AddItemToObject(obj, key, cJSON_Duplicate(value, 1));
	if (json_size(obj) > REPLY_BYTES_MAX) {
		cJSON_Delete(obj);
		ipc_reply_error(fd, id, "settings too large");
		return;
	}
	reply_saved(fd, id, save_json(path, obj));
	cJSON_Delete(obj);
}

/* Factory reset. Corrupt files go too: a wipe the user confirmed must not
 * be stopped by data that can't be read. */
static void storage_wipe(int fd, int id, cJSON *params)
{
	struct stat mst;
	int had_media, rc;

	(void)params;
	if (!peer_authorized(fd)) {
		ipc_reply_error(fd, id, "permission denied");
		return;
	}
	had_media = (lstat(MEDIA_DIR, &mst) == 0 && S_ISDIR(mst.st_mode));
	rc = empty_dir(CONTENT_DIR) | empty_dir(SETTINGS_DIR) | empty_dir(MEDIA_DIR);

	if (make_dirs() != 0)
		rc = -1;
	if (had_media) {
		if (ensure_dir(MEDIA_DIR) != 0 ||
		    ensure_dir(MEDIA_DIR "/music") != 0 ||
		    ensure_dir(MEDIA_DIR "/memos") != 0)
			rc = -1;
	}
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
	double raw_id = param_num(req, "id", 0);
	int id = (isfinite(raw_id) && raw_id >= INT_MIN && raw_id <= INT_MAX) ? (int)raw_id : 0;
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
	struct sigaction sa;
	int server;

	umask(077); /* user data: owner-only, whatever was inherited */
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_stop;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	signal(SIGPIPE, SIG_IGN);

	if (make_dirs() != 0) {
		fprintf(stderr, "storage: cannot create %s directories: %s\n",
			DATA_DIR, strerror(errno));
		return 1;
	}
	replenish_reserve();
	server = ipc_server_listen(STORAGE_SOCK);
	if (server < 0) {
		fprintf(stderr, "storage: cannot listen on %s\n", STORAGE_SOCK);
		return 1;
	}
	fprintf(stderr, "storage: listening on %s\n", STORAGE_SOCK);
	while (!g_stop) {
		int fd = ipc_server_accept(server);

		if (fd < 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "storage: accept failed: %s\n", strerror(errno));
			break;
		}
		if (recv_msg(fd, buf, sizeof(buf)) >= 0)
			handle(fd, buf);
		close(fd);
		replenish_reserve();
	}
	close(server);
	unlink(STORAGE_SOCK);
	return g_stop ? 0 : 1;
}
