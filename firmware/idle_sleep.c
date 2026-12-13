/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * See idle_sleep.h. Ported from RockWheel (ssarkisy/RockWheel), commits
 * 90608c6844 and f1cc4db68a.
 *
 * Parts: Turn Off After Sleep's hours; going to sleep and waking; the held
 * Play, from the button tick; the power thread's step and the Sleep Timer's
 * end, called from powermgmt.c.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "audio.h"
#include "backlight.h"
#include "button.h"
#include "lcd.h"
#include "pcm-internal.h"
#include "power.h"
#include "powermgmt.h"
#include "dac_standby.h"
#include "usb.h"
#include "idle_sleep.h"

/* Auto lets the sleep take this share of Battery Capacity: as long as that
   takes at the player's SLEEP_CURRENT_UA, within these bounds, or until the
   level has read that much below the highest it read in the sleep for
   SLEEP_DROP_TICKS, whichever comes first. The highest, not the first: the
   level climbs back for a while once the player has stopped working. The
   level is read only once the sleep has run SLEEP_SETTLE_TICKS on battery:
   off a charger the voltage reads high and sinks for a while with nothing
   used. */
#define SLEEP_AUTO_PERCENT     5
#define SLEEP_SETTLE_TICKS     (30 * 60 * HZ)
#define SLEEP_AUTO_MIN_HOURS   2
#define SLEEP_AUTO_MAX_HOURS   24
#define SLEEP_DROP_TICKS       (5 * 60 * HZ)
#define SLEEP_HOUR_TICKS       (60 * 60 * HZ)
/* Below this battery level the sleep powers off after SLEEP_LOW_TICKS,
   whatever Turn Off After Sleep says */
#define SLEEP_LOW_PERCENT      20
#define SLEEP_LOW_TICKS        (10 * 60 * HZ)
/* A refused power-off (the database committing) is tried again after this */
#define SLEEP_RETRY_TICKS      (60 * HZ)
/* A held Play's own press and wheel touch count as no use for the grace
   from its sleep, and after it until all has been let go the quiet time;
   never past the last */
#define SLEEP_HELD_GRACE_TICKS (3 * HZ)
#define SLEEP_HELD_QUIET_TICKS (HZ / 2)
#define SLEEP_HELD_MAX_TICKS   (10 * HZ)

static bool sleeping;
static long sleep_since;        /* time on a power input does not count */
static long sleep_event_tick;   /* last_event_tick as it fell asleep */
static long sleep_retry_tick;
static long last_event_seen;    /* last_event_tick at the latest step */
static int poweroff_choice;     /* Turn Off After Sleep */
static int level_top;           /* the highest level read asleep, or -1 */
static bool level_dropped;      /* SLEEP_AUTO_PERCENT under it, since: */
static long level_dropped_tick;

static volatile bool sleep_requested;
static volatile bool sleep_off_requested;
static volatile bool sleep_held;
static volatile bool press_kept;    /* the held Play is a screen's own */
static volatile long sleep_held_since, sleep_held_last;

/* ---- Turn Off After Sleep ----------------------------------------------- */

void idle_sleep_set_poweroff(int choice)
{
    poweroff_choice = choice;
}

/* The sleep on battery before the power-off, in ticks; -1 for none */
static long poweroff_ticks(void)
{
    static const signed char hours[] = { 0, 2, 6, 12, 24, 48, -1 };
    int h = hours[(unsigned)poweroff_choice < ARRAYLEN(hours)
                  ? poweroff_choice : 0];

    if (h < 0)
        return -1;
    if (h > 0)
        return h * SLEEP_HOUR_TICKS;
    /* Auto: mAh * percent / 100 / mA, in thousandths of an hour */
    long mh = (long)get_battery_capacity() * SLEEP_AUTO_PERCENT * 10000L
              / SLEEP_CURRENT_UA;
    mh = MAX(mh, SLEEP_AUTO_MIN_HOURS * 1000L);
    mh = MIN(mh, SLEEP_AUTO_MAX_HOURS * 1000L);
    return mh * (SLEEP_HOUR_TICKS / 1000);
}

/* Auto's measured limit: true once the sleep has taken its share */
static bool auto_share_spent(int level, long tick, long slept)
{
    if (poweroff_choice != 0 || level < 0 || slept < SLEEP_SETTLE_TICKS)
        return false;
    if (level > level_top)
        level_top = level;
    if (level_top - level < SLEEP_AUTO_PERCENT)
    {
        level_dropped = false;
        return false;
    }
    if (!level_dropped)
    {
        level_dropped = true;
        level_dropped_tick = tick;
    }
    return TIME_AFTER(tick, level_dropped_tick + SLEEP_DROP_TICKS);
}

/* ---- going to sleep and waking ------------------------------------------ */

/* The 6G's and 4G's low clock, on battery only: a charger or USB has no
   current to save, and USB, a DAC on the host port too, wants the bus
   clock */
static void sleep_clock(bool low)
{
#ifdef CPUFREQ_ASLEEP
    cpu_asleep_clock(low && !usb_host_probe_active());
#elif defined(HAVE_IDLE_SLEEP_CPU_IDLE)
    /* cpu_idle_mode() counts, so it is asked once each way */
    static bool idle;
    low = low && !usb_host_probe_active();
    if (low != idle)
    {
        idle = low;
        cpu_idle_mode(low);
    }
#else
    (void)low;
#endif
}

