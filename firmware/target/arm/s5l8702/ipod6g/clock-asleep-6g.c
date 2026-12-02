/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * The 6G's clock asleep on battery (idle_sleep.c): unboosted it runs at
 * CPUFREQ_ASLEEP instead of 54 MHz, and a boost still boosts. 27 MHz is
 * clk_modes' CLK_ASLEEP level alone. Below it the system clock leaves PLL2
 * for the 12 MHz crystal at that level and PLL2 stops; any other level
 * takes PLL2 back first, the dividers restored to the level's. Trap: on the
 * crystal PClk is 12 MHz too, the wheel then delivers no press, and nothing
 * wakes the player; the wheel's clock would need rescaling first.
 *
 * Parts: the power thread's switch; set_cpu_frequency()'s mapping; the
 * crystal.
 ****************************************************************************/
#include <stdbool.h>
#include "config.h"
#include "system.h"
#include "s5l87xx.h"
#include "clocking-s5l8702.h"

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

/* ---- the crystal -------------------------------------------------------- */

#if CPUFREQ_ASLEEP < 27000000
/* clocking-s5l8702.c's, set_clocking_level()'s position */
extern const struct clocking_mode *clk_modes;
extern int cur_level;

static bool on_crystal;

/* As cg16_config(), which only the bootloader has: a 32-bit write */
static void sys_clock_source(int sel)
{
    volatile uint32_t *reg32 =
        (volatile uint32_t *)((uintptr_t)&CG16_SYS & ~3);
    int shift = ((uintptr_t)&CG16_SYS & 2) << 3;
    uint16_t v = (CG16_SYS & ~(CG16_SEL_MSK << CG16_SEL_POS))
                 | (sel << CG16_SEL_POS);

    *reg32 = (*reg32 & (0xffff0000 >> shift)) | ((uint32_t)v << shift);
    while (CG16_SYS != v);
}

void cpu_asleep_crystal(bool on)
{
    int irq;

    if (on == on_crystal)
        return;
    if (on)
    {
        /* TV Out's clock is PLL2's too */
        if (!(CG16_SVID & CG16_DISABLE_BIT))
            return;
        irq = disable_irq_save();
        sys_clock_source(CG16_SEL_OSC);
        soc_set_system_divs(1, 1, 1);
        restore_irq(irq);
        /* pll_onoff(2, false) */
        PLLMODE &= ~PLLMODE_PLLOUT_BIT(2);
        udelay(50);
        PLLMODE &= ~PLLMODE_EN_BIT(2);
    }
    else
    {
        const struct clocking_mode *m = clk_modes + cur_level;

        /* pll_onoff(2, true), unbounded as the bootloader's */
        PLLMODE |= PLLMODE_EN_BIT(2);
        while (!(PLLLOCK & PLLLOCK_LCK_BIT(2)));
        PLLMODE |= PLLMODE_PLLOUT_BIT(2);
        irq = disable_irq_save();
        soc_set_system_divs(m->cdiv, m->hdiv, m->hprat);
        sys_clock_source(CG16_SEL_PLL2);
        restore_irq(irq);
    }
    on_crystal = on;
}
#else
void cpu_asleep_crystal(bool on)
{
    (void)on;
}
#endif
