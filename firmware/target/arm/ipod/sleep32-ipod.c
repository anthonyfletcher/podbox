/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#include <stddef.h>
#include <string.h>
#include <time.h>
#include "config.h"
#include "system.h"
#include "kernel.h"
#include "adc.h"
#include "power.h"
#include "button.h"
#include "lcd.h"
#include "rtc.h"
#include "i2c-pp.h"
#include "pcf50605.h"
#include "pcf5060x.h"
#include "timer.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "dac_standby.h"
#include "piezo.h"
#include "sleep32.h"

/* The frame around sleep32-as-pp.S, on the Video (PP5022), the 4G, the
   photo and the mini 1G (PP5020): what must be so before it, the wakes armed, the PMU's
   alarm set and put off again, the timers stopped and started again, the
   RTC's seconds. From RockWheel (ssarkisy/RockWheel), commit c76574400,
   which is the Video's; the 4G's and photo's differ in the pins below. */

struct sleep32_io
{
    unsigned long cpsr; /* the caller's, kept outside SDRAM */
};

/* the offset sleep32-as-pp.S uses */
_Static_assert(offsetof(struct sleep32_io, cpsr) == 0, "IO_CPSR");

/* in IRAM: the routine writes it with SDRAM in self-refresh */
static struct sleep32_io io IBSS_ATTR;

/* sleep32-as-pp.S: 0 slept, 1 not at 24 MHz without the PLL, 2 SDRAM
   didn't acknowledge self-refresh */
int sleep32_iram(struct sleep32_io *io);

#define HOLD_PIN   0x20 /* GPIOA, high with Hold off (button_hold()) */
#define PMU_PIN    0x40 /* GPIOA, the PCF50605's INT, low while an event
                           unmasked in INT1M-INT3M waits in INT1-INT3, which
                           their read clears; on the Video GPIOF 0x04 is the
                           same line. The 4G's and photo's is taken to be the
                           same pin, which nothing else uses there: Apple's
                           firmware arms all of GPIOA at its low before it
                           sleeps. A wrong pin shows as quick wakes or as an
                           alarm that never wakes it (idle_sleep.c) */
#define JACK_PIN   0x80 /* GPIOA, high with headphones in */
#ifdef IPOD_MINI
/* the mini's buttons, Hold and its wheel's two lines are GPIO inputs whose
   interrupts its button driver keeps armed at the level a change gives
   (button-mini1g.c), so they wake it as they are, and the press stays
   pending for that driver once interrupts are on again */
#define MINI_KEY_PINS   0x1f /* GPIOA: Select, Menu, Play, Right, Left */
#define MINI_WHEEL_PINS 0x30 /* GPIOB */
#endif
#define WHEEL_PINS 0x60 /* GPIOB, the wheel's controller's two lines to its
                           receiver, in their function (not GPIO): high
                           between its packets, low with Hold on, the
                           controller off */
#ifdef IPOD_VIDEO
#define DOCK_PORT  GPIOL
#define DOCK_PIN   0x08 /* low with a charger on the dock connector
                           (power_input_status()) */
#define USB_PORT   GPIOL
#define USB_PIN    0x10 /* USB's detect: armed by its driver
                           (usb-fw-pp502x.c), and served by it */
#define BCM_POWER  0x4000 /* GPO32: the LCD's controller powered
                             (lcd-video.c) */
/* the GPIO groups' interrupts this turns on and off again: GPIO2's (ports
   I-L) is on for USB's detect (usb-fw-pp502x.c), and irq_handler() serves
   no GPIO0 or GPIO1 interrupt on this target, so theirs are off */
#define HI_INT_OURS (GPIO_HI_INT_MASK(GPIOA) | GPIO_HI_INT_MASK(GPIOE))
#else /* IPOD_4G, IPOD_COLOR, IPOD_MINI */
#define DOCK_PORT  GPIOC
#define DOCK_PIN   0x04 /* C2, FireWire's power: low with a charger
                           (power_input_status()) */
#define USB_PORT   GPIOD
#define USB_PIN    0x08 /* USB's detect: armed by its driver
                           (usb-fw-pp502x.c), and served by it */
