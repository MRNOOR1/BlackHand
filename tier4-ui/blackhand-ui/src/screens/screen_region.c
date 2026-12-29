/* Settings > REGION: the home country and the time zone. W/S move, A or E
 * picks, a digit jumps to a country's letter, Q back. Picking a country picks
 * its time zone too, or asks which when it has several. */
#include "screen_region.h"

#include <stdio.h>
#include <string.h>

#include "bh_skin.h"
#include "config.h"
#include "country_codes.h"
#include "draw_utils.h"
#include "services/multitap_service.h"
#include "services/region_service.h"
#include "services/theme_service.h"

#define LIST_ROW  (CONTENT_START_ROW + 2)
#define ZONES_MAX 40   /* the most a country has is 29 */

static enum { BOTH, COUNTRY, ZONE } s_view;
static int s_selected, s_top, s_not_saved, s_count;
static char s_zones[ZONES_MAX][REGION_ZONE_MAX];

void screen_region_open(void) {
    s_view = BOTH;
    s_selected = s_top = s_not_saved = 0;
}

static const char *country_name(int i) { return country_table(NULL)[i].name; }

/* "Argentina/Buenos Aires" of America/Argentina/Buenos_Aires. */
static const char *place(const char *zone) {
    static char out[REGION_ZONE_MAX];
    const char *slash = strchr(zone, '/');
    snprintf(out, sizeof(out), "%s", slash ? slash + 1 : zone);
    for (char *c = out; *c; c++) if (*c == '_') *c = ' ';
    return out;
}

static const char *zone_name(int i) { return place(s_zones[i]); }

static void open_list(int view) {
    const char *now = region_get(view == ZONE ? REGION_ZONE : REGION_COUNTRY);
    size_t countries;
    country_table(&countries);
    s_count = view == ZONE ? region_zones(region_get(REGION_COUNTRY), s_zones, ZONES_MAX) : (int)countries;
    s_view = view;
    s_selected = s_top = 0;
    for (int i = 0; i < s_count; i++)
        if (!strcmp(now, view == ZONE ? s_zones[i] : country_table(NULL)[i].iso)) s_selected = i;
}

void screen_region_draw(struct ncplane *phone) {
    unsigned rows, cols;
    ncplane_dim_yx(phone, &rows, &cols);
    int width = INNER_WIDTH(cols), visible = (int)rows - 3 - LIST_ROW;

    if (s_view == BOTH) {
        const CountryCode *c = country_by_iso(region_get(REGION_COUNTRY));
        const char *zone = region_get(REGION_ZONE);
        bh_header(phone, "REGION");
        bh_list_item(phone, CONTENT_START_ROW + 3, CONTENT_COL, width, "COUNTRY", c ? c->name : "NOT SET", s_selected == 0);
        bh_list_item(phone, CONTENT_START_ROW + 4, CONTENT_COL, width, "TIME", zone[0] ? place(zone) : "NOT SET", s_selected == 1);
        if (s_not_saved)
            ghost_text(phone, CONTENT_START_ROW + 6, CONTENT_COL, theme_destruct_text(), "NOT SAVED");
        ghost_softkeys(phone, "[Back]", "[Select]");
        return;
    }
    bh_header(phone, s_view == ZONE ? "TIME ZONE" : "COUNTRY");
    if (s_selected < s_top) s_top = s_selected;
    if (s_selected >= s_top + visible) s_top = s_selected - visible + 1;
    for (int i = s_top; i < s_count && i < s_top + visible; i++)
        bh_list_item(phone, LIST_ROW + i - s_top, CONTENT_COL, width,
                     s_view == ZONE ? zone_name(i) : country_name(i), "", i == s_selected);
    ghost_softkeys(phone, "[Back]", "[Select]");
}

static void pick(void) {
    int was = s_view;
    const char *value = was == ZONE ? s_zones[s_selected] : country_table(NULL)[s_selected].iso;
    screen_region_open();
    s_not_saved = region_set(was == ZONE ? REGION_ZONE : REGION_COUNTRY, value) != 0;
    if (was == ZONE || s_not_saved) return;
    open_list(ZONE);
    if (s_count == 1) pick();
    else if (s_count == 0) screen_region_open();
}

int screen_region_input(uint32_t key) {
    int last = s_view == BOTH ? 1 : s_count - 1;
    switch (key) {
    case KEY_SOFT_LEFT_ACTION:
        if (s_view == BOTH) return 0;
        screen_region_open();
        break;
    case NCKEY_UP:
        if (s_selected > 0) s_selected--;
        break;
    case NCKEY_DOWN:
        if (s_selected < last) s_selected++;
        break;
    case KEY_ACTION_PRIMARY: case KEY_SOFT_RIGHT_ACTION: case NCKEY_ENTER: case '\n':
        if (s_view != BOTH) pick();
        else open_list(s_selected == 1 && region_get(REGION_COUNTRY)[0] ? ZONE : COUNTRY);
        break;
    default:
        if (s_view == COUNTRY) s_selected = multitap_jump(key, country_name, s_count, s_selected);
    }
    return 1;
}
