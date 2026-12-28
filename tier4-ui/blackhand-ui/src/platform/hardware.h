#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdbool.h>

typedef struct {
    int percent;       /* 0-100 */
} battery_status_t;

typedef struct {
    int  signal_bars;  /* 0-4 */
    bool connected;    /* registered to a network */
} cellular_status_t;

/* What the status strip shows. The battery is a placeholder: there is no
 * gauge driver. The signal is none unless tier 8 (the modem) supplies it. */
battery_status_t  hardware_get_battery(void);
cellular_status_t hardware_get_cellular(void);

#endif