#define FW_PIN     0x02 /* GPIOC, FireWire's detect: the same */
/* GPIO0's (ports A-D) is on for USB's and FireWire's detect, and stays */
#define HI_INT_OURS 0
#endif
/* the wheel's receiver (button-clickwheel.c) */
#define OPTO_CTL  (*(volatile unsigned long *)0x7000c100)
#define OPTO_STAT (*(volatile unsigned long *)0x7000c104)
#define OPTO_RX_READY 0x04000000

#ifdef IPOD_VIDEO
/* an accessory on the dock connector, as the iAP's detect has it
   (uart-pp.c). Known on the Video only: the photo's has read under it on
   battery with nothing known on its connector, so the 4G and photo sleep
   with a dock on, whose Play may then not wake them */
#define ACCESSORY_ADC_MAX 10
#endif

/* the PCF50605's alarm (rtc_pcf50605.c): INT1's bit, the second's beside
   it, which must stay masked; the weekday's register at this value isn't
   compared; the year 2099 in its register never comes, the alarm off */
#define PMU_INT1_ALARM   0x80
#define PMU_INT1_SECOND  0x40
#define PMU_WEEKDAY_ANY  0x07
#define PMU_YEAR_NEVER   0x99

/* The first unmet condition, of those that make a DMA transfer, an I2C or
   I2S transfer, a clock that someone waits on or a timer impossible
   meanwhile, and of Hold as the wheel's sensor has it; checked again with
   interrupts off */
static int sleep32_why(bool hold)
{
    if (cpu_frequency != CPUFREQ_DEFAULT || get_cpu_boost_counter() != 0)
        return SLEEP32_WHY_CLOCK;
    if (power_input_status() != POWER_INPUT_NONE)
        return SLEEP32_WHY_POWER;
    if (ide_powered())
        return SLEEP32_WHY_DISK;
    if (lcd_active()
#ifdef BCM_POWER
        || (GPO32_VAL & BCM_POWER)
#endif
       )
        return SLEEP32_WHY_SCREEN;
    if (pcm_is_playing() || !dac_in_standby()
#ifdef HAVE_RECORDING
        || pcm_is_recording()
#endif
       )
        return SLEEP32_WHY_SOUND;
#ifndef IPOD_MINI
    /* the sensor is off with Hold on, on with it off (button-clickwheel.c):
       else the tick hasn't taken a change yet, and the wheel's lines aren't
       what they are armed by */
    if (!(DEV_EN & DEV_OPTO) != hold)
        return SLEEP32_WHY_HOLD;
#else
    (void)hold;
#endif
    if (pfn_timer != NULL)
        return SLEEP32_WHY_TIMER;
    /* a tone its caller waits out yielding, not on the timer, keeps its
       PWM on meanwhile (piezo.c) */
    if (piezo_busy())
        return SLEEP32_WHY_CLICKER;
    return SLEEP32_WHY_NONE;
}

/* The RTC's seconds; false for a date the clock never counts to, as an
   unset one's day 0, which the alarm's, from gmtime_r(), would never
   match */
static bool rtc_seconds(time_t *t)
{
    struct tm tm, back;
    if (rtc_read_datetime(&tm) != 0)
        return false;
    *t = mktime(&tm);
    gmtime_r(t, &back);
    return back.tm_sec == tm.tm_sec && back.tm_min == tm.tm_min
           && back.tm_hour == tm.tm_hour && back.tm_mday == tm.tm_mday
           && back.tm_mon == tm.tm_mon && back.tm_year == tm.tm_year;
}

/* the battery, read at once: the ADC's reading kept from before the sleep
   is the tick's, which didn't count it (adc-ipod-pcf.c); scaled as
   powermgmt-ipod-pcf.c's _battery_voltage() */
static int battery_mv_now(void)
{
    return (adc_scan(ADC_UNREG_POWER) * 6000) >> 10;
}

/* The PMU's alarm at t: second, minute, hour, day, month and year, the
   weekday not compared, the year written last (pcf50605_write_multiple()
   writes in order), so that until then the year there keeps it off; read
   back. False with it not set, which pmu_alarm_off() then makes sure of */
