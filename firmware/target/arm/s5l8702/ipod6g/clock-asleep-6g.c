/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The 6G's clock asleep on battery (idle_sleep.c): unboosted it runs at
 * CPUFREQ_ASLEEP instead of 54 MHz, and a boost still boosts. 27 MHz is
 * clk_modes' CLK_ASLEEP level alone. Trap: the 12 MHz crystal leaves PClk
 * at 12 MHz too, where the wheel delivers no press and nothing wakes the
 * player; the wheel's clock would need rescaling first.
 *
 * Parts: the power thread's switch; set_cpu_frequency()'s mapping.
 ****************************************************************************/
#include <stdbool.h>
#include "config.h"
#include "system.h"

static bool asleep;

void cpu_asleep_clock(bool on)
{
    if (on == asleep)
        return;
    asleep = on;
    /* boosted, the unboost takes it */
    if (get_cpu_boost_counter() == 0)
        set_cpu_frequency(CPUFREQ_NORMAL);
}

/* CPUFREQ_DEFAULT is CPUFREQ_NORMAL here, so USB's idle mode maps too */
long cpu_asleep_frequency(long frequency)
{
    return (asleep && frequency == CPUFREQ_NORMAL) ? CPUFREQ_ASLEEP
                                                   : frequency;
}
