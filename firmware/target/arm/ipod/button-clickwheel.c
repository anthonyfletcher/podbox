/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Daniel Stenberg
 *
 * iPod driver based on code from the ipodlinux project - http://ipodlinux.org
 * Adapted for Rockbox in December 2005
 * Original file: linux/arch/armnommu/mach-ipod/keyboard.c
 * Copyright (c) 2003-2005 Bernard Leach (leachbj@bouncycastle.org)
 *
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

/*
 * Rockbox button functions
 */

#include <stdlib.h>
#include "config.h"
#include "cpu.h"
#include "system.h"
#include "button.h"
#include "kernel.h"
#include "backlight.h"
#include "serial.h"
#include "power.h"
#include "powermgmt.h"
#ifdef IPOD_NANO2G
#include "pmu-target.h"
#endif
#if defined(IPOD_6G) || defined(IPOD_NANO3G) || defined(IPOD_NANO4G)
#include "pmu-target.h"
#include "clocking-s5l8702.h"
#endif
#ifdef HAVE_USB_HOST_HID
#include "usb_host_hid.h"
#endif
#ifdef HAVE_MIKEY_REMOTE
#include "mikey-target.h"    /* inline earphone remote */
#endif
#if defined(HAVE_MIKEY_REMOTE) || defined(HAVE_USB_HOST_HID)
#include "remote_merge.h"
static struct remote_button_merge remote_merge;
#endif
#ifdef HAVE_SLEEP_32KHZ
#include "sleep32.h"
#endif

#define WHEEL_FAST_OFF_TIMEOUT   250000 /* timeout for acceleration = 250ms */
#define WHEEL_REPEAT_TIMEOUT     250000 /* timeout for button repeat = 250ms */
#define WHEEL_UNTOUCH_TIMEOUT    150000 /* timeout for untouching wheel = 150ms */

#ifdef CPU_PP
#define CLICKWHEEL_DATA   (*(volatile unsigned long*)(0x7000c140))
#elif CONFIG_CPU==S5L8701 || CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
#define CLICKWHEEL_DATA   WHEELRX
#else
#error CPU architecture not supported!
#endif

#define WHEELCLICKS_PER_ROTATION     96 /* wheelclicks per full rotation */

/* This amount of clicks is needed for at least scrolling 1 item. Choose small values 
 * to have high sensitivity but few precision, choose large values to have less 
 * sensitivity and good precision. */
#if defined(IPOD_NANO) || defined(IPOD_NANO2G)
#define WHEEL_SENSITIVITY 6 /* iPod nano has smaller wheel, lower sensitivity needed */
#else
#define WHEEL_SENSITIVITY 4 /* default sensitivity */
#endif

int  old_wheel_value  = -1;
int  new_wheel_value  = 0;
static int  repeat           = 0;
int  wheel_delta      = 0;
bool wheel_is_touched = false;
unsigned int  accumulated_wheel_delta = 0;
static unsigned int  wheel_repeat            = 0;
unsigned int  wheel_velocity          = 0;
static unsigned long last_wheel_usec         = 0;

/* Variable to use for setting button status in interrupt handler */
static int int_btn = BUTTON_NONE;
#ifdef HAVE_WHEEL_POSITION
    static int wheel_position = -1;
    static bool send_events = true;
#endif

#if CONFIG_CPU==S5L8701 || CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
static struct semaphore button_init_wakeup;
#endif

#ifdef CPU_PP
static void opto_i2c_init(void)
{
    DEV_EN |= DEV_OPTO;
    DEV_RS |= DEV_OPTO;
    udelay(5);
    DEV_RS &= ~DEV_OPTO; /* finish reset */
    DEV_INIT1 |= INIT_BUTTONS; /* enable buttons (needed for "hold"-detection) */

    outl(0xc00a1f00, 0x7000c100);
    outl(0x01000000, 0x7000c104);
}
#endif

