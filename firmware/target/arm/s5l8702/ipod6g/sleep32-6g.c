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
#include "timer.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "dac_standby.h"
#include "piezo.h"
#include "usb.h"
#include "s5l87xx.h"
#include "i2c-s5l8702.h"
#include "pmu-target.h"
#include "sleep32.h"

/* The frame around sleep32-as-6g.S, as sleep32-ipod.c is the PP502x's:
   what must be so before it, the wakes armed, the PMU's alarm set and put
   off again (its registers from sleep32.c), the PMU's events read and
   served, the wheel's receiver set up again. The codec is already in
   PDN_CODEC, put there by its standby (cs42l55-standby.c) while MCLK ran.
   From RockWheel (ssarkisy/RockWheel), commit 9f7f74d13. */

struct sleep32_io
{
    unsigned long cpsr;    /* the caller's, kept outside SDRAM */
    unsigned long cp15;    /* the MMU's and the caches' control */
    /* the registers as they were, put back on the way out */
    unsigned long miucon, miu14;
    unsigned long clkcon0, clkcon2, clkcon3, clkcon4, clkcon5;
    unsigned long pllmode, pllmod2, pwrcon0, pwrcon1, alvcon;
    /* the waits' polls: the 32 kHz clock taken, the crystal and the PLLs
       back; a bound's own if it ran out */
    unsigned long polls_osc1, polls_osc0, polls_pll;
};

/* the offsets sleep32-as-6g.S uses */
_Static_assert(offsetof(struct sleep32_io, cpsr) == 0, "IO_CPSR");
_Static_assert(offsetof(struct sleep32_io, cp15) == 4, "IO_CP15");
_Static_assert(offsetof(struct sleep32_io, miucon) == 8, "IO_MIUCON");
_Static_assert(offsetof(struct sleep32_io, miu14) == 12, "IO_MIU14");
_Static_assert(offsetof(struct sleep32_io, clkcon0) == 16, "IO_CLKCON0");
_Static_assert(offsetof(struct sleep32_io, clkcon2) == 20, "IO_CLKCON2");
_Static_assert(offsetof(struct sleep32_io, clkcon3) == 24, "IO_CLKCON3");
_Static_assert(offsetof(struct sleep32_io, clkcon4) == 28, "IO_CLKCON4");
_Static_assert(offsetof(struct sleep32_io, clkcon5) == 32, "IO_CLKCON5");
_Static_assert(offsetof(struct sleep32_io, pllmode) == 36, "IO_PLLMODE");
_Static_assert(offsetof(struct sleep32_io, pllmod2) == 40, "IO_PLLMOD2");
_Static_assert(offsetof(struct sleep32_io, pwrcon0) == 44, "IO_PWRCON0");
_Static_assert(offsetof(struct sleep32_io, pwrcon1) == 48, "IO_PWRCON1");
_Static_assert(offsetof(struct sleep32_io, alvcon) == 52, "IO_ALVCON");
_Static_assert(offsetof(struct sleep32_io, polls_osc1) == 56, "IO_POLLS_OSC1");
_Static_assert(offsetof(struct sleep32_io, polls_osc0) == 60, "IO_POLLS_OSC0");
_Static_assert(offsetof(struct sleep32_io, polls_pll) == 64, "IO_POLLS_PLL");

/* in IRAM: the routine writes it with SDRAM in self-refresh */
static struct sleep32_io io IBSS_ATTR;

/* sleep32-as-6g.S: 0 slept and woke, 1 not entered, 2 the 32 kHz clock not
   taken, 3 slept and woke with a wait on the way out run out */
int sleep32_iram(struct sleep32_io *io);

/* A wait on the way out ran out, or the 32 kHz clock wasn't taken: the
   hardware didn't do as Apple's firmware has it do, and it isn't asked
   again until a restart */
static bool sleep32_failed;

/* the pins this arms, by their GPIO numbers (EIC_GROUP(), EIC_INDEX()) */
#define JACK_GPIO  0x56 /* PDAT10 bit 6, high with headphones in
                           (headphones_inserted()) */
