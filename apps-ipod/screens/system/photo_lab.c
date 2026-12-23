/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The iPod photo's LCD lab: whether the driver's byte swap costs anything,
 * and a search for a register setting that would swap the bytes in hardware.
 *
 * The top is the controls. The wheel changes the one marked, Select moves to
 * the next, and Left leaves; Play puts everything back as the driver sets it.
 * `Swap` off sends the framebuffer unswapped. `Register` and `Bit` pick one
 * bit, and `Flipped` turns it over. With the swap off, a setting that swaps
 * the bytes in hardware shows the bars below in their true colours. `Time`
 * sends full frames with the swap and without it, at the clock running and
 * boosted. What is set lasts until Play or a reboot.
 *
 * The test area: red, green, blue and white bars, which a wrong byte order
 * shows as other colours, and a red and a grey ramp, which it shows as
 * coloured noise.
 *
 * Parts, in order:
 *   - the controls, and what is set
 *   - drawing: the controls and the test area
 *   - timing frames
 *   - the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include "config.h"
#include "cpu.h"
#include "lcd.h"
#include "lcd-photo-lab.h"
#include "font.h"
#include "kernel.h"
#include "system.h"
#include "input/action.h"
#include "system/shutdown.h"   /* default_event_handler */
#include "screens/system/photo_lab.h"

enum lab_control
{
    LAB_SWAP,
    LAB_REGISTER,
    LAB_BIT,
    LAB_FLIPPED,
    LAB_TIME,
    LAB_COUNT
};

static const char * const control_names[LAB_COUNT] =
{
    "Swap", "Register", "Bit", "Flipped", "Time",
};

static const char * const register_names[LCD_LAB_TARGETS] =
{
    [LCD_LAB_CTRL1]  = "BLOCK_CTRL 1",
    [LCD_LAB_CTRL2]  = "BLOCK_CTRL 2",
    [LCD_LAB_CONFIG] = "BLOCK_CONFIG",
    [LCD_LAB_BASE]   = "LCD2_BASE",
    [LCD_LAB_ENTRY]  = "Entry mode",
};

/* The bits each register's flips may reach: BLOCK_CONFIG's low half is the
   transfer's length, and the entry mode is a 16-bit register */
static const signed char bit_min[LCD_LAB_TARGETS] = { 0, 0, 16, 0, 0 };
static const signed char bit_max[LCD_LAB_TARGETS] = { 31, 31, 31, 31, 15 };

#define FRAMES 10

/* Static, so a second visit shows what the driver is set to now */
static bool swap = true;
static int reg, bit;
static unsigned long xor[LCD_LAB_TARGETS];
static long frame_us[2][2] = { { -1, -1 }, { -1, -1 } }; /* [boost][raw] */
static int frame_mhz[2];
static int boost_holders; /* boosts held when Time last ran */

static int line_h(void)
{
    return font_get(FONT_SYSFIXED)->height;
}

static int info_lines(void)
{
    return LAB_COUNT + 5;
}

static void draw_controls(int focus)
{
    int h = line_h(), n = 0;

    lcd_setfont(FONT_SYSFIXED);
    lcd_set_foreground(LCD_WHITE);
    lcd_set_background(LCD_BLACK);
    lcd_set_drawmode(DRMODE_SOLID | DRMODE_INVERSEVID);
    lcd_fillrect(0, 0, LCD_WIDTH, info_lines() * h);
    lcd_set_drawmode(DRMODE_SOLID);

    lcd_putsf(0, n++, "Type %d  base %08lx  entry %04lx", lcd_lab_type(),
              lcd_lab_base(), lcd_lab_entry());
    for (int i = 0; i < LAB_COUNT; i++)
    {
        char v[16];

        switch (i)
        {
            case LAB_SWAP:
                snprintf(v, sizeof v, "%s", swap ? "on" : "off");
                break;
            case LAB_REGISTER:
                snprintf(v, sizeof v, "%s", register_names[reg]);
                break;
            case LAB_BIT:
                snprintf(v, sizeof v, "%d", bit);
                break;
            case LAB_FLIPPED:
                snprintf(v, sizeof v, "%s",
                         (xor[reg] >> bit) & 1 ? "yes" : "no");
                break;
            case LAB_TIME:
                if (frame_us[0][0] < 0)
                    snprintf(v, sizeof v, "turn to run");
                else
                    snprintf(v, sizeof v, "%d boosts held", boost_holders);
                break;
        }
        lcd_putsf(0, n++, "%c %-9s %s", i == focus ? '>' : ' ',
                  control_names[i], v);
    }
    lcd_putsf(0, n++, "ctl1 %08lx  ctl2 %08lx", xor[LCD_LAB_CTRL1],
              xor[LCD_LAB_CTRL2]);
    lcd_putsf(0, n++, "cfg %08lx base %08lx ent %04lx",
              xor[LCD_LAB_CONFIG], xor[LCD_LAB_BASE], xor[LCD_LAB_ENTRY]);
    for (int b = 0; b < 2; b++)
    {
        if (frame_us[b][0] < 0)
            lcd_putsf(0, n++, "%s: not run", b ? "Boosted" : "Running");
        else
            lcd_putsf(0, n++, "%3d MHz: swap %ld us, raw %ld us",
                      frame_mhz[b], frame_us[b][0], frame_us[b][1]);
    }
    lcd_hline(0, LCD_WIDTH - 1, n * h - 1);
}