#if defined(HAVE_SLEEP_32KHZ) && defined(CPU_PP)
/* From RockWheel (ssarkisy/RockWheel), commit c76574400. The wheel's
   controller asked which buttons are held, as Apple's firmware asks after
   its sleep at 32 kHz and the bootloader at its start (opto_keypad_read()):
   0x8000023a sent, the line B7 given to the receiver and B4 low meanwhile,
   and the answer the same word with the buttons in bits 16-20. Each wait up
   to 1.5 ms and up to 5 tries, as Apple's: up to 15 ms, with interrupts
   off. */
#define OPTO_QUERY       0x8000023a
#define OPTO_QUERY_TRIES 5
#define OPTO_WAIT_USEC   1500
#define OPTO_NO_ANSWER   (-1)
#define OPTO_PACKET      (-2)

/* the buttons an answer has held, the packet's bits 8-12 in its 16-20 */
static int opto_answer_buttons(unsigned long status)
{
    int btn = BUTTON_NONE;
    if (status & 0x00010000)
        btn |= BUTTON_SELECT;
    if (status & 0x00020000)
        btn |= BUTTON_RIGHT;
    if (status & 0x00040000)
        btn |= BUTTON_LEFT;
    if (status & 0x00080000)
        btn |= BUTTON_PLAY;
    if (status & 0x00100000)
        btn |= BUTTON_MENU;
    return btn;
}

/* a whole packet in the receiver, not yet read */
static bool opto_packet_waiting(void)
{
    return (inl(0x7000c104) & 0x04000000)
           && (CLICKWHEEL_DATA & 0x800000ff) == 0x8000001a;
}

static void opto_send(unsigned long word)
{
    GPIO_CLEAR_BITWISE(GPIOB_ENABLE, 0x80);
    outl(inl(0x7000c104) | 0x0c000000, 0x7000c104);
    outl(word, 0x7000c120);
    outl(inl(0x7000c100) | 0x80000000, 0x7000c100);
    GPIO_CLEAR_BITWISE(GPIOB_OUTPUT_VAL, 0x10);
    GPIO_SET_BITWISE(GPIOB_OUTPUT_EN, 0x10);
    const unsigned long start = USEC_TIMER;
    while ((inl(0x7000c104) & 0x80000000)
           && USEC_TIMER - start < OPTO_WAIT_USEC)
        ; /* sent */
    outl(inl(0x7000c100) & ~0x80000000, 0x7000c100);
    GPIO_SET_BITWISE(GPIOB_ENABLE, 0x80);
    GPIO_SET_BITWISE(GPIOB_OUTPUT_VAL, 0x10);
    GPIO_CLEAR_BITWISE(GPIOB_OUTPUT_EN, 0x10);
    outl(inl(0x7000c104) | 0x0c000000, 0x7000c104);
    outl(inl(0x7000c100) | 0x60000000, 0x7000c100);
}

/* The buttons, OPTO_NO_ANSWER, or OPTO_PACKET for a packet that came
   instead, left to its interrupt. The word that came is read once, as the
   register keeps the last; a bad word is dropped */
static int opto_query(void)
{
    for (int t = 0; t < OPTO_QUERY_TRIES; t++)
    {
        opto_send(OPTO_QUERY);
        const unsigned long start = USEC_TIMER;
        while (!(inl(0x7000c104) & 0x04000000)
               && USEC_TIMER - start < OPTO_WAIT_USEC)
            ; /* answered */
        const bool came = inl(0x7000c104) & 0x04000000;
        const unsigned long status = came ? CLICKWHEEL_DATA : 0;
        if (came && (status & 0x800000ff) == 0x8000001a)
            return OPTO_PACKET;
        outl(inl(0x7000c100) | 0x60000000, 0x7000c100);
        outl(inl(0x7000c104) | 0x0c000000, 0x7000c104);
        if (came && (status & 0x8000ffff) == OPTO_QUERY)
            return opto_answer_buttons(status);
    }
    return OPTO_NO_ANSWER;
}

