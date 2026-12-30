#include "platform/hardware.h"

#include <glob.h>
#include <stdio.h>
#include "../ui.h"

/* The carrier's INA219 on the cell (S40-battery names the chip): in1_input in
 * mV, curr1_input in mA, below zero while charging. */
#ifndef BATTERY_DIR
#define BATTERY_DIR "/sys/bus/i2c/devices/1-0040/hwmon/hwmon*/"
#endif
#ifndef BATTERY_POLL_MS
#define BATTERY_POLL_MS 10000
#endif
#define BATTERY_WARN_MS 10000
/* The cell and its wires, measured 2026-12-29: 3902 mV at 1190 mA in, 3644 mV
 * at 750 mA out. Another cell needs its own number. */
#define BATTERY_MOHM 130
#define ON_CABLE_MA  50   /* the phone alone draws hundreds of mA */

/* shortcut: charge from the cell's resting voltage and a typical lithium curve,
 * some percent off for minutes after the cable moves; count current when that matters. */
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

static bool read_gauge(const char *pattern, int *value)
{
    glob_t g;
    FILE *f = NULL;

    if (glob(pattern, 0, NULL, &g) == 0) f = fopen(g.gl_pathv[0], "r");
    globfree(&g);
    if (!f) return false;
    bool ok = fscanf(f, "%d", value) == 1;
    fclose(f);
    return ok;
}

battery_status_t hardware_get_battery(void)
{
    static battery_status_t s = { .percent = -1 };
    static int64_t next_ms, warn_until_ms;
    static int last_mv = -1, warned = 101, empty_reads;
    int64_t now = bh_now_ms();

    if (now >= next_ms) {
        int mv, ma;
        next_ms = now + BATTERY_POLL_MS;
        if (read_gauge(BATTERY_DIR "in1_input", &mv) && read_gauge(BATTERY_DIR "curr1_input", &ma)) {
            mv += ma * BATTERY_MOHM / 1000;
            s.charging = ma < ON_CABLE_MA;
        } else {
            mv = -1;
            s.charging = false;
        }
        /* The better of two readings: a call's bursts can fall between the
         * voltage and the current. */
        s.percent = mv < 0 ? -1 : battery_percent(mv > last_mv ? mv : last_mv);
        last_mv = mv;
        if (s.charging) warn_until_ms = 0;
        if (s.charging || s.percent > BATTERY_LOW + 5) warned = 101;
        int step = s.percent <= BATTERY_EMPTY ? BATTERY_EMPTY : BATTERY_LOW;
        if (!s.charging && s.percent >= 0 && s.percent <= BATTERY_LOW && step < warned) {
            warned = step;
            warn_until_ms = now + BATTERY_WARN_MS;
        }
        /* Three readings, half a minute: one call burst doesn't end the day. */
        empty_reads = s.percent == 0 && !s.charging ? empty_reads + 1 : 0;
        s.empty = empty_reads >= 3;
    }
    s.warn = now < warn_until_ms || empty_reads;
    return s;
}

/* No modem below tier 8, so no signal. Tier 8 replaces this (weak). */
__attribute__((weak)) cellular_status_t hardware_get_cellular(void)
{
    return (cellular_status_t){ .signal_bars = 0, .connected = false };
}
