/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The WM8758's standby while the player sleeps (dac_standby.h). Ported from
 * RockWheel (ssarkisy/RockWheel) commit 90608c6844, whose order follows
 * ProkBox5g's: the soft mute, the outputs, the mixers and the DAC, then the
 * PLL go off; bias and VMID stay, and an output that is off is held at VMID
 * through 30k (OUTCTRL_VROI), so it does not move.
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

#define STANDBY_PWR1_OFF  PWRMGMT1_PLLEN
#define STANDBY_PWR2_OFF  (PWRMGMT2_LOUT1EN | PWRMGMT2_ROUT1EN)
#define STANDBY_PWR3_OUT2 (PWRMGMT3_LOUT2EN | PWRMGMT3_ROUT2EN)
#define STANDBY_PWR3_OFF  (STANDBY_PWR3_OUT2 | PWRMGMT3_LMIXEN \
                           | PWRMGMT3_RMIXEN | PWRMGMT3_DACENL \
                           | PWRMGMT3_DACENR)

/* after PCM stopped, which the mixer does after its own few seconds of
   silence */
#define DAC_IDLE_TICKS    (5 * HZ)
#define DAC_PLL_LOCK_USEC 2000

/* PWRMGMT1-3 as last asked for at [1]-[3], DACCTRL at [0]: standby leaves
   its bits off in what is written meanwhile, and puts these back */
static unsigned short pwr_reg[4];
static struct mutex dac_mtx;
static bool ready;      /* audiohw_postinit() has run, and the mutex is made */
static bool closed;     /* audiohw_close(): no standby again */
static bool standby;
static long busy_tick;  /* PCM last seen playing, or a start on its way */

/* ---- the power registers ------------------------------------------------ */

static int shadow_index(int reg)
{
    return reg == DACCTRL ? 0 : reg;
}

static unsigned short standby_value(int reg, unsigned short val)
{
    switch (reg)
    {
        case PWRMGMT1:
            return val & ~STANDBY_PWR1_OFF;
        case PWRMGMT2:
            return val & ~STANDBY_PWR2_OFF;
        case PWRMGMT3:
            return val & ~STANDBY_PWR3_OFF;
        default: /* DACCTRL */
            return val | DACCTRL_SOFTMUTE;
    }
}

void wm8758_pwr_write(int reg, unsigned short val)
{
    if (ready)
        mutex_lock(&dac_mtx);
    pwr_reg[shadow_index(reg)] = val;
    wmcodec_write(reg, standby ? standby_value(reg, val) : val);
    if (ready)
        mutex_unlock(&dac_mtx);
}

/* ---- standby and back, under dac_mtx ------------------------------------ */

static void standby_enter(void)
{
    standby = true;
    wmcodec_write(DACCTRL, standby_value(DACCTRL, pwr_reg[0]));
    wmcodec_write(PWRMGMT2, standby_value(PWRMGMT2, pwr_reg[2]));
    wmcodec_write(PWRMGMT3, pwr_reg[3] & ~STANDBY_PWR3_OUT2);
    wmcodec_write(PWRMGMT3, standby_value(PWRMGMT3, pwr_reg[3]));
    wmcodec_write(PWRMGMT1, standby_value(PWRMGMT1, pwr_reg[1]));
}

static void standby_exit(void)
{
    wmcodec_write(PWRMGMT1, pwr_reg[1]);
    udelay(DAC_PLL_LOCK_USEC);
    wmcodec_write(PWRMGMT3, pwr_reg[3] & ~STANDBY_PWR3_OUT2);
    wmcodec_write(PWRMGMT3, pwr_reg[3]);
    wmcodec_write(PWRMGMT2, pwr_reg[2]);
    wmcodec_write(DACCTRL, pwr_reg[0]);
    standby = false;
}

void wm8758_standby_ready(void)
{
    mutex_init(&dac_mtx);
    ready = true;
}

/* the close runs from awake, as it always has: outputs on as VMID falls */
void wm8758_standby_close(void)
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
