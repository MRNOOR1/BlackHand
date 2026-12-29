/* The home country and the time zone, kept in storage's connectivity
 * settings. Storage reads numbers without a + by the country. Every program
 * takes the time zone from /etc/localtime, a link to /run/localtime, which is
 * made again at each start: an update replaces the system, not the choice. */
#ifndef REGION_SERVICE_H
#define REGION_SERVICE_H

#define REGION_COUNTRY  "country_iso"   /* "AU" */
#define REGION_ZONE     "timezone"      /* "Australia/Melbourne" */
#define REGION_ZONE_MAX 48

void region_tick(void);              /* from the main loop: reads them once storage answers */
void region_reload(void);            /* storage was wiped */
const char *region_get(const char *key);              /* "" if not set */
int  region_set(const char *key, const char *value);  /* -1: not saved, nothing changed */
/* The zones of a country, from the time zone data's own table. How many. */
int  region_zones(const char *iso, char out[][REGION_ZONE_MAX], int max);

#endif
