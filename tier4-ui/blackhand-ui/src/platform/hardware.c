#include "platform/hardware.h"

/* Fixed placeholder values, see hardware.h. */
battery_status_t hardware_get_battery(void)
{
    return (battery_status_t){ .percent = 75 };
}

/* No modem below tier 8, so no signal. Tier 8 replaces this (weak). */
__attribute__((weak)) cellular_status_t hardware_get_cellular(void)
{
    return (cellular_status_t){ .signal_bars = 0, .connected = false };
}