void button_wheel_woke(void)
{
    /* a whole packet came as it woke: the controller not asked, which would
       drop it. A part of one dropped, the receiver reset as Apple's firmware
       resets it here */
    if (opto_packet_waiting())
        return;
    outl(inl(0x7000c100) & ~0x60000000, 0x7000c100);
    outl(inl(0x7000c104) | 0x04000000, 0x7000c104);
    outl(inl(0x7000c100) | 0x60000000, 0x7000c100);

    const int held = opto_query();
    if (held == OPTO_PACKET)
        return;
    /* the receiver as ipod_4g_button_int() leaves it after a packet */
    outl(inl(0x7000c104) | 0x0c000000, 0x7000c104);
    outl(0x400a1f00, 0x7000c100);
    /* pressed now, as the tick will take it; the release comes as the next
       packet */
    if (held > 0)
        int_btn = held;
}
#endif /* HAVE_SLEEP_32KHZ && CPU_PP */

static inline int ipod_4g_button_read(void)
{
    int whl = -1;
    int btn = BUTTON_NONE;

#ifdef CPU_PP    
    if ((inl(0x7000c104) & 0x04000000) != 0) 
    {
#endif
        unsigned status = CLICKWHEEL_DATA;

        if ((status & 0x800000ff) == 0x8000001a) 
        {
            if (status & 0x00000100)
                btn |= BUTTON_SELECT;
            if (status & 0x00000200)
                btn |= BUTTON_RIGHT;
            if (status & 0x00000400)
                btn |= BUTTON_LEFT;
            if (status & 0x00000800)
                btn |= BUTTON_PLAY;
            if (status & 0x00001000)
                btn |= BUTTON_MENU;
            if (status & 0x40000000) 
            {
                unsigned long usec = USEC_TIMER;
                
                /* Highest wheel = 0x5F, clockwise increases */
                new_wheel_value = (status >> 16) & 0x7f;
                whl = new_wheel_value;
                
                /* switch on backlight (again), reset power-off timer */
                backlight_on();
                reset_poweroff_timer();
                
                /* Check whether the scrollwheel was untouched by accident or by will. */
                /* This is needed because wheel may be untoched very shortly during rotation */
                if ( (!wheel_is_touched) && TIME_AFTER(usec, last_wheel_usec + WHEEL_UNTOUCH_TIMEOUT) )
                {
                    /* wheel has been really untouched -> reset internal variables */
                    old_wheel_value         = -1;
                    wheel_velocity          = 0;
                    accumulated_wheel_delta = 0;
                    wheel_repeat            = BUTTON_NONE;
                }
                else
                {
                    /* wheel was shortly untouched by accident -> leave internal variables */
                    wheel_is_touched = true;
                }

                if (old_wheel_value >= 0)
                {
                    /* This is for later = BUTTON_SCROLL_TOUCH;*/
                    wheel_delta = new_wheel_value - old_wheel_value;
                    unsigned int wheel_keycode = BUTTON_NONE;

                    /* Taking into account wrapping during transition from highest 
                     * to lowest wheel position and back */
                    if      (wheel_delta < -WHEELCLICKS_PER_ROTATION/2)
                        wheel_delta += WHEELCLICKS_PER_ROTATION; /* Forward wrapping case */
                    else if (wheel_delta >  WHEELCLICKS_PER_ROTATION/2)
                        wheel_delta -= WHEELCLICKS_PER_ROTATION; /* Backward wrapping case */
    
                    /* Getting direction and wheel_keycode from wheel_delta.
                     * Need at least some clicks to be sure to avoid haptic fuzziness */
                    if      (wheel_delta >=  WHEEL_SENSITIVITY)
                        wheel_keycode = BUTTON_SCROLL_FWD;
                    else if (wheel_delta <= -WHEEL_SENSITIVITY)
                        wheel_keycode = BUTTON_SCROLL_BACK;
                    else 
                        wheel_keycode = BUTTON_NONE;

                    if (wheel_keycode != BUTTON_NONE)
                    {
                        long v = (usec - last_wheel_usec) & 0x7fffffff;
                        
                        /* undo signedness */
                        wheel_delta = (wheel_delta>0) ? wheel_delta : -wheel_delta;
                        
                        /* add the current wheel_delta */
                        accumulated_wheel_delta += wheel_delta;

                        v = v ? (1000000 * wheel_delta) / v : 0;  /* clicks/sec = 1000000 * clicks/usec */
                        v = (v * 360) / WHEELCLICKS_PER_ROTATION; /* conversion to degree/sec */
                        v = (v<0) ? -v : v;                       /* undo signedness */
            
                        /* some velocity filtering to smooth things out */
                        wheel_velocity = (15 * wheel_velocity + v) / 16;
                        /* limit to 24 bit */
                        wheel_velocity = (wheel_velocity>0xffffff) ? 0xffffff : wheel_velocity;

                        /* assume REPEAT = off */
                        repeat = 0;
                        
                        /* direction reversals must nullify acceleration and accumulator */
                        if (wheel_keycode != wheel_repeat)
                        {
                            wheel_repeat            = wheel_keycode;
                            wheel_velocity          = 0;
                            accumulated_wheel_delta = 0;
                        }
                        /* on same direction REPEAT is assumed when new click is within timeout */
                        else if (TIME_BEFORE(usec, last_wheel_usec + WHEEL_REPEAT_TIMEOUT))
                        {
                            repeat = BUTTON_REPEAT;
                        }
                        /* timeout nullifies acceleration and accumulator */
                        if (TIME_AFTER(usec, last_wheel_usec + WHEEL_FAST_OFF_TIMEOUT))
                        {
                            wheel_velocity          = 0;
                            accumulated_wheel_delta = 0;
                        }

#ifdef HAVE_WHEEL_POSITION
                        if (send_events) 
#endif
                        /* The queue should have no other events when scrolling */
                        if (button_queue_empty())
                        {
                            /* each WHEEL_SENSITIVITY clicks = scrolling 1 item */
                            accumulated_wheel_delta /= WHEEL_SENSITIVITY;
#ifdef HAVE_SCROLLWHEEL
                            /* use data-format for HAVE_SCROLLWHEEL */
                            /* always use acceleration mode (1<<31) */
                            /* always set message post count to (1<<24) for iPod */
                            /* this way the scrolling is always calculated from wheel_velocity */
                            button_queue_post(wheel_keycode | repeat, 
                                       (1<<31) | (1 << 24) | wheel_velocity);
                                       
#else
                            button_queue_post(wheel_keycode | repeat, 
                                       (accumulated_wheel_delta << 16) | new_wheel_value);
#endif
                            accumulated_wheel_delta = 0;
                        }
                        last_wheel_usec = usec;
                        old_wheel_value = new_wheel_value;
                    }
                }
                else
                {
                    /* scrollwheel was touched for the first time after finger lifting */
                    old_wheel_value = new_wheel_value;
                    wheel_is_touched = true;
                }
            }
            else
            {
                /* In this case the finger was lifted from the scrollwheel. */
                wheel_is_touched = false; 
            }

        }
#ifdef IPOD_NANO4G
        else if ((status & 0x800000ff) == 0x8000005a)
        {
            /* Two fingers on the wheel: buttons in bits 24..28, the finger
             * positions in bits 8..15 and 16..23 (0x7f = no finger). Only
             * the buttons are reported; scrolling restarts from the next
             * single-finger packet without a jump. */
            if (status & 0x01000000)
                btn |= BUTTON_SELECT;
            if (status & 0x02000000)
                btn |= BUTTON_RIGHT;
            if (status & 0x04000000)
                btn |= BUTTON_LEFT;
            if (status & 0x08000000)
                btn |= BUTTON_PLAY;
            if (status & 0x10000000)
                btn |= BUTTON_MENU;
            wheel_is_touched = ((status >> 8) & 0xff) != 0x7f ||
                               ((status >> 16) & 0xff) != 0x7f;
            if (wheel_is_touched)
            {
                backlight_on();
                reset_poweroff_timer();
            }
            old_wheel_value = -1;
        }
#endif
#if defined(HAVE_SLEEP_32KHZ) && defined(CPU_PP)
        /* an answer too late for the query after the sleep at 32 kHz
           (button_wheel_woke()): the buttons held when it was made, taken as
           a packet's. The controller sends in order, so a release after it
           comes as the next packet */
        else if ((status & 0x8000ffff) == OPTO_QUERY)
            btn = opto_answer_buttons(status);
#endif
#ifdef CPU_PP
        /* Recovery uses PortalPlayer registers; other targets drop
         * unknown packets without accessing them. */
        else if ((status & 0x800000ff) != 0x8000003a &&
                 status != 0xFFFFFFFF)
        {
            udelay(2000);
            outl(inl(0x7000c100) & ~0x60000000, 0x7000c100);
            outl(inl(0x7000c104) | 0x04000000, 0x7000c104);
            outl(inl(0x7000c100) | 0x60000000, 0x7000c100);
        }
#endif
#if CONFIG_CPU==S5L8701 || CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
        else if ((status & 0x8000FFFF) == 0x8000023A)
        {
            if (status & 0x00010000)
                btn |= BUTTON_SELECT;
            if (status & 0x00020000)
                btn |= BUTTON_RIGHT;
            if (status & 0x00040000)
                btn |= BUTTON_LEFT;
            if (status & 0x00080000)
                btn |= BUTTON_PLAY;
            if (status & 0x00100000)
                btn |= BUTTON_MENU;
            semaphore_release(&button_init_wakeup);
        }
#endif

#ifdef CPU_PP    
    }
#endif

#ifdef HAVE_WHEEL_POSITION
    /* Save the new absolute wheel position */
    wheel_position = whl;
#endif
    return btn;
}

