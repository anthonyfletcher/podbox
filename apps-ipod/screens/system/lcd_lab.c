/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The LCD lab: the 4G panel's drive settings on live controls, over a test
 * area that moves the way the interface does, so the settings that smear
 * least can be found by eye on a real panel.
 *
 * The top half is the controls. The wheel changes the one marked, Select
 * moves to the next, and Left leaves. The panel keeps what was set until the
 * next reboot, so the rest of the interface can be tried with it too, and
 * the lab shows the same values when opened again.
 *
 * The test area: a line of the theme's font scrolling by `Step` pixels every
 * `Every` milliseconds, as a list's long title does; three rows with a
 * selection bar stepping between them, in the colour `Bar` names; and the
 * four greys down the right.
 *
 * Parts, in order:
 *   - the controls, their ranges and the values the panel runs with
 *   - drawing: the controls, the scrolling line and the rows
 *   - the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include "config.h"
#include "lcd.h"
#include "lcd-shadow-grey.h"
#include "font.h"
#include "kernel.h"
#include "system.h"
#include "input/action.h"
#include "system/shutdown.h"   /* default_event_handler */
#include "draw/viewport.h"
#include "settings/settings.h"
#include "screens/system/lcd_lab.h"

enum lab_control
{
    LAB_CONTRAST,
    LAB_WAVEFORM,
    LAB_LINES,
    LAB_EOR,
    LAB_OPAMP,
    LAB_OVERDRIVE,
    LAB_STEP,
    LAB_EVERY,
    LAB_BAR,
    LAB_COUNT
};

static const struct
{
    const char *name;
    short min, max, inc;
} controls[LAB_COUNT] =
{
    [LAB_CONTRAST] = { "Contrast",  0, 127,  1 },
    [LAB_WAVEFORM] = { "Waveform",  0,   1,  1 },
    [LAB_LINES]    = { "Inv lines", 1,  32,  1 },
    [LAB_EOR]      = { "EOR",       0,   1,  1 },
    [LAB_OPAMP]    = { "Op-amp",    1,   3,  1 },
    [LAB_OVERDRIVE] = { "Overdrive", 0,   5,  1 },
    [LAB_STEP]     = { "Step px",   1,  32,  1 },
    [LAB_EVERY]    = { "Every ms", 20, 1000, 10 },
    [LAB_BAR]      = { "Bar",       0,   2,  1 },
};

/* What the panel runs with, as the registers hold it; contrast is taken from
 * the Contrast setting on the first visit, its 0..63 being 64..127 here. The
 * scroll pair starts as a scroll speed of 14 and a step of 1 move a title.
 * Static, so a second visit shows what the panel is set to now. */
static short value[LAB_COUNT] =
{
    [LAB_CONTRAST] = -1,
    [LAB_WAVEFORM] = 1,
    [LAB_LINES]    = 9,
    [LAB_EOR]      = 0,
    [LAB_OPAMP]    = 3,
    [LAB_OVERDRIVE] = 0,
    [LAB_STEP]     = 1,
    [LAB_EVERY]    = 70,
    [LAB_BAR]      = 0,
};

static const char * const bar_names[] = { "black", "grey", "off" };

/* The rows' height: up to 15, less where the controls leave less room */
#define ROW_H         MIN(15, (LCD_HEIGHT - rows_top()) / ROWS)
#define ROWS          3
#define SWATCH_W      9
#define SWATCH_X      (LCD_WIDTH - 4 * SWATCH_W)
#define BAR_MS        400
#define SCROLL_TEXT   "The quick brown fox jumps over the lazy dog " \
                      "0123456789 Kowloon - Come Over - "

static const char * const row_text[ROWS] = { "Albums", "Artists", "Songs" };

static void apply(void)
{
    lcd_lab_set_contrast(value[LAB_CONTRAST]);
    lcd_lab_set_waveform(value[LAB_WAVEFORM], value[LAB_EOR],
                         value[LAB_LINES]);
    lcd_lab_set_opamp(value[LAB_OPAMP]);
    lcd_lab_set_overdrive(value[LAB_OVERDRIVE] * HZ / 100);
}

static void band(struct viewport *vp, int y, int height)
{
    vp->buffer = NULL;
    vp->flags = VP_DEFAULT_FLAGS;
    viewport_set_fullscreen(vp, SCREEN_MAIN);
    vp->y = y;
    vp->height = height;
    vp->font = FONT_UI;
    vp->drawmode = DRMODE_SOLID;
    vp->fg_pattern = LCD_BLACK;
    vp->bg_pattern = LCD_WHITE;
}

static void draw_controls(int focus)
{
    int th = font_get(FONT_SYSFIXED)->height;

    lcd_setfont(FONT_SYSFIXED);
    lcd_set_foreground(LCD_BLACK);
    lcd_set_background(LCD_WHITE);
    lcd_set_drawmode(DRMODE_SOLID | DRMODE_INVERSEVID);
    lcd_fillrect(0, 0, LCD_WIDTH, LAB_COUNT * th + 2);
    lcd_set_drawmode(DRMODE_SOLID);

    for (int i = 0; i < LAB_COUNT; i++)
    {
        char v[12];

        if (i == LAB_WAVEFORM)
            snprintf(v, sizeof v, "%c", value[i] ? 'C' : 'B');
        else if (i == LAB_EOR)
            snprintf(v, sizeof v, "%s", value[i] ? "on" : "off");
        else if (i == LAB_BAR)
            snprintf(v, sizeof v, "%s", bar_names[value[i]]);
        else if (i == LAB_OVERDRIVE && !value[i])
            snprintf(v, sizeof v, "off");
        else if (i == LAB_OVERDRIVE)
            snprintf(v, sizeof v, "%d0 ms", value[i]);
        else
            snprintf(v, sizeof v, "%d", value[i]);

        lcd_putsf(0, i, "%c %-10s %s", i == focus ? '>' : ' ',
                  controls[i].name, v);
    }
    lcd_hline(0, LCD_WIDTH - 1, LAB_COUNT * th + 1);
    lcd_update_rect(0, 0, LCD_WIDTH, LAB_COUNT * th + 2);
}

