/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The sleep at 32 kHz, as Apple's firmware sleeps, until an interrupt. The
 * Video's, 4G's and photo's (sleep32-ipod.c) stop the PP502x on the 32 kHz
 * clock with the 24 MHz oscillator off, the COP parked, SDRAM in
 * self-refresh and most device clocks gated; the Classic's (sleep32-6g.c)
 * the S5L8702 on the PMU's 32 kHz clock, its PLLs and 12 MHz crystal off.
 * The tick and the microsecond timer stop meanwhile: the RTC's seconds tell
 * that time. Woken by Hold either way, the headphones in or out, USB, a
 * charger on the dock connector, the wheel with Hold off (the PP502x: a
 * touch or a press; the Classic: a press, by the PMU), the Classic's inline
 * remote, and the PMU's alarm, armed for each stay only. Idle sleep
 * (idle_sleep.c) decides when. Ported from RockWheel (ssarkisy/RockWheel),
 * commits c76574400 and 9f7f74d13.
 ****************************************************************************/
#ifndef _SLEEP32_H_
#define _SLEEP32_H_

#include "config.h"

#ifdef HAVE_SLEEP_32KHZ
#include <stdbool.h>
#include <time.h>

enum sleep32_status
{
    SLEEP32_WOKE,       /* slept, and woke */
    SLEEP32_NOT_NOW,    /* not entered: a condition unmet (why), nothing
                           changed */
    SLEEP32_NOT_24MHZ,  /* not entered: the clock wasn't the one it sleeps
                           from (the PP502x's 24 MHz, PLL off; the Classic's
                           PLL2) */
    SLEEP32_NO_REFRESH, /* not entered: SDRAM didn't take self-refresh (the
                           PP502x), or the 32 kHz clock wasn't taken, or a
                           wake's wait ran out (the Classic, which then tries
                           no more until a restart) */
};

/* Why it wasn't entered: sleep32_sleep()'s, then idle_sleep.c's own */
enum sleep32_why
{
    SLEEP32_WHY_NONE = 0,
    SLEEP32_WHY_CLOCK,     /* boosted, or not at the clock it sleeps from */
    SLEEP32_WHY_POWER,     /* a power input */
    SLEEP32_WHY_DISK,      /* the disk powered */
    SLEEP32_WHY_SCREEN,    /* the LCD or its controller powered */
    SLEEP32_WHY_SOUND,     /* PCM, or the codec out of standby */
    SLEEP32_WHY_HOLD,      /* a change of Hold the tick hasn't taken yet */
    SLEEP32_WHY_TIMER,     /* the user timer in use: nothing would wake it
                              on time */
    SLEEP32_WHY_CLICKER,   /* the clicker sounding: its PWM's clock is
                              gated */
    SLEEP32_WHY_ACCESSORY, /* an accessory on the dock connector, whose
                              Play could not wake it, or the Classic's
                              inline remote's line low */
    SLEEP32_WHY_PMU,       /* the PMU's registers unread, unwritten, or not
                              as Apple's firmware leaves them; or its clock
                              at a date it doesn't count to (unset); or an
                              event of its waiting (the Classic) */
    SLEEP32_WHY_CHANGED,   /* struct sleep32's still() said no */
    SLEEP32_WHY_FLUSH,     /* idle_sleep.c's: the sleep's flush not done */
    SLEEP32_WHY_BATTERY,   /* ...under its level */
    SLEEP32_WHY_SOON,      /* ...a power-off due, or within a minute */
    SLEEP32_WHY_HELD,      /* ...a held Play's hold */
    SLEEP32_WHY_FAILED,    /* ...a failed try: given up for this sleep */
    SLEEP32_WHY_QUICK,     /* ...quick wakes in a row: given up so */
    SLEEP32_WHY_LATE,      /* ...woken well after its alarm, which then
                              didn't wake it: given up so */
    SLEEP32_WHY_USB,       /* ...a DAC on the host port, whose bus it would
                              stop */
    SLEEP32_WHY_SETTING,   /* ...switched off by Deep Sleep */
    SLEEP32_WHY_COUNT
};

/* What it found set as it woke, struct sleep32's woke */
#define SLEEP32_BY_WHEEL 0x01 /* the wheel's controller */
#define SLEEP32_BY_HOLD  0x02
#define SLEEP32_BY_JACK  0x04 /* the headphones, or the inline remote */
#define SLEEP32_BY_USB   0x08
#define SLEEP32_BY_DOCK  0x10 /* a charger on the dock connector */
#define SLEEP32_BY_ALARM 0x20 /* the PMU's alarm */
#define SLEEP32_BY_PMU   0x40 /* another of the PMU's events (the Classic:
                                 an accessory's) */
#define SLEEP32_BY_OTHER 0x80 /* none of those seen */

/* The Classic's frame reports a wake by the wheel only once Hold has had
   time to show switching on: its use needn't wait for the power thread's
   next step */
#if CONFIG_CPU == S5L8702
#define SLEEP32_WHEEL_CHECKED
#endif

struct sleep32
{
    /* in */
    long alarm;          /* the PMU's alarm after so many seconds, 1 or
                            more: a wake by the clock */
    bool (*still)(void); /* with interrupts off just before: false refuses */
    /* out */
    int status;          /* enum sleep32_status */
    int why;             /* enum sleep32_why, for SLEEP32_NOT_NOW */
    unsigned int woke;   /* SLEEP32_BY_ */
    bool rtc_read;       /* both RTC readings made */
    time_t rtc_before, rtc_after;
    int mv_before, mv_after; /* the battery read at once, -1 for none */
};

/* From the power thread, asleep with nothing left to do: the disk, PCM, the
   LCD or its controller and the codec off, on battery, no timer user,
   unboosted. Returns s->status; with SLEEP32_WOKE, the use that woke it is
   served as it comes, but the wheel's packet that woke it is lost: its
   receiver had no clock, and the controller doesn't send it again. */
int sleep32_sleep(struct sleep32 *s);

/* sleep32.c's, for both frames. The PMU's alarm: its registers from second
   to year, and the year register's value that keeps it off, 2099, which
   never comes */
#define SLEEP32_ALARM_REGS     7
#define SLEEP32_ALARM_YEAR_OFF 0x99

/* The RTC's seconds; false for a date the clock never counts to, as an
   unset one's day 0, which the alarm's, from gmtime_r(), would never
   match */
bool sleep32_rtc_seconds(time_t *t);

/* The alarm's registers for t, the weekday's at a value not compared;
   false outside 2000 to 2098 */
bool sleep32_alarm_regs(time_t t, unsigned char at[SLEEP32_ALARM_REGS]);

/* button-clickwheel.c's, from sleep32_sleep(). On the PP502x, with
   interrupts off after a wake by the wheel: the controller asked which
   buttons are held, as Apple's firmware asks after its sleep, and those
   taken as pressed, so that a press still held acts as it would have
   awake; a packet already waiting is left to its interrupt, and an answer
   too late for the query reaches it too, which takes its buttons as a
   packet's. On the Classic, after any stay with Hold off, with interrupts
   on and the PMU's bus let go: the receiver set up again and the event the
   controller holds taken, as Apple's firmware does after its sleep. */
void button_wheel_woke(void);
#endif /* HAVE_SLEEP_32KHZ */

#endif /* _SLEEP32_H_ */