#ifdef HAVE_WHEEL_POSITION
int wheel_status(void)
{
    return wheel_position;
}
 
void wheel_send_events(bool send)
{
    send_events = send;
}
#endif

#ifdef CPU_PP
void ipod_4g_button_int(void)
{
    CPU_HI_INT_DIS = I2C_MASK;

    /* The following delay was 250 in the ipodlinux source, but 50 seems to 
       work fine - tested on Nano, Color/Photo and Video. */
    udelay(50);

    int_btn = ipod_4g_button_read();
    
    outl(inl(0x7000c104) | 0x0c000000, 0x7000c104);
    outl(0x400a1f00, 0x7000c100);

    CPU_HI_INT_EN = I2C_MASK;
}

void button_init_device(void)
{
    opto_i2c_init();

    /* fixes first button press being ignored */
#if defined(IPOD_4G) || defined(IPOD_COLOR)
    outl(inl(0x7000c100) & ~0x60000000, 0x7000c100);
    outl(inl(0x7000c104) | 0x04000000, 0x7000c104);
    outl(inl(0x7000c100) | 0x60000000, 0x7000c100);
#endif
    /* hold button - enable as input */
    GPIOA_ENABLE |= 0x20;
    GPIOA_OUTPUT_EN &= ~0x20; 
    
    /* unmask interrupt */
    CPU_INT_EN = HI_MASK;
    CPU_HI_INT_EN = I2C_MASK;
}

