/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to csr-bcsp.c.
 ****************************************************************************/
#ifndef CSR_BCSP_H
#define CSR_BCSP_H

#include <stdbool.h>

/* Over BCSP on UART0, already at 115200 with even parity: load every key of
 * the .psr file open on fd into the CSR chip's RAM, then warm-reset it */
bool csr_bcsp_psload(int fd);

#endif
