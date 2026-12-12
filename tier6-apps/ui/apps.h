/* Notes, music and voice memos, compiled into the tier 4 UI only when tier 6
 * is in the build (BLACKHAND_APPS). Notes are kept by storage; music and
 * memos are played and recorded by blackhand-audio (/run/bh-audio.sock). */
#ifndef BLACKHAND_APPS_H
#define BLACKHAND_APPS_H

#include <notcurses/notcurses.h>
#include <stdint.h>
#include "ui.h"

void screen_notes_draw(struct ncplane *phone);
screen_id screen_notes_input(uint32_t key);
void screen_music_draw(struct ncplane *phone);
screen_id screen_music_input(uint32_t key);
void screen_memos_draw(struct ncplane *phone);
screen_id screen_memos_input(uint32_t key);

#endif