#define MIKEY_GPIO 0x76 /* E6, the inline remote's chip's line, low for an
                           event, a pulled-up input on the models with it
                           (gpio_init(), rec_hw_ver 1) */
extern int rec_hw_ver;
#define GPIO_HIGH(n) ((PDAT((n) >> 3) & (1 << ((n) & 7))) != 0)

/* the wheel's receiver's clock, off with Hold on (button-clickwheel.c) */
#define CWHEEL_GATED() \
    ((PWRCON(CLOCKGATE_CWHEEL >> 5) & (1 << (CLOCKGATE_CWHEEL & 31))) != 0)

/* The first unmet condition, of those that make a DMA transfer, an I2C or
   I2S transfer, a clock that someone waits on or a timer impossible
   meanwhile, and of Hold as the wheel's receiver has it; checked again with
   interrupts off. The clock is the unboosted one, 54 MHz or the sleep's
   27 MHz (clock-asleep-6g.c), both on PLL2 */
static int sleep32_why(bool hold)
{
    if ((cpu_frequency != CPUFREQ_DEFAULT && cpu_frequency != CPUFREQ_ASLEEP)
        || get_cpu_boost_counter() != 0)
        return SLEEP32_WHY_CLOCK;
    /* until an unplug is handled USB's controller is still on */
    if (power_input_status() != POWER_INPUT_NONE || usb_inserted())
        return SLEEP32_WHY_POWER;
    if (ide_powered())
        return SLEEP32_WHY_DISK;
    if (lcd_active())
        return SLEEP32_WHY_SCREEN;
    if (pcm_is_playing() || !dac_in_standby()
#ifdef HAVE_RECORDING
        || pcm_is_recording()
#endif
       )
        return SLEEP32_WHY_SOUND;
    /* the receiver's clock is off with Hold on, on with it off
       (button-clickwheel.c): else the tick hasn't taken a change yet, and
       the buttons' events aren't what they are unmasked by */
    if (CWHEEL_GATED() != hold)
        return SLEEP32_WHY_HOLD;
    if (pfn_timer != NULL)
        return SLEEP32_WHY_TIMER;
    /* a tone its caller waits out yielding, not on the timer, keeps its
       PWM on meanwhile (piezo-6g.c) */
    if (piezo_busy())
        return SLEEP32_WHY_CLICKER;
    return SLEEP32_WHY_NONE;
}

/* The PCF50635's alarm (rtc-6g.c) at t, the year written last (a transfer
   writes in order), so that until then the year there keeps it off; read
   back. False with it not set, which pmu_alarm_off() then makes sure of */
static bool pmu_alarm_set(time_t t)
{
    unsigned char at[SLEEP32_ALARM_REGS], back[SLEEP32_ALARM_REGS];
    if (!sleep32_alarm_regs(t, at))
        return false;
    return pmu_write_multiple(PCF5063X_REG_RTCSCA, sizeof(at), at) == 0
           && pmu_read_multiple(PCF5063X_REG_RTCSCA, sizeof(back), back) == 0
           && memcmp(at, back, sizeof(at)) == 0;
}

/* ...and off, as rtc_init() puts one off: read back, and written again
   after a failed transfer. One left on (three failures) fires once, at its
   time within the hour, as an event the PMU's thread doesn't serve, and is
   dead then: power_off() doesn't let the alarm wake the iPod (OOCWAKE), and
   the next boot's rtc_init() puts it off */
static void pmu_alarm_off(void)
{
    for (int i = 0; i < 3; i++)
    {
        unsigned char year = 0;
        if (pmu_write(PCF5063X_REG_RTCYRA, SLEEP32_ALARM_YEAR_OFF) == 0
            && pmu_read_multiple(PCF5063X_REG_RTCYRA, 1, &year) == 0
            && year == SLEEP32_ALARM_YEAR_OFF)
            return;
    }
}

/* Each VIC's stack of the priorities its interrupts took, emptied: a level
   left on it, by an interrupt read and not ended, would hold off those
   below it. Apple's firmware empties both, 64 deep, as it sleeps and as it
   wakes */
static void vic_drain(void)
{
    for (int i = 0; i < 64; i++)
    {
        VIC0ADDRESS = NULL;
        VIC1ADDRESS = NULL;
    }
}