static bool pmu_alarm_set(time_t t)
{
    struct tm tm;
    gmtime_r(&t, &tm);
    /* 2000 to 2098: 2099 is the year that marks it off */
    if (tm.tm_year < 100 || tm.tm_year >= 199)
        return false;
    const unsigned char at[7] =
    {
        DEC2BCD(tm.tm_sec), DEC2BCD(tm.tm_min), DEC2BCD(tm.tm_hour),
        PMU_WEEKDAY_ANY, DEC2BCD(tm.tm_mday), DEC2BCD(tm.tm_mon + 1),
        DEC2BCD(tm.tm_year - 100),
    };
    unsigned char back[7];
    pcf50605_write_multiple(PCF5060X_RTCSCA, at, sizeof(at));
    return pcf50605_read_multiple(PCF5060X_RTCSCA, back, sizeof(back)) == 0
           && memcmp(at, back, sizeof(at)) == 0;
}

/* ...and off, as rtc_init() puts one off: read back, and written again
   after a failed transfer. One left on (three failures) fires once, at its
   time within the hour, and is dead then: this firmware's power-off doesn't
   let the alarm wake the iPod (pcf50605_standby_mode()), and the next
   boot's rtc_init() puts it off */
static void pmu_alarm_off(void)
{
    for (int i = 0; i < 3; i++)
    {
        unsigned char year;
        pcf50605_write(PCF5060X_RTCYRA, PMU_YEAR_NEVER);
        if (pcf50605_read_multiple(PCF5060X_RTCYRA, &year, 1) == 0
            && year == PMU_YEAR_NEVER)
            return;
    }
}

/* A GPIO interrupt at the level given, by pin; its old INT_LEV returned.
   Level-triggered: a pin already at it fires at once */
static unsigned long gpio_arm(int port, unsigned long mask,
                              unsigned long level)
{
    const unsigned long was = GPIO_INT_LEV(port) & mask;
    GPIO_CLEAR_BITWISE(GPIO_INT_EN(port), mask);
    GPIO_WRITE_BITWISE(GPIO_INT_LEV(port), level & mask, mask);
    GPIO_INT_CLR(port) = mask;
    GPIO_SET_BITWISE(GPIO_INT_EN(port), mask);
    return was;
}

/* ...and off again, its status first: irq_handler() serves none of these,
   and one left on would come back for ever */
static unsigned long gpio_disarm(int port, unsigned long mask,
                                 unsigned long was)
{
    const unsigned long stat = GPIO_INT_STAT(port) & mask;
    GPIO_CLEAR_BITWISE(GPIO_INT_EN(port), mask);
    GPIO_INT_CLR(port) = mask;
    GPIO_WRITE_BITWISE(GPIO_INT_LEV(port), was, mask);
    return stat;
}