bool button_hold(void)
{
    return (GPIOA_INPUT_VAL & 0x20)?false:true;
}

bool headphones_inserted(void)
{
    return (GPIOA_INPUT_VAL & 0x80)?true:false;
}
#else
void INT_WHEEL(void)
{
    int clickwheel_events = WHEELINT;

    /* Clear interrupts */
    if (clickwheel_events & 4) WHEELINT = 4;
    if (clickwheel_events & 2) WHEELINT = 2;
    if (clickwheel_events & 1) WHEELINT = 1;

    int_btn = ipod_4g_button_read();
}

#if CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
/* the receiver clocked, its pins the wheel's and its registers set, with
   nothing sent */
static void s5l_clickwheel_setup(void)
{
    clockgate_enable(CLOCKGATE_CWHEEL, true);
    PCON14 = (PCON14 & ~0x00ffff00) | 0x00222200;
    WHEEL00 = 0; /* stop s5l8702 controller */
    WHEELINT = 7;
    WHEEL10 = 1;
    WHEEL00 = 0x380000;
    WHEEL08 = 0x20000;
}
#endif

static void s5l_clickwheel_init(void)
{
#if CONFIG_CPU==S5L8701
    PWRCONEXT &= ~1;
    PCON15 = (PCON15 & ~0xFFFF0000) | 0x22220000;
    PUNK15 = 0xF0;
    WHEEL08 = 0x3A980;
    WHEEL00 = 0x280000;
    WHEEL10 = 3;
    PCON10 = (PCON10 & ~0xFF0) | 0x10;
    PDAT10 |= 2;
    WHEELTX = 0x8000023A;
    WHEEL04 |= 1;
    PDAT10 &= ~2;
#elif CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
    s5l_clickwheel_setup();
    WHEELTX = 0x8000023A;
    WHEEL04 |= 1;
#endif
}

