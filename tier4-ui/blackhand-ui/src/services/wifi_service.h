/* Wi-Fi, through wpa_supplicant's control socket. The network in
 * tier1-boot/wifi.env is in its config file. Networks joined here are kept in
 * storage (connectivity.json, "<name in hex>": "<key>") and given to it each
 * time it starts. Off lasts until the phone restarts: Wi-Fi is the only way in
 * over SSH. */
#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#define WIFI_NETS_MAX 32

typedef enum { WIFI_OPEN, WIFI_WPA2, WIFI_OTHER } wifi_kind_t;   /* OTHER can't be joined */

typedef struct {
    char hex[65];       /* the name (1-32 bytes, any) in hex: this identifies it */
    char name[33];
    int  dbm;
    wifi_kind_t kind;
    int  known;         /* its key is known: A joins it */
    int  saved;         /* joined on this phone: D forgets it */
} wifi_net_t;

typedef struct {
    int  up;            /* wpa_supplicant answers */
    int  on, connected, joining;
    int  failed;        /* the last join didn't work */
    char hex[65], ip[16];
} wifi_status_t;

void wifi_tick(void);               /* from the main loop */
wifi_status_t wifi_status(void);
void wifi_scan(void);               /* starts one; wifi_networks has it some seconds later */
int  wifi_networks(wifi_net_t *out);   /* best signal first */
void wifi_power(int on);
/* key: the password (8-63), or NULL for an open or a known network. */
int  wifi_join(const wifi_net_t *net, const char *password);
int  wifi_forget(const char *hex);
int  wifi_wipe(void);

#endif
