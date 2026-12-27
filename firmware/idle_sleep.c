/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * See idle_sleep.h. Ported from RockWheel (ssarkisy/RockWheel), commits
 * 90608c6844 and f1cc4db68a.
 *
 * Parts: Turn Off After Sleep's hours; going to sleep and waking; the held
 * Play, from the button tick; the sleep at 32 kHz (sleep32.h,
 * from RockWheel's commits c76574400 and 9f7f74d13); the power thread's
 * step and the Sleep Timer's end, called from powermgmt.c.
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
#ifdef HAVE_SLEEP_32KHZ
#include "sleep32.h"
#endif

/* Turn Off After Using: the sleep's share of the battery is spent once the
   level has read that much below the highest it read in the sleep for
   SLEEP_DROP_TICKS. The highest, not the first: the level climbs back for a
   while once the player has stopped working. The level is read only once the
   sleep has run SLEEP_SETTLE_TICKS on battery: off a charger the voltage
   reads high and sinks for a while with nothing used. */
#define SLEEP_SETTLE_TICKS     (30 * 60 * HZ)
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
static int poweroff_percent;    /* Turn Off After Using, 0 for off */
static bool quiet_sound;
static int level_top;           /* the highest level read asleep, or -1 */
static bool level_dropped;      /* poweroff_percent under it, since: */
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

void idle_sleep_set_poweroff_used(int percent)
{
    poweroff_percent = percent;
}

void idle_sleep_set_quiet_sound(bool on)
{
    quiet_sound = on;
}

/* The sleep on battery before the power-off, in ticks; -1 for none */
static long poweroff_ticks(void)
{
    static const signed char hours[] = { 2, 6, 12, 24, 48, -1 };
    int h = hours[(unsigned)poweroff_choice < ARRAYLEN(hours)
                  ? poweroff_choice : 3];

    return h < 0 ? -1 : h * SLEEP_HOUR_TICKS;
}

/* Turn Off After Using: true once the sleep has taken its share */
static bool share_spent(int level, long tick, long slept)
{
    if (poweroff_percent <= 0 || level < 0 || slept < SLEEP_SETTLE_TICKS)
        return false;
    if (level > level_top)
        level_top = level;
    if (level_top - level < poweroff_percent)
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

#ifdef HAVE_SLEEP_32KHZ
static void deep_begin(void);
#endif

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
#ifdef HAVE_SLEEP_32KHZ
    deep_begin();
#else
    button_queue_post(SYS_SLEEP_FLUSH, 0);
#endif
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

#ifdef HAVE_SLEEP_32KHZ
/* ---- the sleep at 32 kHz ------------------------------------------------ */

/* Asleep with all done (the flush written, the disk, the LCD's controller
   and the codec off, no PCM) and on battery, the player stops until a use,
   USB, a charger, Hold, the headphones or the PMU's alarm wake it: the
   alarm for the battery's measurement each DEEP_CHECK_SECONDS, or for the
   power-off if that comes first. The sleep's hours go on by the RTC's
   seconds there. Not under DEEP_LOW_PERCENT, which leaves a low battery's
   power-off to the sleep awake, nor with a power-off within
   DEEP_SOON_SECONDS, nor in a held Play's hold. Given up for the rest of
   the sleep after a failure, after DEEP_QUICK_MAX wakes in a row within
   DEEP_QUICK_SECONDS that were no use, or after a wake over
   DEEP_LATE_SECONDS past the alarm. Each try waits DEEP_PAUSE_TICKS awake,
   from the sleep's start and from each wake, so that a use's events and
   the headphones' debounce come through first. */
#define DEEP_PAUSE_TICKS   (2 * HZ)
#define DEEP_LOW_PERCENT   (SLEEP_LOW_PERCENT + 10)
#define DEEP_CHECK_SECONDS (60 * 60)
#define DEEP_SOON_SECONDS  60
#define DEEP_QUICK_SECONDS 2
#define DEEP_QUICK_MAX     3
#define DEEP_LATE_SECONDS  120
/* the RTC's seconds over this taken for a wrong reading */
#define DEEP_SECONDS_MAX   (30L * 24 * 60 * 60)

static struct sleep32 deep;
static long flush_sent;            /* the sleep's flush's number... */
static volatile long flush_done;   /* ...and the last one written */
static long deep_after;            /* no try before this tick */
static int deep_quick;             /* quick wakes in a row */
static bool deep_off;              /* given up for this sleep */
static bool deep_jack;             /* the headphones at the last step */
static bool deep_on = true;        /* Deep Sleep */
static bool deep_wheel;            /* woken by the wheel: its use next step */
static struct idle_sleep_deep deep_report;

static void deep_begin(void)
{
    button_queue_post(SYS_SLEEP_FLUSH, ++flush_sent);
    deep_after = current_tick + DEEP_PAUSE_TICKS;
    deep_quick = 0;
    deep_off = false;
    deep_jack = headphones_inserted();
    deep_wheel = false;
}

void idle_sleep_flushed(long flush)
{
    flush_done = flush;
}

void idle_sleep_set_deep(bool on)
{
    deep_on = on;
}

const struct idle_sleep_deep *idle_sleep_deep_report(void)
{
    return &deep_report;
}

/* sleep32_sleep()'s last check, with interrupts off: still asleep as the
   step found it, nothing used since, no power-off asked for, the headphones
   as they were */
static bool deep_still(void)
{
    return sleeping && !sleep_requested && !sleep_off_requested
           && powermgmt_last_event_tick() == sleep_event_tick
           && headphones_inserted() == deep_jack;
}

/* woken from it, before at that tick */
static void deep_woke(long before)
{
    /* the RTC's time the tick didn't count: the sleep's hours go on by it */
    const bool rtc_ok = deep.rtc_read && deep.rtc_after >= deep.rtc_before;
    const time_t secs = rtc_ok ? deep.rtc_after - deep.rtc_before : 0;
    long passed = 0;
    if (rtc_ok && secs < DEEP_SECONDS_MAX)
        passed = MAX((long)secs * HZ - (current_tick - before), 0);
    sleep_since -= passed;
    if (level_dropped)
        level_dropped_tick -= passed;

    deep_report.ticks += passed;
    deep_report.times++;
    deep_report.last_woke = deep.woke;
    deep_report.last_why = SLEEP32_WHY_NONE;
    /* the filter's readings are minutes awake old, and a stay's wake gives it
       seconds: the battery's levels (Turn Off After Using, DEEP_LOW_PERCENT,
       SLEEP_LOW_PERCENT) go by the wake's own */
    if (deep.mv_after >= 0)
    {
        deep_report.mv = deep.mv_after;
        reset_battery_filter(deep.mv_after);
    }

    /* the wheel's packet that woke it was lost: the wake is its use, a touch
       or a press, as awake, taken at the next step (asleep_step()) */
    if (deep.woke & SLEEP32_BY_WHEEL)
        deep_wheel = true;
    if (passed >= DEEP_QUICK_SECONDS * HZ)
        deep_quick = 0;
    else if (++deep_quick >= DEEP_QUICK_MAX)
    {
        deep_off = true;
        deep_report.last_why = SLEEP32_WHY_QUICK;
    }
    /* the battery's checks and the power-off come by the alarm */
    if (rtc_ok && secs > deep.alarm + DEEP_LATE_SECONDS)
    {
        deep_off = true;
        deep_report.last_why = SLEEP32_WHY_LATE;
    }
}

/* The wheel's wake as a use, at the step after it (at once where
   SLEEP32_WHEEL_CHECKED), unless Hold is on by then: switching Hold on
   turns the wheel's controller off, which takes its lines low, and so may
   wake it by them before Hold's own pin has changed.
   True if it woke the sleep */
static bool deep_wheel_use(void)
{
    if (!deep_wheel)
        return false;
    deep_wheel = false;
    if (button_hold())
        return false;
    backlight_on();
    reset_poweroff_timer();
    return true;
}

/* Asleep on battery with no power-off due: left, the ticks to its power-off
   by the clock, -1 for none */
static void deep_step(long tick, long left)
{
    const bool jack = headphones_inserted();
    if (jack != deep_jack)
    {
        /* their use comes after button.c's debounce, by the tick */
        deep_jack = jack;
        deep_after = tick + DEEP_PAUSE_TICKS;
    }
    if (deep_off || TIME_BEFORE(tick, deep_after))
        return;
    deep_after = tick + DEEP_PAUSE_TICKS; /* the next try */

    const int level = battery_level();
    int why;
    if (!deep_on)
        why = SLEEP32_WHY_SETTING;
    else if (flush_done != flush_sent)
        why = SLEEP32_WHY_FLUSH;
    else if (left >= 0 && left < DEEP_SOON_SECONDS * HZ)
        why = SLEEP32_WHY_SOON;
    else if (level < DEEP_LOW_PERCENT)
        why = SLEEP32_WHY_BATTERY;
    else if (sleep_held)
        why = SLEEP32_WHY_HELD;
    else if (usb_host_probe_active())
        why = SLEEP32_WHY_USB;
    else
    {
        deep.alarm = left >= 0 ? MIN(left / HZ + 1, DEEP_CHECK_SECONDS)
                               : DEEP_CHECK_SECONDS;
        deep.still = deep_still;
        const long before = current_tick;
        sleep32_sleep(&deep);
        deep_after = current_tick + DEEP_PAUSE_TICKS;
        if (deep.status == SLEEP32_WOKE)
        {
            deep_woke(before);
#ifdef SLEEP32_WHEEL_CHECKED
            if (deep_wheel_use())
                sleep_wake();
#endif
            return;
        }
        why = deep.why;
        if (deep.status != SLEEP32_NOT_NOW)
        {
            deep_off = true;
            why = SLEEP32_WHY_FAILED;
        }
#ifdef HAVE_LCD_SLEEP
        /* the LCD's controller stays on with the light out until the LCD
           sleep setting's time, which may be Never: off now */
        else if (why == SLEEP32_WHY_SCREEN)
            backlight_lcd_sleep_asleep();
#endif
    }
    deep_report.last_why = why;
}
#endif /* HAVE_SLEEP_32KHZ */

/* ---- the power thread --------------------------------------------------- */

static void asleep_step(long last_event, long tick)
{
#ifdef HAVE_SLEEP_32KHZ
    if (deep_wheel_use())
    {
        sleep_wake();
        return;
    }
#endif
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
    const bool spent = share_spent(level, tick, slept);
    const bool due = sleep_off_requested
                     || (most >= 0 && slept >= most) || spent
                     || (level >= 0 && level < SLEEP_LOW_PERCENT
                         && slept >= SLEEP_LOW_TICKS);

    if (due && TIME_AFTER(tick, sleep_retry_tick))
    {
        /* still asleep if it is refused, and tried again later */
        sleep_retry_tick = tick + SLEEP_RETRY_TICKS;
        sys_poweroff();
    }
#ifdef HAVE_SLEEP_32KHZ
    else if (!due)
        deep_step(tick, most >= 0 ? most - slept : -1);
#endif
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
    if (pcm_is_playing() && audio_status() != AUDIO_STATUS_PLAY
        && !quiet_sound)
        return false;
    if (!shutting_down && !sleeping)
        sleep_enter(true);
    return true;
}
