/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The WM8975's standby while the player sleeps (dac_standby.h), the 4G's
 * counterpart of wm8758-standby.c: the soft mute, then the DACs and outputs,
 * then the master clock go off; VREF and VMID stay, so an output that is off
 * rests at VMID and does not move. The WM8975 is the I2S clock master, so
 * every start of PCM wakes it first, and only the mixer starts PCM.
 *
 * Parts: the power registers, written here only; standby and back; the
 * power thread's poll and the wake before PCM.
 ****************************************************************************/
#include "system.h"
#include "kernel.h"
#include "wmcodec.h"
#include "audiohw.h"
#include "pcm.h"
#include "pcm-internal.h"
#include "dac_standby.h"

#define STANDBY_PWR2_OFF  (PWRMGMT2_DACL | PWRMGMT2_DACR | PWRMGMT2_LOUT1 \
                           | PWRMGMT2_ROUT1 | PWRMGMT2_LOUT2 \
                           | PWRMGMT2_ROUT2 | PWRMGMT2_OUT3 | PWRMGMT2_MONO)

/* after PCM stopped, which the mixer does after its own few seconds of
   silence */
#define DAC_IDLE_TICKS    (5 * HZ)
/* DIGENB only once the DACs have been off a sample period */
#define DAC_DIGENB_USEC   100

/* DAPCTRL, PWRMGMT1 and PWRMGMT2 as last asked for: standby leaves its bits
   off in what is written meanwhile, and puts these back */
static unsigned short dapctrl, pwr1, pwr2;
static struct mutex dac_mtx;
static bool ready;      /* audiohw_postinit() has run, and the mutex is made */
static bool closed;     /* audiohw_close(): no standby again */
static bool standby;
static long busy_tick;  /* PCM last seen playing, or a start on its way */

/* ---- the power registers ------------------------------------------------ */

static unsigned short standby_value(int reg, unsigned short val)
{
    switch (reg)
    {
        case DAPCTRL:
            return val | DAPCTRL_DACMU;
        case PWRMGMT1:
            return val | PWRMGMT1_DIGENB;
        default: /* PWRMGMT2 */
            return val & ~STANDBY_PWR2_OFF;
    }
}

void wm8975_pwr_write(int reg, unsigned short val)
{
    if (reg != DAPCTRL && reg != PWRMGMT1 && reg != PWRMGMT2)
    {
        wmcodec_write(reg, val);
        return;
    }
    if (ready)
        mutex_lock(&dac_mtx);
    if (reg == DAPCTRL)
        dapctrl = val;
    else if (reg == PWRMGMT1)
        pwr1 = val;
    else
        pwr2 = val;
    wmcodec_write(reg, standby ? standby_value(reg, val) : val);
    if (ready)
        mutex_unlock(&dac_mtx);
}

/* ---- standby and back, under dac_mtx ------------------------------------ */

static void standby_enter(void)
{
    standby = true;
    wmcodec_write(DAPCTRL, standby_value(DAPCTRL, dapctrl));
    wmcodec_write(PWRMGMT2, standby_value(PWRMGMT2, pwr2));
    udelay(DAC_DIGENB_USEC);
    wmcodec_write(PWRMGMT1, standby_value(PWRMGMT1, pwr1));
}

static void standby_exit(void)
{
    wmcodec_write(PWRMGMT1, pwr1);
    wmcodec_write(PWRMGMT2, pwr2);
    wmcodec_write(DAPCTRL, dapctrl);
    standby = false;
}

void wm8975_standby_ready(void)
{
    mutex_init(&dac_mtx);
    ready = true;
}

/* the close runs from awake, as it always has */
void wm8975_standby_close(void)
{
    closed = true;
    dac_wake();
}

/* ---- the poll and the wake ---------------------------------------------- */

void dac_idle_poll(bool sleeping)
{
    if (!ready)
        return;
    if (pcm_is_playing())
        busy_tick = current_tick;
    if (standby || closed || !sleeping
        || TIME_BEFORE(current_tick, busy_tick + DAC_IDLE_TICKS))
        return;

    mutex_lock(&dac_mtx);
    /* again: a wake may have come while the lock was waited for */
    if (!standby && !closed && !pcm_is_playing()
        && !TIME_BEFORE(current_tick, busy_tick + DAC_IDLE_TICKS))
        standby_enter();
    mutex_unlock(&dac_mtx);
}

bool dac_in_standby(void)
{
    return standby;
}

void dac_wake(void)
{
    if (!ready)
        return;
    /* the start on its way: pcm_play_data() waits on I2C before it sets
       pcm_playing, and the poll may look meanwhile */
    busy_tick = current_tick;
    /* Unlocked: a thread is switched only where it yields, and the poll
       checks busy_tick again under the lock and sets standby before its
       first I2C write, so this sees standby set or has kept it off. */
    if (!standby || !is_thread_context())
        return;
    mutex_lock(&dac_mtx);
    if (standby)
        standby_exit();
    mutex_unlock(&dac_mtx);
}
