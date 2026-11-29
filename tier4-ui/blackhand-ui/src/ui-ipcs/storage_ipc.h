/* The UI's calls to blackhand-storage (tier 3). The UI reads call and SMS
 * history, which the modem writes, and owns contact edits and settings.
 *
 * List calls fill buf with the JSON array the service returned. All return
 * 0 on success and -1 on an IPC or parse failure; contacts_list and sms_list
 * also return -2 when storage reached the file but could not parse it, which
 * is not "no data" and must not be shown as an empty list. */
#ifndef STORAGE_IPC_H
#define STORAGE_IPC_H

int storage_ipc_ping(void);

/* contacts: a name for a number */
int storage_ipc_contacts_list(char *buf, int buf_size);
int storage_ipc_contacts_save(const char *name, const char *number);
int storage_ipc_contacts_delete(const char *number);

/* SMS history */
int storage_ipc_sms_threads(char *buf, int buf_size);
int storage_ipc_sms_list(const char *number, char *buf, int buf_size);
int storage_ipc_mark_read(const char *number);

/* call history (merged across numbers, newest first) */
int storage_ipc_calls_recent(int limit, char *buf, int buf_size);
int storage_ipc_calls_delete_entry(const char *number, double ts);

/* SMS thread deletion */
int storage_ipc_messages_delete_thread(const char *number);

/* /data/settings/<group>.json: one string setting */
int storage_ipc_settings_get_str(const char *group, const char *key, char *buf, int buf_size);
int storage_ipc_settings_set_str(const char *group, const char *key, const char *value);

/* Factory reset: storage erases contacts, history, the draft and settings. */
int storage_ipc_wipe(void);

#endif


int storage_ipc_contacts_update(const char *original, const char *name, const char *number);
