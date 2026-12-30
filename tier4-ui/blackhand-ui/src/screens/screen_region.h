/* Settings > REGION, opened by screen_settings.c. */
#ifndef SCREEN_REGION_H
#define SCREEN_REGION_H

#include <notcurses/notcurses.h>
#include <stdint.h>

void screen_region_open(void);
void screen_region_draw(struct ncplane *phone);
int  screen_region_input(uint32_t key);   /* 0: back to settings */

#endif
