/***************************************************************************
 * The Internet checksum for lwIP on ARM: the non-inverted ones' complement
 * sum of the bytes as 16-bit words in host order, as lwIP's own
 * lwip_standard_chksum() answers it, for LWIP_CHKSUM.
 *
 * The body sums 16 bytes a load: four words added with the carry chained
 * through, one carry folded back in at the end. A 32-bit ones' complement
 * sum folds to the same 16-bit one. A buffer at an odd address is summed
 * from the next byte and the result's bytes swapped, as lwIP's version 3
 * does.
 ****************************************************************************/
#include <stdint.h>
#include "config.h"
#include "arm_chksum.h"

#ifdef CPU_ARM

uint16_t lwip_arm_chksum(const void *data, int len)
{
    const uint8_t *p = data;
    uint32_t sum = 0;
    uint16_t ends = 0;
    int odd = (uintptr_t)p & 1;

    if(odd && len > 0) {
        ((uint8_t *)&ends)[1] = *p++;
        len--;
    }
    if(((uintptr_t)p & 2) && len > 1) {
        sum = *(const uint16_t *)p;
        p += 2;
        len -= 2;
    }
    if(len >= 16) {
        int blocks = len >> 4;

        /* teq with #0 leaves the carry alone, so it runs through every
         * block until the last adc */
        asm volatile(
            "adds   %[sum], %[sum], #0      \n"
            "1:                             \n"
            "ldmia  %[p]!, {r4-r7}          \n"
            "adcs   %[sum], %[sum], r4      \n"
            "adcs   %[sum], %[sum], r5      \n"
            "adcs   %[sum], %[sum], r6      \n"
            "adcs   %[sum], %[sum], r7      \n"
            "sub    %[n], %[n], #1          \n"
            "teq    %[n], #0                \n"
            "bne    1b                      \n"
            "adc    %[sum], %[sum], #0      \n"
            : [sum] "+r" (sum), [p] "+r" (p), [n] "+r" (blocks)
            :
            : "r4", "r5", "r6", "r7", "cc", "memory");
        len &= 15;
    }
    sum = (sum & 0xffff) + (sum >> 16);
    while(len > 1) {
        sum += *(const uint16_t *)p;
        p += 2;
        len -= 2;
    }
    if(len > 0)
        ((uint8_t *)&ends)[0] = *p;
    sum += ends;
    sum = (sum & 0xffff) + (sum >> 16);
    sum = (sum & 0xffff) + (sum >> 16);
    if(odd)
        sum = ((sum & 0xff) << 8) | ((sum >> 8) & 0xff);
    return sum;
}

#endif
