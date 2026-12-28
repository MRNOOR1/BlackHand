#ifndef SETTINGS_SERVICE_H
#define SETTINGS_SERVICE_H

#include <stdbool.h>

void settings_service_init(void);

bool settings_service_get_bool(const char *key);
void settings_service_set_bool(const char *key, bool enabled);
void settings_service_toggle_by_key(const char *key);
int  settings_service_get_int(const char *key);
void settings_service_set_int(const char *key, int value);

int  settings_service_reset_defaults(void);

/* Last write to storage failed; live settings may differ from storage. */
int  settings_service_save_failed(void);

#endif
