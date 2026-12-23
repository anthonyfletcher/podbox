/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The storage wake test: the disk powered off and on again, cycle after
 * cycle, as the driver does after idle, counting the wakes that fail and the
 * step each failed at, so a disk or adapter that sometimes does not come back
 * is found in minutes rather than as a stopped song.
 *
 * The wheel changes the marked control, Select moves to the next, and Left
 * leaves or stops a run. `Settle` is the wait between power and reset, which
 * lasts until a reboot and is what the player then uses for every wake.
 * `Off` is how long each cycle leaves the disk unpowered. Turning the wheel
 * on `Run` starts. A wake that fails is tried again, up to three times; one
 * that never comes back stops the run, and the disk then needs a reboot.
 *
 * Parts, in order:
 *   - the tally and the page
 *   - one cycle, and a run of them
 *   - the screen
 ****************************************************************************/

#include <stdio.h>
#include <stdbool.h>
#include "config.h"
#include "lcd.h"
#include "font.h"
#include "kernel.h"
#include "audio.h"
#include "powermgmt.h"
#include "ata-wake-test.h"
#include "storage.h"
#include "input/action.h"
#include "system/shutdown.h"   /* default_event_handler */
#include "screens/system/wake_test.h"

enum wake_control
{
    WT_SETTLE,
    WT_OFF,
    WT_CYCLES,
    WT_RUN,
    WT_COUNT
};

static const char * const control_names[WT_COUNT] =
{
    "Settle", "Off", "Cycles", "Run",
};

#define RETRIES 3

/* ata_power_on()'s codes, in the order it can fail */
static const struct
{
    int rc;
    const char *name;
} steps[] =
{
    { -1, "rst" }, { -5, "id" }, { -60, "feat" },
    { -3, "mul" }, { -2, "id2" }, { -4, "frz" },
};
#define STEPS ((int)(sizeof steps / sizeof steps[0]))

static int off_s = 2, cycles = 50;
static struct
{
    int done, good, repowered, retried, dead;
    int fails[STEPS];
    int last_rc, last_retries;
    long last_us;
    long min_us, max_us;
    long long sum_us;
} r;

static int step_of(int rc)
{
    /* set_features() fails as -60 - n for its n-th feature */
    if (rc <= -60 && rc > -80)
        rc = -60;
    for (int i = 0; i < STEPS; i++)
        if (steps[i].rc == rc)
            return i;
    return -1;
}

static void draw(int focus, const char *status)
{
    int n = 0;
    char v[16];

    lcd_setfont(FONT_SYSFIXED);
    lcd_set_foreground(LCD_WHITE);
    lcd_set_background(LCD_BLACK);
    lcd_clear_display();

    lcd_putsf(0, n++, "Storage wake test (%s)",
              storage_get_ssd_mode() ? "flash" : "disk");
    for (int i = 0; i < WT_COUNT; i++)
    {
        switch (i)
        {
            case WT_SETTLE:
                snprintf(v, sizeof v, "%ld ms",
                         ata_wake_settle() * 1000 / HZ);
                break;
            case WT_OFF:
                snprintf(v, sizeof v, "%d s", off_s);
                break;
            case WT_CYCLES:
                snprintf(v, sizeof v, "%d", cycles);
                break;
            case WT_RUN:
                snprintf(v, sizeof v, "turn to start");
                break;
        }
        lcd_putsf(0, n++, "%c %-8s %s", i == focus ? '>' : ' ',
                  control_names[i], v);
    }
    n++;
    lcd_putsf(0, n++, "Done %d of %d", r.done, cycles);
    lcd_putsf(0, n++, "Good %d, %d re-powered", r.good, r.repowered);
    lcd_putsf(0, n++, "Retried %d dead %d", r.retried, r.dead);
    if (r.good)
        lcd_putsf(0, n++, "Wake ms %ld %ld %ld", r.min_us / 1000,
                  (long)(r.sum_us / r.good / 1000), r.max_us / 1000);
    else
        lcd_putsf(0, n++, "Wake ms -");
    lcd_putsf(0, n++, "Fails: %s %d %s %d %s %d", steps[0].name, r.fails[0],
              steps[1].name, r.fails[1], steps[2].name, r.fails[2]);
    lcd_putsf(0, n++, "       %s %d %s %d %s %d", steps[3].name, r.fails[3],
              steps[4].name, r.fails[4], steps[5].name, r.fails[5]);
    if (r.last_rc)
        lcd_putsf(0, n++, "Last fail %d after %ld ms", r.last_rc,
                  r.last_us / 1000);
    if (r.last_rc && r.last_retries > RETRIES)
        lcd_putsf(0, n++, "  no retry woke it");
    else if (r.last_rc)
        lcd_putsf(0, n++, "  woken by retry %d", r.last_retries);
    if (status)
        lcd_putsf(0, n++, "%s", status);
    lcd_update();
}

/* One cycle; false once a wake never came back */
static bool run_cycle(void)
{
    long us;
    int tries;
    int rc = ata_wake_test_cycle(off_s * HZ, RETRIES, &us, &tries);

    r.done++;
    reset_poweroff_timer();
    if (!rc)
    {
        r.good++;
        if (ata_wake_last_tries() > 1)
            r.repowered++;
        r.sum_us += us;
        if (r.good == 1 || us < r.min_us)
            r.min_us = us;
        if (us > r.max_us)
            r.max_us = us;
        return true;
    }

    int s = step_of(rc);
    if (s >= 0)
        r.fails[s]++;
    r.last_rc = rc;
    r.last_us = us;
    r.last_retries = tries;
    if (tries <= RETRIES)
    {
        r.retried++;
        return true;
    }
    r.dead++;
    return false;
}

/* True when a USB connection ended the run and the screen must leave to root */
static bool run(int focus)
{
    r = (typeof(r)){ 0 };
    if (audio_status() & AUDIO_STATUS_PLAY)
    {
        draw(focus, "Stop the music first");
        return false;
    }
    while (r.done < cycles)
    {
        draw(focus, "Running, Left stops");
        if (!run_cycle())
        {
            draw(focus, "Dead: reboot the player");
            return false;
        }
        int button = get_action(CONTEXT_STD, TIMEOUT_NOBLOCK);
        if (button == ACTION_STD_CANCEL)
            break;
        if (default_event_handler(button) == SYS_USB_CONNECTED)
            return true;
    }
    draw(focus, r.done < cycles ? "Stopped" : "Finished");
    return false;
}

bool wake_test_screen(void)
{
    bool to_root = false;
    int focus = 0;

    draw(focus, NULL);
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
                focus = (focus + 1) % WT_COUNT;
                draw(focus, NULL);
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
            case WT_SETTLE:
            {
                /* 50 ms steps, from 50 ms to 2 s */
                long ms = ata_wake_settle() * 1000 / HZ + change * 50;
                if (ms < 50)
                    ms = 50;
                if (ms > 2000)
                    ms = 2000;
                ata_set_wake_settle(ms * HZ / 1000);
                break;
            }
            case WT_OFF:
                off_s += change;
                if (off_s < 1)
                    off_s = 1;
                if (off_s > 30)
                    off_s = 30;
                break;
            case WT_CYCLES:
                cycles += change * 10;
                if (cycles < 10)
                    cycles = 10;
                if (cycles > 500)
                    cycles = 500;
                break;
            case WT_RUN:
                if (run(focus))
                {
                    to_root = true;
                    goto out;
                }
                continue;
        }
        draw(focus, NULL);
    }

out:
    lcd_setfont(FONT_UI);
    return to_root;
}