#ifdef HAVE_SLEEP_32KHZ
/* A command sent as Apple's firmware for the iPod classic (2.0.5) sends
   one: the transmitter restarted by WHEEL00 bit 21, then up to 1.5 ms for
   the command to go (WHEEL0C bit 3) */
static void wheel_send(unsigned long cmd)
{
    WHEEL00 &= ~0x200000;
    udelay(1000);
    WHEEL00 |= 0x200000;
    WHEELTX = cmd;
    WHEEL04 |= 1;
    const unsigned long start = USEC_TIMER;
    while ((WHEEL0C & 8) && USEC_TIMER - start < 1500)
        ;
}

/* ...and asks one: the wheel's interrupt off meanwhile, the answer polled
   for up to 2 ms. 0 for none */
static unsigned long wheel_query(unsigned long cmd)
{
    const unsigned long irq_was = WHEEL10;
    unsigned long answer = 0;
    WHEEL10 = 0;
    WHEELINT = 1;
    wheel_send(cmd);
    const unsigned long start = USEC_TIMER;
    while (USEC_TIMER - start < 2000)
    {
        if (!(WHEELINT & 1))
            continue;
        if (WHEEL0C & 1)
            break;
        WHEELINT = 1;
    }
    if (WHEEL0C & 1)
        answer = WHEELRX;
    WHEELINT = 1;
    WHEEL10 = irq_was;
    return answer;
}

/* The receiver set up again after the sleep at 32 kHz, as Apple's firmware
   sets it up after its sleep: 25 ms on, then 0x63A asked, up to five times
   till it is answered. An answer with bits 16-30 set is an event the
   controller holds, the press that woke it among them, and it sends
   nothing more until 0x62A takes it. Hold read on by then has the tick
   stopping the receiver, so it is left stopped; the check and the set-up
   with interrupts off, or the tick could stop it in between. */
void button_wheel_woke(void)
{
    sleep(HZ / 40 + 1);
    const int oldlevel = disable_irq_save();
    const bool held = button_hold();
    if (!held)
        s5l_clickwheel_setup();
    restore_irq(oldlevel);
    if (held)
        return;
    for (int i = 0; i < 5; i++)
    {
        const unsigned long answer = wheel_query(0x8000063A);
        if ((answer & 0x8000ffff) != 0x8000063A)
            continue;
        if ((answer >> 16) & 0x7fff)
            wheel_send(0x8000062A);
        break;
    }
}
#endif

#ifdef IPOD_NANO4G
static volatile bool wheel_shutting_down;

/* After power_off() a button press only turns the unit on again while the
 * click wheel runs, so start it again if the hold switch stopped it */
void button_restart_wheel(void)
{
    int oldlevel = disable_irq_save();
    wheel_shutting_down = true;
    s5l_clickwheel_init();
    restore_irq(oldlevel);
}
#endif

