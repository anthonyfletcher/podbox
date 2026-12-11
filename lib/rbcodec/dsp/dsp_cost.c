/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The per-stage totals of dsp_cost.h. Written on the codec thread, read on
 * the UI thread, both on the main core; a total read part-way through an
 * add is one word, so it is either before or after.
 ****************************************************************************/
#include "rbcodecconfig.h"
#include "platform.h"
#include "dsp_cost.h"

bool dsp_cost_counting;
static unsigned long cost_usec[DSP_COST_SLOTS];

void dsp_cost_add(unsigned int slot, unsigned long since)
{
    cost_usec[slot & (DSP_COST_SLOTS - 1)] += USEC_TIMER - since;
}

void dsp_cost_count(bool on)
{
    dsp_cost_counting = on;
}

unsigned long dsp_cost_now(void)
{
    return USEC_TIMER;
}

unsigned long dsp_cost_usec(unsigned int slot)
{
    return cost_usec[slot & (DSP_COST_SLOTS - 1)];
}
