/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Copyright (C) 2002 by Alan Korr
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
#include "config.h"
#include "system.h"
#include <stdio.h>
#include "kernel.h"
#include "thread.h"
#include "string.h"
#include "file.h"

#ifndef CPU_FREQ
#define CPU_FREQ (-1)
#endif

long cpu_frequency SHAREDBSS_ATTR = CPU_FREQ;

#ifdef HAVE_ADJUSTABLE_CPU_FREQ
static int boost_counter SHAREDBSS_ATTR = 0;
/* Requests, not a flag: USB mode and the 5G's sleeping LCD each ask */
static int cpu_idle SHAREDBSS_ATTR = 0;
#ifdef CPUFREQ_MID
static int mid_counter SHAREDBSS_ATTR = 0;
#define UNBOOSTED_FREQ  (mid_counter > 0 ? CPUFREQ_MID : CPUFREQ_NORMAL)
#else
#define UNBOOSTED_FREQ  CPUFREQ_NORMAL
#endif

int get_cpu_boost_counter(void)
{
    return boost_counter;
}
#ifdef CPU_BOOST_LOGGING
#define MAX_BOOST_LOG 64
static char cpu_boost_calls[MAX_BOOST_LOG][MAX_PATH];
static int cpu_boost_first = 0;
static int cpu_boost_calls_count = 0;
static int cpu_boost_track_message = 0;
int cpu_boost_log_getcount(void)
{
    return cpu_boost_calls_count;
}
char * cpu_boost_log_getlog_first(void)
{
    char *first;
    cpu_boost_lock();

    first = NULL;

    if (cpu_boost_calls_count)
    {
        cpu_boost_track_message = 1;
        first = cpu_boost_calls[cpu_boost_first];
    }

    cpu_boost_unlock();
    return first;
}

char * cpu_boost_log_getlog_next(void)
{
    int message;
    char *next;

    cpu_boost_lock();

    message = (cpu_boost_track_message+cpu_boost_first)%MAX_BOOST_LOG;
    next = NULL;

    if (cpu_boost_track_message < cpu_boost_calls_count)
    {
        cpu_boost_track_message++;
        next = cpu_boost_calls[message];
    }

    cpu_boost_unlock();
    return next;
}

void cpu_boost_(bool on_off, char* location, int line)
{
    int item = cpu_boost_calls_count;
    if (!cpu_boost_lock())
        return;

    if (cpu_boost_calls_count == MAX_BOOST_LOG)
    {
        cpu_boost_first = (cpu_boost_first+1)%MAX_BOOST_LOG;
        cpu_boost_calls_count--;
        if (cpu_boost_calls_count < 0)
            cpu_boost_calls_count = 0;
        item += cpu_boost_first;
    }
    if (cpu_boost_calls_count < MAX_BOOST_LOG)
    {
        int message = (cpu_boost_first+cpu_boost_calls_count)%MAX_BOOST_LOG;
        snprintf(cpu_boost_calls[message], MAX_PATH,"%d.) %c %d %s:%d",
                 item,on_off?'B':'U',boost_counter,location,line);
        cpu_boost_calls_count++;
    }
#else
void cpu_boost(bool on_off)
{
    if (!cpu_boost_lock())
        return;

#endif /* CPU_BOOST_LOGGING */
    if(on_off)
    {
        /* Boost the frequency if not already boosted.
         * USB idle on the 8720 is already faster than boost. */
        if(++boost_counter == 1)
#if CONFIG_CPU == S5L8720
            if (!cpu_idle)
#endif
                set_cpu_frequency(CPUFREQ_MAX);
    }
    else
    {
        /* Lower the frequency if the counter reaches 0 */
        if(--boost_counter <= 0)
        {
            if(cpu_idle)
#if CONFIG_CPU == S5L8720
                set_cpu_frequency(CPUFREQ_USB);
#else
                set_cpu_frequency(CPUFREQ_DEFAULT);
#endif
            else
                set_cpu_frequency(UNBOOSTED_FREQ);

            /* Safety measure */
            if (boost_counter < 0)
            {
                boost_counter = 0;
            }
        }
    }

    cpu_boost_unlock();
}

void cpu_idle_mode(bool on_off)
{
    if (!cpu_boost_lock())
        return;

    if (on_off)
        cpu_idle++;
    else if (cpu_idle > 0)
        cpu_idle--;

    /* We need to adjust the frequency immediately if the CPU
       isn't boosted */
    if(boost_counter == 0)
    {
        if(cpu_idle)
#if CONFIG_CPU == S5L8720
            set_cpu_frequency(CPUFREQ_USB);
#else
            set_cpu_frequency(CPUFREQ_DEFAULT);
#endif
        else
            set_cpu_frequency(UNBOOSTED_FREQ);
    }

    cpu_boost_unlock();
}

#ifdef CPUFREQ_MID
void cpu_boost_mid(bool on_off)
{
    if (!cpu_boost_lock())
        return;

    if (on_off)
        mid_counter++;
    else if (mid_counter > 0)
        mid_counter--;
    if (boost_counter == 0 && !cpu_idle)
        set_cpu_frequency(UNBOOSTED_FREQ);

    cpu_boost_unlock();
}

void cpu_unboosted_again(void)
{
    if (!cpu_boost_lock())
        return;

    if (boost_counter == 0)
        set_cpu_frequency(cpu_idle ? CPUFREQ_DEFAULT : UNBOOSTED_FREQ);

    cpu_boost_unlock();
}
#endif
#endif /* HAVE_ADJUSTABLE_CPU_FREQ */