void button_init_device(void)
{
    semaphore_init(&button_init_wakeup, 1, 0);
#if CONFIG_CPU==S5L8701
    INTMSK |= (1<<26);
#endif
    s5l_clickwheel_init();
    semaphore_wait(&button_init_wakeup, HZ / 10);
#ifdef HAVE_MIKEY_REMOTE
    mikey_init();    /* start inline earphone remote polling */
#endif
}

bool button_hold(void)
{
#if CONFIG_CPU==S5L8701
    bool value = (PDAT14 & (1 << 6)) == 0;
    if (value)
        PCON15 = PCON15 & ~0xffff0000;
    else PCON15 = (PCON15 & ~0xffff0000) | 0x22220000;
    return value;
#elif CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
    return pmu_holdswitch_locked();
#endif
}

bool headphones_inserted(void)
{
#if CONFIG_CPU==S5L8701
    return ((PDAT14 & (1 << 5)) != 0);
#elif CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
#ifdef IPOD_NANO3G
    /* GPIO 7.0, high with headphones in (measured) */
    return (PDAT(7) & (1 << 0)) != 0;
#elif defined(IPOD_NANO4G)
    /* GPIO 5.0, an input after boot, high with headphones in */
    return (PDAT(5) & (1 << 0)) != 0;
#else
    return ((PDAT10 & (1 << 6)) != 0);
#endif
#endif
}
#endif

/*
 * Get button pressed from hardware
 */
int button_read_device(void)
{
#ifdef IPOD_NANO4G
    /* The tick must not stop the wake source after power_off() has
     * prepared it, even if a Hold edge arrives during shutdown. */
    if (wheel_shutting_down)
        return 0;
#endif
    static bool hold_button = false;
    bool hold_button_old;

    /* normal buttons */
    hold_button_old = hold_button;
    hold_button = button_hold();

    if (hold_button != hold_button_old)
    {
#ifndef BOOTLOADER
        backlight_hold_changed(hold_button);
#endif
        
        if (hold_button)
        {
#ifdef CPU_PP
            /* lock -> disable wheel sensor */
            DEV_EN &= ~DEV_OPTO;
#elif CONFIG_CPU==S5L8701
            /*pmu_ldo_power_off(1);*/ /* disable clickwheel power supply */
            WHEEL00 = 0;
            WHEEL10 = 0;
            PWRCONEXT |= 1;
#elif CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
            WHEEL00 = 0;
            PCON14 = (PCON14 & ~0x00ffff00) | 0x000e0e00;
            clockgate_enable(CLOCKGATE_CWHEEL, false);
#endif
        }
        else
        {
#ifdef CPU_PP
            /* unlock -> enable wheel sensor */
            DEV_EN |= DEV_OPTO;
            opto_i2c_init();
#elif CONFIG_CPU==S5L8701
            /*pmu_ldo_power_on(1);*/ /* enable clickwheel power supply */
            s5l_clickwheel_init();
#elif CONFIG_CPU==S5L8702 || CONFIG_CPU==S5L8720
            s5l_clickwheel_init();
#endif
        }
    }

    /* The int_btn variable is set in the button interrupt handler */
    int btn = int_btn;
#ifdef IPOD_ACCESSORY_PROTOCOL
    btn |= remote_control_rx();
#endif
#if defined(HAVE_MIKEY_REMOTE) || defined(HAVE_USB_HOST_HID)
    /* not gated by the hold switch, matching the OF: the inline remote
     * keeps working while the device is locked */
    int remote = BUTTON_NONE;
#ifdef HAVE_MIKEY_REMOTE
    remote |= mikey_button_read();
#endif
#ifdef HAVE_USB_HOST_HID
    /* a USB headset's keys are the same codes, merged as one remote */
    remote |= usb_host_hid_buttons();
#endif
    /* A multimedia code reuses the wheel buttons' bits (PLAYPAUSE carries
     * SELECT's, VOLUME_UP PLAY's); keep the two sources mutually exclusive
     * with a clean two-tick release boundary between handoffs. */
    btn = remote_merge_buttons(&remote_merge, btn, remote);
#endif
    return btn;
}
