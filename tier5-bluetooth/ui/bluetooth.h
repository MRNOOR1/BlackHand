/* The Bluetooth screen (Settings > Connectivity > Bluetooth), compiled into the
 * tier 4 UI only when tier 5 is in the build (BLACKHAND_BT). It shows what
 * blackhand-bt (/run/bh-bt.sock) reports and asks it to act. */
#ifndef BLACKHAND_BLUETOOTH_H
#define BLACKHAND_BLUETOOTH_H

#include <notcurses/notcurses.h>
#include <stdint.h>
#include "ui.h"

void screen_bluetooth_draw(struct ncplane *phone);
screen_id screen_bluetooth_input(uint32_t key);

#endif
