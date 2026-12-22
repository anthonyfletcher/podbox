/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The CS42L55's standby while the player sleeps (dac_standby.h): PDN_CODEC,
 * muted first, through audiohw_idle_powerdown(). The codec keeps its
 * registers meanwhile. It leaves PDN_CODEC only with the I2S running, so the
 * wake is sink_dma_start()'s unmute, not dac_wake().
 *
 * Parts: the power thread's poll; the mixer's mark of a start on its way;
 * the wake from the unmute.
 ****************************************************************************/
#include "system.h"
#include "kernel.h"
#include "audiohw.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "dac_standby.h"

/* after PCM stopped, which the mixer does after its own few seconds of
   silence */
#define DAC_IDLE_TICKS (5 * HZ)

static struct mutex dac_mtx;
static bool mtx_ready;
static bool standby;
static long busy_tick;  /* PCM last seen playing, or a start on its way */

void dac_idle_poll(bool sleeping)
{
    if (!mtx_ready)
    {
        mutex_init(&dac_mtx);
        mtx_ready = true;
    }
    if (pcm_is_playing())
        busy_tick = current_tick;
    if (standby || !sleeping
        || TIME_BEFORE(current_tick, busy_tick + DAC_IDLE_TICKS))
        return;

    mutex_lock(&dac_mtx);
    /* Again, and standby set before the first I2C write, where a start may
       run: its unmute then waits here and powers up after. */
    if (!pcm_is_playing()
        && !TIME_BEFORE(current_tick, busy_tick + DAC_IDLE_TICKS))
    {
        standby = true;
        audiohw_idle_powerdown();
    }
    mutex_unlock(&dac_mtx);
}

bool dac_in_standby(void)
{
    return standby;
}

void dac_wake(void)
{
    busy_tick = current_tick;
}

void cs42l55_standby_wake(void)
{
    if (!standby || !is_thread_context())
        return;
    mutex_lock(&dac_mtx);
    if (standby)
    {
        audiohw_idle_powerup();
        standby = false;
    }
    mutex_unlock(&dac_mtx);
}
