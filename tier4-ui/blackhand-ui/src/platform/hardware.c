#include "platform/hardware.h"

/* Fixed placeholder values, see hardware.h. */
battery_status_t hardware_get_battery(void)
{
    return (battery_status_t){ .percent = 75, .charging = false };
}

cellular_status_t hardware_get_cellular(void)
{
    return (cellular_status_t){ .signal_bars = 3, .connected = true, .carrier = "BH Mobile" };
}