static void draw_test(void)
{
    static const unsigned bars[4][3] =
    {
        { 0xff, 0, 0 }, { 0, 0xff, 0 }, { 0, 0, 0xff }, { 0xff, 0xff, 0xff },
    };
    static const char * const names[4] = { "red", "green", "blue", "white" };
    int top = info_lines() * line_h();
    int band = (LCD_HEIGHT - top) / 2;
    int ramp = (LCD_HEIGHT - top - band) / 2;
    int w = LCD_WIDTH / 4;

    lcd_setfont(FONT_SYSFIXED);
    lcd_set_drawmode(DRMODE_FG);
    for (int i = 0; i < 4; i++)
    {
        lcd_set_foreground(LCD_RGBPACK(bars[i][0], bars[i][1], bars[i][2]));
        lcd_fillrect(i * w, top, i == 3 ? LCD_WIDTH - 3 * w : w, band);
        lcd_set_foreground(i == 3 ? LCD_BLACK : LCD_WHITE);
        lcd_putsxy(i * w + 2, top + 2, names[i]);
    }
    for (int x = 0; x < LCD_WIDTH; x++)
    {
        unsigned v = x * 255 / (LCD_WIDTH - 1);

        lcd_set_foreground(LCD_RGBPACK(v, 0, 0));
        lcd_vline(x, top + band, top + band + ramp - 1);
        lcd_set_foreground(LCD_RGBPACK(v, v, v));
        lcd_vline(x, top + band + ramp, LCD_HEIGHT - 1);
    }
    lcd_set_drawmode(DRMODE_SOLID);
}

static void redraw(int focus)
{
    draw_controls(focus);
    draw_test();
    lcd_update();
}

/* Full frames of what is on screen, with the swap and without */
static void time_frames(int boosted)
{
    /* The clock set outright, whatever holds a boost (the wheel's, for one),
       and put back after: nothing here yields, so no one sees it */
    boost_holders = get_cpu_boost_counter();
    set_cpu_frequency(boosted ? CPUFREQ_MAX : CPUFREQ_NORMAL);
    frame_mhz[boosted] = cpu_frequency / 1000000;
    for (int raw = 0; raw < 2; raw++)
    {
        lcd_lab_set_raw(raw);
        unsigned long t = USEC_TIMER;
        for (int i = 0; i < FRAMES; i++)
            lcd_update();
        frame_us[boosted][raw] = (USEC_TIMER - t) / FRAMES;
    }
    lcd_lab_set_raw(!swap);
    set_cpu_frequency(get_cpu_boost_counter() > 0 ? CPUFREQ_MAX
                                                  : CPUFREQ_NORMAL);
}

static void clamp_bit(void)
{
    if (bit < bit_min[reg])
        bit = bit_min[reg];
    if (bit > bit_max[reg])
        bit = bit_max[reg];
}

bool photo_lab_screen(void)
{
    bool to_root = false;
    int focus = 0;

    redraw(focus);

    while (1)
    {
        int button = get_action(CONTEXT_STD, HZ);
        int change = 0;

        switch (button)
        {
            case ACTION_STD_NEXT:
            case ACTION_STD_NEXTREPEAT:
                change = 1;
                break;
            case ACTION_STD_PREV:
            case ACTION_STD_PREVREPEAT:
                change = -1;
                break;
            case ACTION_STD_OK:
                focus = (focus + 1) % LAB_COUNT;
                redraw(focus);
                break;
            case ACTION_TREE_WPS:   /* Play */
                lcd_lab_reset();
                swap = true;
                for (int t = 0; t < LCD_LAB_TARGETS; t++)
                    xor[t] = 0;
                redraw(focus);
                break;
            case ACTION_STD_MENU:
                to_root = true;
                goto out;
            case ACTION_STD_CANCEL:
                goto out;
            default:
                if (default_event_handler(button) == SYS_USB_CONNECTED)
                {
                    to_root = true;
                    goto out;
                }
        }
        if (!change)
            continue;

        switch (focus)
        {
            case LAB_SWAP:
                swap = !swap;
                lcd_lab_set_raw(!swap);
                break;
            case LAB_REGISTER:
                reg = (reg + change + LCD_LAB_TARGETS) % LCD_LAB_TARGETS;
                clamp_bit();
                break;
            case LAB_BIT:
                bit += change;
                clamp_bit();
                break;
            case LAB_FLIPPED:
                xor[reg] ^= 1ul << bit;
                lcd_lab_set_xor(reg, xor[reg]);
                break;
            case LAB_TIME:
                time_frames(0);
                time_frames(1);
                break;
        }
        redraw(focus);
    }

out:
    lcd_setfont(FONT_UI);
    return to_root;
}
