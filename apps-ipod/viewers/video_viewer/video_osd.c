/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The video's bar (video_osd.h): the time played, the dialogs' progress
 * bar and the time left; or, while the volume changes, the theme's quiet
 * and loud speaker icons either side of the same bar filled to the
 * volume. Drawn with the UI's font and colours into a strip of its own,
 * which each player puts on screen its own way.
 *
 * Parts: the icons, the strip.
 ****************************************************************************/
#include <stdio.h>
#include "config.h"
#include "system.h"
#include "font.h"
#include "rbpaths.h"
#include "settings.h"
#include "sound.h"
#include "draw/progress_bar.h"
#include "draw/screen_access.h"
#include "video_osd.h"

#define PAD    4                /* above and below the tallest thing */
#define MARGIN 8                /* the strip's ends */
#define SPACE  8                /* text or icon to bar */

/* ---- The icons ---------------------------------------------------------- */

/* The volume icons of the theme's icon font, which every theme ships under
 * this name */
#define ICON_FONT   FONT_DIR "/24x24-icons.fnt"
#define ICON_QUIET  "N"
#define ICON_LOUD   "O"

static int icon_font = -1;
static int rows;

void video_osd_open(void)
{
    int tallest = (int)font_get(FONT_UI)->height;

    icon_font = font_load_ex(ICON_FONT, 0, 2);
    if (icon_font >= 0)
        tallest = MAX(tallest, (int)font_get(icon_font)->height);
    rows = MIN((tallest + 2 * PAD + 1) & ~1, VIDEO_OSD_MAX_ROWS);
}

void video_osd_close(void)
{
    if (icon_font >= 0)
        font_unload(icon_font);
    icon_font = -1;
}

int video_osd_rows(void)
{
    return rows;
}

/* ---- The strip ---------------------------------------------------------- */

static void time_text(char *text, size_t size, const char *sign,
                      uint32_t ms, bool hours)
{
    uint32_t s = ms / 1000u;

    if (hours)
        snprintf(text, size, "%s%lu:%02lu:%02lu", sign,
                 (unsigned long)(s / 3600u), (unsigned long)(s / 60u % 60u),
                 (unsigned long)(s % 60u));
    else
        snprintf(text, size, "%s%lu:%02lu", sign,
                 (unsigned long)(s / 60u), (unsigned long)(s % 60u));
}

static int text_width(int font, const char *text)
{
    int w, h;

    font_getstringsize(text, &w, &h, font);
    return w;
}

/* The text in 'font', its left edge at x, centred in the strip */
static void text_at(int font, int x, const char *text)
{
    lcd_setfont(font);
    lcd_putsxy(x, (rows - (int)font_get(font)->height) / 2, text);
}

void video_osd_draw(fb_data *strip, int width, bool volume,
                    uint32_t position_ms, uint32_t duration_ms)
{
    static struct frame_buffer_t fb;
    struct viewport vp = {0}, *last;
    bool hours = duration_ms >= 3600000u;
    int bar_h = (int)font_get(FONT_UI)->height;
    int bar_y = (rows - bar_h) / 2;
    char left[16], right[16], widest[16];
    int field, x0, x1;

    fb.fb_ptr = strip;
    fb.get_address_fn = NULL;
    fb.stride = width;
    fb.elems = width * rows;
    vp.buffer = &fb;
    vp.width = width;
    vp.height = rows;
    vp.font = FONT_UI;
    vp.drawmode = DRMODE_SOLID;
    vp.fg_pattern = global_settings.fg_color;
    vp.bg_pattern = global_settings.bg_color;
    last = lcd_set_viewport(&vp);
    lcd_clear_viewport();

    /* the times at the strip's ends; the bar keeps its place between
     * them, each side as wide as the longest time, all noughts */
    time_text(widest, sizeof(widest), "-", duration_ms, hours);
    for (char *p = widest + 1; *p; p++)
        if (*p != ':')
            *p = '0';
    field = text_width(FONT_UI, widest);
    x0 = MARGIN + field + SPACE;
    x1 = width - MARGIN - field - SPACE;

    if (volume)
    {
        int min = sound_min(SOUND_VOLUME), max = sound_max(SOUND_VOLUME);

        if (icon_font >= 0)
        {
            text_at(icon_font, x0 - SPACE - text_width(icon_font, ICON_QUIET),
                    ICON_QUIET);
            text_at(icon_font, x1 + SPACE, ICON_LOUD);
        }
        progress_bar_draw(&screens[SCREEN_MAIN], x0, bar_y, x1 - x0, bar_h,
                          global_status.volume - min, max - min,
                          global_settings.progress_bar_radius);
    }
    else
    {
        if (position_ms > duration_ms)
            position_ms = duration_ms;
        time_text(left, sizeof(left), "", position_ms, hours);
        time_text(right, sizeof(right), "-", duration_ms - position_ms,
                  hours);
        text_at(FONT_UI, MARGIN, left);
        text_at(FONT_UI, width - MARGIN - text_width(FONT_UI, right), right);
        /* in tenths of a second, so an int holds the longest video */
        progress_bar_draw(&screens[SCREEN_MAIN], x0, bar_y, x1 - x0, bar_h,
                          position_ms / 100, duration_ms / 100,
                          global_settings.progress_bar_radius);
    }
    lcd_setfont(FONT_UI);
    lcd_set_viewport(last);
}
