#include "platform/hardware.h"

#include <glob.h>
#include <stdio.h>
#include "../ui.h"

/* The carrier's INA219 on the cell, in mV (S40-battery names the chip). */
#ifndef BATTERY_MV
#define BATTERY_MV "/sys/bus/i2c/devices/1-0040/hwmon/hwmon*/in1_input"
#endif
#ifndef BATTERY_POLL_MS
#define BATTERY_POLL_MS 10000
#endif
#define BATTERY_WARN_MS 10000

/* shortcut: charge from the cell's voltage alone, a typical lithium curve that
 * reads low under load and high while charging; count current when that matters. */
int battery_percent(int mv)
{
    static const struct { int mv, percent; } CURVE[] = {
        { 3300, 0 }, { 3450, 5 }, { 3680, 10 }, { 3740, 20 }, { 3770, 30 }, { 3790, 40 },
        { 3820, 50 }, { 3870, 60 }, { 3920, 70 }, { 3980, 80 }, { 4060, 90 }, { 4180, 100 },
    };
    const int n = sizeof(CURVE) / sizeof(CURVE[0]);

    if (mv <= CURVE[0].mv) return 0;
    for (int i = 1; i < n; i++)
        if (mv < CURVE[i].mv)
            return CURVE[i - 1].percent + (mv - CURVE[i - 1].mv) *
                   (CURVE[i].percent - CURVE[i - 1].percent) / (CURVE[i].mv - CURVE[i - 1].mv);
    return 100;
}

static int read_mv(void)
{
    glob_t g;
    int mv = -1;
    FILE *f = NULL;

    if (glob(BATTERY_MV, 0, NULL, &g) == 0) f = fopen(g.gl_pathv[0], "r");
    globfree(&g);
    if (!f) return -1;
    if (fscanf(f, "%d", &mv) != 1) mv = -1;
    fclose(f);
    return mv;
}

battery_status_t hardware_get_battery(void)
{
    static battery_status_t s = { .percent = -1 };
    static int64_t next_ms, warn_until_ms;
    static int last_mv = -1, warned = 101;
    int64_t now = bh_now_ms();

    if (now >= next_ms) {
        int mv = read_mv();
        next_ms = now + BATTERY_POLL_MS;
        /* The better of two readings: a call's current dips the voltage. */
        s.percent = mv < 0 ? -1 : battery_percent(mv > last_mv ? mv : last_mv);
        last_mv = mv;
        if (s.percent > BATTERY_LOW + 5) warned = 101;
        int step = s.percent <= BATTERY_EMPTY ? BATTERY_EMPTY : BATTERY_LOW;
        if (s.percent >= 0 && s.percent <= BATTERY_LOW && step < warned) {
            warned = step;
            warn_until_ms = now + BATTERY_WARN_MS;
        }
    }
    s.warn = now < warn_until_ms;
    return s;
}

/* No modem below tier 8, so no signal. Tier 8 replaces this (weak). */
__attribute__((weak)) cellular_status_t hardware_get_cellular(void)
{
    return (cellular_status_t){ .signal_bars = 0, .connected = false };
}
