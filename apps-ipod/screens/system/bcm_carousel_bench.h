/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to bcm_carousel_bench.c.
 ****************************************************************************/

#ifndef BCM_CAROUSEL_BENCH_H
#define BCM_CAROUSEL_BENCH_H

#include <stdbool.h>

/* Run the bench until the user leaves. True if they left for the root
 * menu, or USB took the screen, matching the rest of the debug screens. */
bool bcm_carousel_bench_screen(void);

#endif /* BCM_CAROUSEL_BENCH_H */
