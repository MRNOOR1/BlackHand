#ifndef HARDWARE_H
#define HARDWARE_H

#include <stdbool.h>

#define BATTERY_LOW   15   /* percent: red from here, and a warning */
#define BATTERY_EMPTY 5    /* a second warning */

typedef struct {
    int  percent;      /* 0-100, -1: the gauge doesn't answer */
    bool charging;     /* the cable is in: the phone draws nothing from the cell */
    bool warn;         /* it just became low, or it is empty: say so */
    bool empty;        /* power off now, before the cell cuts out */
} battery_status_t;

typedef struct {
    int  signal_bars;  /* 0-4 */
    bool connected;    /* registered to a network */
} cellular_status_t;

/* What the status strip shows. The signal is none unless tier 8 (the modem)
 * supplies it. */
battery_status_t  hardware_get_battery(void);
int               battery_percent(int mv);
cellular_status_t hardware_get_cellular(void);

#endif