int sleep32_sleep(struct sleep32 *s)
{
    s->status = SLEEP32_NOT_NOW;
    s->woke = 0;
    s->rtc_read = false;
    s->mv_before = s->mv_after = -1;

    /* Hold as the wheel's lines are armed by: with it on, the controller
       is off and they're low */
    const bool hold = button_hold();
    const bool jack = headphones_inserted();
    s->why = sleep32_why(hold);
    if (s->why != SLEEP32_WHY_NONE)
        return s->status;
#ifdef ACCESSORY_ADC_MAX
    /* asleep, its SER0 clock gated, a remote's or a dock's Play wouldn't
       wake it */
    if (adc_scan(ADC_ACCESSORY) < ACCESSORY_ADC_MAX)
    {
        s->why = SLEEP32_WHY_ACCESSORY;
        return s->status;
    }
#endif

    /* No transfer on the PMU's and the codec's bus while its clock is gated,
       and none by another thread from the alarm's setting to its end: a
       power-off's (pcf50605_standby_mode()) waits for it. Its transfers may
       yield (i2c-pp.c), so none with interrupts off */
    i2c_lock();
    s->mv_before = battery_mv_now();
    const bool rtc_before = rtc_seconds(&s->rtc_before);
    /* The PMU's line let go: INT1-INT3 read, which clears them; then its
       alarm. The masks stay as Apple's firmware left them, the alarm
       unmasked and the second's tick masked; other events it left unmasked
       wake it as they wake Apple's sleep */
    unsigned char masks[3], ints[3];
    if (!rtc_before
        || pcf50605_read_multiple(PCF5060X_INT1M, masks, sizeof(masks)) != 0
        || (masks[0] & (PMU_INT1_ALARM | PMU_INT1_SECOND)) != PMU_INT1_SECOND
        || pcf50605_read_multiple(PCF5060X_INT1, ints, sizeof(ints)) != 0
        || s->alarm < 1 || !pmu_alarm_set(s->rtc_before + s->alarm))
    {
        pmu_alarm_off();
        i2c_unlock();
        s->why = SLEEP32_WHY_PMU;
        return s->status;
    }

    const int oldlevel = disable_interrupt_save(IRQ_FIQ_STATUS);
    /* no change of the clock by the other core meanwhile, which suspends
       this one to make it (scale_suspend_core()) */
    cpu_boost_lock();
    s->why = sleep32_why(hold);
    if (s->why == SLEEP32_WHY_NONE
        && (button_hold() != hold || headphones_inserted() != jack
            || (s->still && !s->still())))
        s->why = SLEEP32_WHY_CHANGED;
    if (s->why != SLEEP32_WHY_NONE)
    {
        cpu_boost_unlock();
        restore_interrupt(oldlevel);
        pmu_alarm_off();
        i2c_unlock();
        return s->status;
    }

    /* the tick stopped, as Apple's firmware stops it: its timer would wake
       the CPU each 10 ms; one due now is dropped */
    TIMER1_CFG = 0;
    (void)TIMER1_VAL;

    /* Each pin armed at the level a change gives, or the PMU's line at its
       low: a change between the reading and the wait wakes it at once. The
       wheel's lines only with its controller on (Hold off), at their low as
       a packet begins, as Apple's firmware arms its line B6 */
#ifdef IPOD_MINI
    const unsigned long gpioa_mask = JACK_PIN | PMU_PIN;
#else
    const unsigned long gpioa_mask = HOLD_PIN | JACK_PIN | PMU_PIN;
#endif
#ifndef IPOD_VIDEO
    /* the PMU's line an input, as Apple's firmware leaves all of GPIOA */
    GPIO_SET_BITWISE(GPIOA_ENABLE, PMU_PIN);
    GPIO_CLEAR_BITWISE(GPIOA_OUTPUT_EN, PMU_PIN);
#endif
    const unsigned long gpioa_was =
        gpio_arm(GPIOA, gpioa_mask, ~GPIOA_INPUT_VAL & (HOLD_PIN | JACK_PIN));
    const bool wheel = (DEV_EN & DEV_OPTO) != 0;
    const unsigned long wheel_was =
        wheel ? gpio_arm(GPIOB, WHEEL_PINS, ~GPIOB_INPUT_VAL & WHEEL_PINS) : 0;
    const unsigned long dock_was = gpio_arm(DOCK_PORT, DOCK_PIN, 0);
    const unsigned long hi_added =
        (GPIO_HI_INT_MASK(GPIOA) | GPIO_HI_INT_MASK(GPIOB)
         | GPIO_HI_INT_MASK(DOCK_PORT)) & HI_INT_OURS;
    CPU_HI_INT_EN = hi_added;

    memset(&io, 0, sizeof(io));
    const int rc = sleep32_iram(&io);

    /* what woke it, as it was set: USB's detect is its driver's, served
       once interrupts are on, as FireWire's is */
    const unsigned long usb =
        GPIO_INT_STAT(USB_PORT) & GPIO_INT_EN(USB_PORT) & USB_PIN;
#ifdef FW_PIN
    const unsigned long firewire = GPIOC_INT_STAT & GPIOC_INT_EN & FW_PIN;
#endif
    /* the wheel's receiver reset, as Apple's firmware resets it after its
       wake (its 0x27ea44) and ipod_4g_button_read() after a bad packet:
       without its clock asleep it may hold part of one. Not with a packet
       waiting, which its interrupt reads; never with its clock off (Hold),
       when Rockbox never reads it */
    if ((DEV_EN & DEV_OPTO) && !(OPTO_STAT & OPTO_RX_READY))
    {
        OPTO_CTL &= ~0x60000000;
        OPTO_STAT |= OPTO_RX_READY;
        OPTO_CTL |= 0x60000000;
    }

#ifdef IPOD_MINI
    /* read before its driver's interrupt takes them */
    const unsigned long mini_keys =
        (GPIOA_INT_STAT & GPIOA_INT_EN & MINI_KEY_PINS)
        | (GPIOB_INT_STAT & GPIOB_INT_EN & MINI_WHEEL_PINS);
    const unsigned long mini_hold = GPIOA_INT_STAT & GPIOA_INT_EN & HOLD_PIN;
#endif
    const unsigned long gpioa_int = gpio_disarm(GPIOA, gpioa_mask, gpioa_was);
    const unsigned long wheel_int =
        wheel ? gpio_disarm(GPIOB, WHEEL_PINS, wheel_was) : 0;
    const unsigned long dock_int = gpio_disarm(DOCK_PORT, DOCK_PIN, dock_was);
    if (hi_added)
        CPU_HI_INT_DIS = hi_added;
    /* the wheel's lines go low as Hold switching on turns its controller
       off: theirs is the wheel's wake only with Hold still off, and its use
       only with Hold off still at the power thread's next step, as Hold's
       pin may change after them (idle_sleep.c). The buttons held asked for
       before the next packet's interrupt; the lines' own interrupts are off
       again, and the query is in SDRAM, out of its self-refresh now */
#ifdef IPOD_MINI
    (void)wheel_int;
    const bool by_wheel = rc == 0 && mini_keys && !button_hold();
#else
    const bool by_wheel = rc == 0 && wheel_int && !button_hold();
    if (by_wheel)
        button_wheel_woke();
#endif

    /* as tick_start() starts it */
    TIMER1_CFG = 0;
    (void)TIMER1_VAL;
    TIMER1_CFG = 0xc0000000 | (1000000 / HZ - 1);

    cpu_boost_unlock();
    /* what woke it served now: the wheel's packet, USB's insert */
    restore_interrupt(oldlevel);

    /* the PMU's events read, which lets its line go again, and its alarm
       off, before anything else may use the bus */
    const bool pmu_read =
        pcf50605_read_multiple(PCF5060X_INT1, ints, sizeof(ints)) == 0;
    pmu_alarm_off();

    if (rc == 0)
    {
        if (by_wheel)
            s->woke |= SLEEP32_BY_WHEEL;
        if (gpioa_int & HOLD_PIN)
            s->woke |= SLEEP32_BY_HOLD;
#ifdef IPOD_MINI
        if (mini_hold)
            s->woke |= SLEEP32_BY_HOLD;
#endif
        if (gpioa_int & JACK_PIN)
            s->woke |= SLEEP32_BY_JACK;
        if (usb)
            s->woke |= SLEEP32_BY_USB;
        if (dock_int)
            s->woke |= SLEEP32_BY_DOCK;
#ifdef FW_PIN
        if (firewire)
            s->woke |= SLEEP32_BY_DOCK;
#endif
        if (gpioa_int & PMU_PIN)
        {
            /* the events unmasked: the masked ones are set in INT1-INT3 too,
               but don't reach the line */
            unsigned char unmasked[3] = {0};
            for (int i = 0; pmu_read && i < 3; i++)
                unmasked[i] = ints[i] & ~masks[i];
            if (unmasked[0] & PMU_INT1_ALARM)
                s->woke |= SLEEP32_BY_ALARM;
            if ((unmasked[0] & ~PMU_INT1_ALARM) || unmasked[1] || unmasked[2]
                || !(s->woke & SLEEP32_BY_ALARM))
                s->woke |= SLEEP32_BY_PMU;
        }
        if (!s->woke)
            s->woke = SLEEP32_BY_OTHER;
    }

    s->status = rc == 0 ? SLEEP32_WOKE
              : rc == 1 ? SLEEP32_NOT_24MHZ : SLEEP32_NO_REFRESH;
    s->rtc_read = rtc_seconds(&s->rtc_after);
    s->mv_after = battery_mv_now();
    i2c_unlock();
    return s->status;
}
