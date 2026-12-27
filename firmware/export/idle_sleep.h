/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Idle sleep: idle time, a held Play and the Sleep Timer's end put the player
 * to sleep, dark with everything kept in memory, instead of powering it off.
 * Any use wakes it on the screen it was showing. It powers off after Turn Off
 * After Sleep's hours of sleep on battery (on Auto, also once it has used 5 %
 * of the battery), or after 10 minutes of it below 20 %. Ported from
 * RockWheel (ssarkisy/RockWheel).
 ****************************************************************************/
#ifndef _IDLE_SLEEP_H_
#define _IDLE_SLEEP_H_

#include <stdbool.h>
#include "config.h"

#ifdef HAVE_IDLE_SLEEP
#include "queue.h"

/* To the UI thread as the player falls asleep: write what a power-off
   would. Only default_event_handler() writes it; a screen that reads the
   button queue itself (the USB screen, while a computer holds the disk)
   drops it, and a reset in that sleep loses what it would have written */
#define SYS_SLEEP_FLUSH MAKE_SYS_EVENT(SYS_EVENT_CLS_POWER, 5)

/* A held Play, from the button tick: dark at once, asleep at the power
   thread's next step */
void sys_sleep(void);
/* Play held on past that sleep: the power-off, at the next step. On a power
   input only with HAVE_POWEROFF_WHILE_CHARGING; elsewhere it stays asleep */
void sys_sleep_poweroff(void);
/* A screen that acts on a held Play keeps that press from sleeping or
   powering off, and its release is posted as any other; the button tick
   asks whether it is kept, and ends it as Play is let go */
void idle_sleep_keep_press(void);
bool idle_sleep_press_kept(void);
void idle_sleep_press_over(void);
bool idle_sleep_asleep(void);
/* Turn Off After Sleep's choice: 2 h, 6 h, 12 h, 24 h, 2 days, Never */
void idle_sleep_set_poweroff(int choice);
/* Turn Off After Using: the percent of the battery a sleep may use, 0 for
   no limit */
void idle_sleep_set_poweroff_used(int percent);
/* A sound that fades out by itself once asleep, as the radio's static:
   while it plays the Sleep Timer's end sleeps rather than powering off */
void idle_sleep_set_quiet_sound(bool on);

/* powermgmt.c's hooks, all from the power thread but the first */

/* reset_poweroff_timer(): true for a held Play's own press and wheel touch,
   which must not wake the sleep they asked for */
bool idle_sleep_swallows_event(void);
/* backlight_on(): true while that held Play lasts, whose wheel touch must
   not light the screen either */
bool idle_sleep_holding(void);
/* In place of the idle power-off. `idle` is the idle time already run out,
   with nothing playing and no USB; `last_event` is last_event_tick. */
void idle_sleep_step(bool idle, long last_event, bool shutting_down);
/* At the Sleep Timer's end: true if it slept, false to power off as before */
bool idle_sleep_timer_end(bool shutting_down);

#ifdef HAVE_IDLE_SLEEP_LCD
/* From the backlight thread: the panel on before the light, and into
   standby as the light goes off if asleep */
void idle_sleep_lcd(bool lit);
#endif

#ifdef HAVE_SLEEP_32KHZ
/* SYS_SLEEP_FLUSH's data is its number: the handler passes it back here once
   written, and the sleep at 32 kHz waits for it */
void idle_sleep_flushed(long flush);
/* Deep Sleep: false keeps every sleep out of the one at 32 kHz */
void idle_sleep_set_deep(bool on);
/* The sleep at 32 kHz so far, for the Battery Log */
struct idle_sleep_deep
{
    long ticks;               /* its time, which current_tick did not count */
    int mv;                   /* the battery as it last woke, 0 before */
    unsigned int times;
    unsigned char last_woke;  /* SLEEP32_BY_ bits */
    unsigned char last_why;   /* the last refusal's SLEEP32_WHY_, or none */
};
const struct idle_sleep_deep *idle_sleep_deep_report(void);
#endif
#endif /* HAVE_IDLE_SLEEP */

#endif /* _IDLE_SLEEP_H_ */