static void sleep_enter(bool pause)
{
    /* the Sleep Timer's and a held Play's music pauses, with its fade */
    if (pause && audio_status() == AUDIO_STATUS_PLAY)
        audio_pause();
#ifndef HAVE_IDLE_SLEEP_LCD
    if (is_backlight_on(true))
        backlight_off();
#endif
    button_queue_post(SYS_SLEEP_FLUSH, 0);
    sleeping = true;
    sleep_since = current_tick;
    level_top = -1;
    level_dropped = false;
    sleep_event_tick = last_event_seen;
    sleep_retry_tick = current_tick;
#ifdef HAVE_IDLE_SLEEP_LCD
    /* the light already out too: its off, once asleep, takes the panel */
    backlight_off();
#endif
}

static void sleep_wake(void)
{
    sleeping = false;
    sleep_off_requested = false;
    sleep_clock(false);
#ifdef HAVE_IDLE_SLEEP_LCD
    /* a wake that lit nothing (the light set to Off, a dock's play) still
       wants the panel */
    backlight_sleep_woke();
#endif
}

#ifdef HAVE_IDLE_SLEEP_LCD
void idle_sleep_lcd(bool lit)
{
    if (lit)
        lcd_enable(true);
    else if (sleeping)
        lcd_enable(false);
}
#endif

bool idle_sleep_asleep(void)
{
    return sleeping;
}

/* ---- the held Play ------------------------------------------------------ */

void idle_sleep_keep_press(void)
{
    press_kept = true;
}

bool idle_sleep_press_kept(void)
{
    return press_kept;
}

void idle_sleep_press_over(void)
{
    press_kept = false;
}

void sys_sleep(void)
{
    if (!sleep_held)
    {
        sleep_held_since = sleep_held_last = current_tick;
        sleep_held = true;
    }
    sleep_requested = true;
    backlight_off();
}

void sys_sleep_poweroff(void)
{
    sleep_off_requested = true;
}

bool idle_sleep_swallows_event(void)
{
    if (!sleep_held)
        return false;
    sleep_held_last = current_tick;
    return true;
}

bool idle_sleep_holding(void)
{
    return sleep_held;
}

/* ---- the power thread --------------------------------------------------- */

static void asleep_step(long last_event, long tick)
{
    /* a use, or music started by a dock or remote */
    if (last_event != sleep_event_tick || audio_status() == AUDIO_STATUS_PLAY)
    {
        sleep_wake();
        return;
    }
#if CONFIG_CHARGING
    if (power_input_present())
    {
        /* the hours start as it is unplugged; a held Play's power-off goes
           ahead only where the player can power off on one */
        sleep_since = tick;
        level_top = -1;
        level_dropped = false;
        sleep_clock(false);
#ifdef HAVE_POWEROFF_WHILE_CHARGING
        if (sleep_off_requested && TIME_AFTER(tick, sleep_retry_tick))
        {
            sleep_retry_tick = tick + SLEEP_RETRY_TICKS;
            sys_poweroff();
        }
#else
        sleep_off_requested = false;
#endif
        return;
    }
#endif
    sleep_clock(true);
    const long slept = tick - sleep_since;
    const long most = poweroff_ticks();
    const int level = battery_level();
    const bool spent = auto_share_spent(level, tick, slept);

    if ((sleep_off_requested
         || (most >= 0 && slept >= most) || spent
         || (level >= 0 && level < SLEEP_LOW_PERCENT
             && slept >= SLEEP_LOW_TICKS))
        && TIME_AFTER(tick, sleep_retry_tick))
    {
        /* still asleep if it is refused, and tried again later */
        sleep_retry_tick = tick + SLEEP_RETRY_TICKS;
        sys_poweroff();
    }
}

void idle_sleep_step(bool idle, long last_event, bool shutting_down)
{
    long tick = current_tick;

    last_event_seen = last_event;
    if (sleep_held
        && ((TIME_AFTER(tick, sleep_held_since + SLEEP_HELD_GRACE_TICKS)
             && TIME_AFTER(tick, sleep_held_last + SLEEP_HELD_QUIET_TICKS))
            || TIME_AFTER(tick, sleep_held_since + SLEEP_HELD_MAX_TICKS)))
        sleep_held = false;

    if (shutting_down)
        return;

    dac_idle_poll(sleeping);

    if (sleep_requested)
    {
        sleep_requested = false;
        if (!sleeping)
            sleep_enter(true);
        else if (audio_status() == AUDIO_STATUS_PLAY)
            audio_pause();
        sleep_event_tick = last_event;
        return;
    }

    if (sleeping)
    {
        asleep_step(last_event, tick);
        return;
    }

    /* a held Play's power-off belongs to its sleep: one that something woke
       during the hold is let go */
    sleep_off_requested = false;
    if (idle)
        sleep_enter(false);
}

bool idle_sleep_timer_end(bool shutting_down)
{
    /* a sound the pause does not stop (the USB sound card, the Arcade)
       powers off as before */
    if (pcm_is_playing() && audio_status() != AUDIO_STATUS_PLAY)
        return false;
    if (!shutting_down && !sleeping)
        sleep_enter(true);
    return true;
}
