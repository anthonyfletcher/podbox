/***************************************************************************
 * The Internet checksum for lwIP on ARM, in place of its portable one.
 ****************************************************************************/
#ifndef LWIP_ARM_CHKSUM_H
#define LWIP_ARM_CHKSUM_H

#include <stdint.h>

/* lwip_standard_chksum()'s answer: the non-inverted sum, host order */
uint16_t lwip_arm_chksum(const void *data, int len);

#endif