/* the masks back as pmu_init() set them, written again after a failure:
   one left unmasked only brings the PMU's thread an event it doesn't
   serve */
static void pmu_masks_awake(void)
{
    for (int i = 0; i < 3 && !pmu_sleep_masks(false, false); i++)
        ;
}

/* The external interrupts' groups this arms in, as they were */
struct eic_saved
{
    unsigned long en, level, type;
};

static void eic_save(int g, struct eic_saved *was)
{
    was->en = EIC_INTEN(g);
    was->level = EIC_INTLEVEL(g);
    was->type = EIC_INTTYPE(g);
}

/* A pin's interrupt at the level given, which a pin already at fires at
   once; its group's bit in *mask */
static void eic_arm(int n, bool high, unsigned long *mask)
{
    const int g = EIC_GROUP(n);
    const unsigned long bit = 1ul << EIC_INDEX(n);
    EIC_INTEN(g) &= ~bit;
    EIC_INTTYPE(g) |= bit; /* EIC_INTTYPE_LEVEL */
    if (high)
        EIC_INTLEVEL(g) |= bit;
    else
        EIC_INTLEVEL(g) &= ~bit;
    EIC_INTSTAT(g) = bit;
    EIC_INTEN(g) |= bit;
    *mask |= bit;
}

/* ...and a group as it was: ours off and cleared first, as no handler of
   them may come */
static void eic_restore(int g, const struct eic_saved *was,
                        unsigned long mask)
{
    EIC_INTEN(g) &= ~mask;
    EIC_INTSTAT(g) = mask;
    EIC_INTLEVEL(g) = was->level;
    EIC_INTTYPE(g) = was->type;
    EIC_INTEN(g) = was->en;
}

