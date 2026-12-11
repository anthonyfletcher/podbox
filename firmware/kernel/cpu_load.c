/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The idle-time counters of cpu_load.h. Shared and uncached, because each
 * core writes its own and the main core reads the other's.
 ****************************************************************************/
#include "config.h"
#include "system.h"
#include "cpu_load.h"

unsigned long cpu_load_slept_usec[NUM_CORES] SHAREDBSS_ATTR;

void cpu_load_read(unsigned int core, unsigned long *slept,
                   unsigned long *now)
{
    *now = USEC_TIMER;
    *slept = cpu_load_slept_usec[core];
}