static int scroll_top(void)
{
    return LAB_COUNT * font_get(FONT_SYSFIXED)->height + 3;
}

/* The text twice, end to end, so the loop has no gap in it. */
static void draw_scroll(int offset)
{
    struct viewport vp;
    int h = font_get(FONT_UI)->height;
    int w;

    band(&vp, scroll_top(), h);
    lcd_set_viewport(&vp);
    lcd_clear_viewport();
    lcd_getstringsize(SCROLL_TEXT, &w, NULL);
    lcd_putsxy(-(offset % w), 0, SCROLL_TEXT);
    lcd_putsxy(w - (offset % w), 0, SCROLL_TEXT);
    lcd_set_viewport(NULL);
    lcd_update_rect(0, vp.y, LCD_WIDTH, h);
}

static int rows_top(void)
{
    return scroll_top() + font_get(FONT_UI)->height + 2;
}

static void draw_rows(int selected)
{
    struct viewport vp;
    int top = rows_top();

    band(&vp, top, ROWS * ROW_H);
    vp.width = SWATCH_X - 2;
    lcd_set_viewport(&vp);
    lcd_clear_viewport();

    for (int r = 0; r < ROWS; r++)
    {
        bool on = r == selected && value[LAB_BAR] != 2;
        int th = font_get(FONT_UI)->height;

        if (on)
        {
            lcd_set_foreground(value[LAB_BAR] == 0
                               ? LCD_BLACK : LCD_RGBPACK(0xaa, 0xaa, 0xaa));
            lcd_fillrect(0, r * ROW_H, vp.width, ROW_H);
        }
        lcd_set_foreground(on && value[LAB_BAR] == 0 ? LCD_WHITE : LCD_BLACK);
        lcd_set_drawmode(DRMODE_FG);
        lcd_putsxy(3, r * ROW_H + (ROW_H - th) / 2, row_text[r]);
        lcd_set_drawmode(DRMODE_SOLID);
        lcd_set_foreground(LCD_BLACK);
    }
    lcd_set_viewport(NULL);

    /* The four greys, the panel's own levels and nothing between */
    for (int g = 0; g < 4; g++)
    {
        unsigned c = 0xff - g * 0x55;
        lcd_set_foreground(LCD_RGBPACK(c, c, c));
        lcd_fillrect(SWATCH_X + g * SWATCH_W, top, SWATCH_W, ROWS * ROW_H);
    }
    lcd_set_foreground(LCD_BLACK);
    lcd_drawrect(SWATCH_X, top, 4 * SWATCH_W, ROWS * ROW_H);
    lcd_update_rect(0, top, LCD_WIDTH, ROWS * ROW_H);
}

bool lcd_lab_screen(void)
{
    bool to_root = false;
    int focus = 0, offset = 0, selected = 0, dir = 1;
    long next_scroll = current_tick, next_bar = current_tick + HZ * BAR_MS / 1000;

    if (value[LAB_CONTRAST] < 0)
        value[LAB_CONTRAST] = global_settings.contrast + 64;

    lcd_clear_display();
    lcd_update();
    draw_controls(focus);
    draw_scroll(offset);
    draw_rows(selected);

    while (1)
    {
        int button = get_action(CONTEXT_STD, 1);
        int change = 0;

        switch (button)
        {
            case ACTION_STD_NEXT:
            case ACTION_STD_NEXTREPEAT:
                change = controls[focus].inc;
                break;
            case ACTION_STD_PREV:
            case ACTION_STD_PREVREPEAT:
                change = -controls[focus].inc;
                break;
            case ACTION_STD_OK:
                focus = (focus + 1) % LAB_COUNT;
                draw_controls(focus);
                break;
            case ACTION_STD_CANCEL:
                goto out;
            case ACTION_STD_MENU:
                to_root = true;
                goto out;
            default:
                if (default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    to_root = true;
                    goto out;
                }
        }

        if (change)
        {
            int v = value[focus] + change;
            if (v < controls[focus].min)
                v = controls[focus].min;
            if (v > controls[focus].max)
                v = controls[focus].max;
            if (v != value[focus])
            {
                value[focus] = v;
                apply();
                draw_controls(focus);
                if (focus == LAB_BAR)
                    draw_rows(selected);
            }
        }

        if (TIME_AFTER(current_tick, next_scroll))
        {
            offset += value[LAB_STEP];
            draw_scroll(offset);
            next_scroll = current_tick + HZ * value[LAB_EVERY] / 1000;
        }

        /* Down the three rows and back, as a wheel moves a selection */
        if (TIME_AFTER(current_tick, next_bar))
        {
            if (selected + dir < 0 || selected + dir >= ROWS)
                dir = -dir;
            selected += dir;
            draw_rows(selected);
            next_bar = current_tick + HZ * BAR_MS / 1000;
        }
    }

out:
    lcd_setfont(FONT_UI);
    return to_root;
}