int sleep32_sleep(struct sleep32 *s)
{
    s->status = SLEEP32_NOT_NOW;
    s->woke = 0;
    s->rtc_read = false;
    s->mv_before = s->mv_after = -1;

    /* Hold as the buttons' events are unmasked by: with it on, the wheel's
       receiver is off, and a press is no use */
    const bool hold = button_hold();
    const bool jack = headphones_inserted();
    s->why = sleep32_why(hold);
    if (s->why != SLEEP32_WHY_NONE)
        return s->status;
    if (sleep32_failed)
    {
        s->status = SLEEP32_NO_REFRESH;
        return s->status;
    }
    /* asleep, the dock's serial port has no clock: a dock's Play wouldn't
       wake it. The inline remote's line, on the models with one, wakes it
       at its low: low already, its event would be lost */
    const bool remote = rec_hw_ver == 1 && jack;
    if (pmu_accessory_present() || (remote && !GPIO_HIGH(MIKEY_GPIO)))
    {
        s->why = SLEEP32_WHY_ACCESSORY;
        return s->status;
    }

    /* by the PMU's ADC, whose lock comes before I2C0's */
    s->mv_before = adc_read_battery_voltage();
    /* No transfer on the PMU's and the codec's bus while its clock is gated,
       and none by another thread from the alarm's setting to its end: the
       PMU's thread, the inline remote's poll, a volume's change and a
       power-off's standby wait for it. Its transfers poll, with no yield
       (i2c-s5l8702.c), so they may be made with interrupts off */
    i2c_lock(0);
    const bool rtc_before = sleep32_rtc_seconds(&s->rtc_before);
    /* The PMU's line let go: INT1, INT2 and INT6 read, which clears them,
       so what was read is served even after a failed transfer. An event
       for the PMU's thread gives up the try: an input changed */
    unsigned char ints[6];
    bool ready = rtc_before && s->alarm >= 1;
    if (ready)
    {
        ready = pmu_sleep_read(ints);
        if (pmu_sleep_serve(ints))
            ready = false;
    }
    if (!ready || !pmu_sleep_masks(true, !hold)
        || !pmu_alarm_set(s->rtc_before + s->alarm))
    {
        pmu_masks_awake();
        pmu_alarm_off();
        i2c_unlock(0);
        s->why = SLEEP32_WHY_PMU;
        return s->status;
    }

    const int oldlevel = disable_interrupt_save(IRQ_FIQ_STATUS);
    s->why = sleep32_why(hold);
    if (s->why == SLEEP32_WHY_NONE
        && (button_hold() != hold || headphones_inserted() != jack
            || (s->still && !s->still())))
        s->why = SLEEP32_WHY_CHANGED;
    if (s->why == SLEEP32_WHY_NONE && remote && !GPIO_HIGH(MIKEY_GPIO))
        s->why = SLEEP32_WHY_ACCESSORY;
    /* an event since the reading: its own, or one of the sleep's */
    if (s->why == SLEEP32_WHY_NONE && PMU_LINE_LOW())
        s->why = SLEEP32_WHY_PMU;
    if (s->why != SLEEP32_WHY_NONE)
    {
        restore_interrupt(oldlevel);
        pmu_masks_awake();
        pmu_alarm_off();
        i2c_unlock(0);
        return s->status;
    }

    /* Each pin armed at the level a change gives, the PMU's line and the
       remote's at their low: a change between the reading and the wait
       wakes it at once. The PMU's in the frame's own hand, whether its
       thread has its interrupt on or not (pmu_eint_isr() puts it off till
       that thread has read the events) */
    const int pmu_g = EIC_GROUP(GPIO_EINT_PMU);
    const int jack_g = EIC_GROUP(JACK_GPIO);
    _Static_assert(EIC_GROUP(MIKEY_GPIO) == EIC_GROUP(GPIO_EINT_PMU),
                   "the remote's line in the PMU's group");
    _Static_assert(EIC_GROUP(JACK_GPIO) != EIC_GROUP(GPIO_EINT_PMU),
                   "the jack's in another");
    struct eic_saved pmu_was, jack_was;
    unsigned long pmu_mask = 0, jack_mask = 0;
    eic_save(pmu_g, &pmu_was);
    eic_save(jack_g, &jack_was);
    eic_arm(GPIO_EINT_PMU, false, &pmu_mask);
    if (remote)
        eic_arm(MIKEY_GPIO, false, &pmu_mask);
    eic_arm(JACK_GPIO, !jack, &jack_mask);
    /* the CPU woken by those groups only, as Apple's firmware lets only
       its wakes' through: the tick's timer, stopped by its clock, may have
       one waiting */
    const unsigned long vic0_was = VIC0INTENABLE;
    const unsigned long vic1_was = VICINTENABLE(1);
    VIC0INTENCLEAR = ~0ul;
    VICINTENCLEAR(1) = ~0ul;
    vic_drain();
    VIC0INTENABLE = (1ul << (IRQ_EXT0 + (GPIO_EINT_PMU >> 5)))
                    | (1ul << (IRQ_EXT0 + (JACK_GPIO >> 5)));

    memset(&io, 0, sizeof(io));
    const int rc = sleep32_iram(&io);
    /* the tick's timer, stopped by its clock, counted again from its start,
       as Apple's firmware restarts its own after each wake */
    TBCMD = 1 << 1; /* TB_CLR, TB_EN off */
    TBCMD = 1 << 0; /* TB_EN */

    /* which of ours fired, while their levels still say; then the
       interrupts as they were, but for the PMU's line, whose event waits
       unread */
    const unsigned long pmu_int = EIC_INTSTAT(pmu_g) & pmu_mask;
    const unsigned long jack_int = EIC_INTSTAT(jack_g) & jack_mask;
    const unsigned long pmu_bit = 1ul << EIC_INDEX(GPIO_EINT_PMU);
    const unsigned long pmu_irq = 1ul << (IRQ_EXT0 + (GPIO_EINT_PMU >> 5));
    const unsigned long pmu_eint_on = pmu_was.en & pmu_bit;
    pmu_was.en &= ~pmu_bit;
    eic_restore(pmu_g, &pmu_was, pmu_mask);
    eic_restore(jack_g, &jack_was, jack_mask);
    VIC0INTENCLEAR = ~0ul;
    VICINTENCLEAR(1) = ~0ul;
    vic_drain();
    VIC0INTENABLE = vic0_was & ~pmu_irq;
    VICINTENABLE(1) = vic1_was;
    const bool slept = rc == 0 || rc == 3;
    /* Hold off as the wheel's receiver's clock says, which only the tick
       changes */
    const bool wheel_on = !CWHEEL_GATED();

    /* what woke it served now: USB's, a charger's or Hold's event once its
       thread has it (below), the headphones by the tick */
    restore_interrupt(oldlevel);

    /* The PMU's events read with interrupts on, as the bus's waits have no
       bound: what woke it, and the alarm's, which nothing else would clear.
       That lets its line go; then its thread's interrupt as it was, which
       comes if an event since leaves the line low */
    const bool pmu_read = pmu_sleep_read(ints);
    const int irq = disable_irq_save();
    if (pmu_eint_on)
    {
        EIC_INTSTAT(pmu_g) = pmu_bit;
        EIC_INTEN(pmu_g) |= pmu_bit;
    }
    VIC0INTENABLE = vic0_was & pmu_irq;
    restore_irq(irq);
    /* a button's event is the wheel's wake only with all three read and
       Hold off and unchanged, as switching Hold may give one */
    const bool by_wheel =
        slept && pmu_read && (ints[1] & PMU_SLEEP_BUTTONS)
        && !(ints[5] & PCF50635_INT6_GPIO2) && !hold && wheel_on;

    pmu_masks_awake();
    pmu_alarm_off();
    /* what was read, even after a failed transfer, and Hold read again
       with or without its event, as Apple's firmware reads it after each
       wake */
    unsigned char serve[6];
    memcpy(serve, ints, sizeof(serve));
    if (rc != 1)
        serve[5] |= PCF50635_INT6_GPIO2;
    pmu_sleep_serve(serve);

    if (slept)
    {
        if (by_wheel)
            s->woke |= SLEEP32_BY_WHEEL;
        if (jack_int || (pmu_int & (1ul << EIC_INDEX(MIKEY_GPIO))))
            s->woke |= SLEEP32_BY_JACK;
        if (pmu_int & (1ul << EIC_INDEX(GPIO_EINT_PMU)))
        {
            /* the events unmasked asleep; masked ones are set too, but
               didn't reach the line */
            unsigned int by = 0;
            if (ints[0] & PCF5063X_INT1_ALARM)
                by |= SLEEP32_BY_ALARM;
            if (ints[0] & (PCF5063X_INT1_ADPINS | PCF5063X_INT1_ADPREM))
                by |= SLEEP32_BY_DOCK;
            if (ints[1] & (PCF5063X_INT2_EXTON2R | PCF5063X_INT2_EXTON2F))
                by |= SLEEP32_BY_USB;
            if (ints[5] & PCF50635_INT6_GPIO2)
                by |= SLEEP32_BY_HOLD;
            if (ints[1] & (PCF5063X_INT2_EXTON3R | PCF5063X_INT2_EXTON3F))
                by |= SLEEP32_BY_PMU;
            if (!by && !by_wheel)
                by = SLEEP32_BY_PMU; /* none known, or not read */
            s->woke |= by;
        }
        if (!s->woke)
            s->woke = SLEEP32_BY_OTHER;
    }

    s->status = slept ? SLEEP32_WOKE
              : rc == 1 ? SLEEP32_NOT_24MHZ : SLEEP32_NO_REFRESH;
    if (rc >= 2)
        sleep32_failed = true;
    s->rtc_read = sleep32_rtc_seconds(&s->rtc_after);
    i2c_unlock(0);
    /* The wheel's receiver set up again, as it had no clock. Its 25 ms give
       Hold switching on, which may wake it by the wheel's lines before its
       own pin changes, time to show: read then, the wake isn't the wheel's */
    if (rc != 1 && wheel_on)
    {
        button_wheel_woke();
        unsigned char gpio;
        if ((s->woke & SLEEP32_BY_WHEEL)
            && (pmu_read_multiple(PCF50635_REG_GPIOSTAT, 1, &gpio) != 0
                || !(gpio & PCF50635_GPIOSTAT_GPIO2)))
            s->woke = (s->woke & ~SLEEP32_BY_WHEEL) ?: SLEEP32_BY_OTHER;
    }
    s->mv_after = adc_read_battery_voltage();
    return s->status;
}
