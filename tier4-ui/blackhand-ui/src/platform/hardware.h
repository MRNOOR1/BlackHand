#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdbool.h>

typedef struct {
    int  percent;      /* 0-100 */
    bool charging;
} battery_status_t;

typedef struct {
    int  signal_bars;  /* 0-4 */
    bool connected;    /* registered to a network */
    char carrier[16];
} cellular_status_t;

/* What the status strip shows. Placeholders for now: there is no battery
 * gauge driver, and the strip doesn't read the modem's signal. */
battery_status_t  hardware_get_battery(void);
cellular_status_t hardware_get_cellular(void);

#endif
