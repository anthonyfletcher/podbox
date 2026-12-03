/***************************************************************************
 * Original code from RockBox
 * was: apps/plugins/eq_optimizer.c
 * Copyright (C) 2026 Michael Giacomelli
 * GNU General Public License (version 2+)
 *
 * Fits Headphone Correction, the owner's own bands and Virtual Speakers'
 * peaks, up to twenty filters, with as few as stay within 0.5 dB and at
 * most the ten the DSP runs fast, so they together cost no more than the
 * owner's EQ alone. Also fits a correction by itself, to take back what
 * rounding its Q to tenths would cost.
 *
 * The target is the summed dB response of the bands as given, Q in
 * hundredths, on a 128-point log grid from 20 Hz to 20 kHz. A fit starts
 * from a greedy merge of the bands down to ten, is refitted by
 * Levenberg-Marquardt, rounded to the EQ's units and polished; if that
 * misses 0.5 dB anywhere on a finer 512-point grid, upstream's backward
 * elimination is tried from the whole set. A passing fit is then merged a
 * band at a time fewer and refitted while it still passes. Everything is
 * fixed point: each band's response comes from its analog prototype
 * through table-driven log2 and exp2, within 0.0001 dB of the biquad. On
 * ARM the per-point loops are assembly (eq_fit_arm.S), bit for bit these.
 *
 * Parts, in order:
 *   - tables and fixed-point math
 *   - filter response
 *   - the grid, the target and the cost
 *   - the Levenberg-Marquardt fit
 *   - rounding and the polish
 *   - the starts: greedy merge, backward elimination
 *   - the fit
 ****************************************************************************/

#include "config.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "system.h"
#include "kernel.h"
#include "pcm_sampr.h"
#include "eq_curve.h"
#include "eq_fit.h"

/* Number formats: QN means a signed or unsigned integer scaled by 2^N.
 * Frequencies, gains and Q are fitted as log2(fc), dB and log2(Q), all
 * Q24, and dB curves are Q24. */

#define NGRID         128       /* the assembly is unrolled for this */
#define NDENSE        512       /* where a fit is judged */
#define MAXB          EQ_DSP_SLOTS
#define MAXP          (3 * MAXB)
#define FITB          EQ_NUM_BANDS
#define ONE_Q24       (1 << 24)

#define L2_20        72509921   /* log2(20) */
#define L2_1000      167198116  /* log2(1000) */
#define L2_20000     239708037  /* log2(20000) */
#define L2_PI        27707507   /* log2(pi) */
#define L2_10        55732705   /* log2(10) */
#define L2_QMIN      -55732705  /* log2(0.1) */
#define L2_QMAX      44930591   /* log2(6.4) */
#define L2_240       132655611  /* log2(240) */
#define GAIN_MAX     (24 * ONE_Q24)
#define PASS_DB      (ONE_Q24 / 2)  /* 0.5 dB */
/* A band less is kept only within 0.45 dB: a fit taken right to 0.5 dB on
 * the 512 points can pass it between them */
#define FEWER_DB     (ONE_Q24 * 45 / 100)

#define C_L2A_Q30    89172328   /* log2(10)/40: dB -> log2(A) */
#define K_DB_Q28     808071242  /* 10*log10(2): log2(|H|^2) -> dB */
#define LN2_Q31      1488522236u
#define INV_LN2_Q30  1549082005u

/* Penalty on band gain, a tenth of upstream's: a correction is often a
 * large boost and a large cut together, which upstream's kept apart. */
#define REG_Q16      983

#define LM_ITERS     60         /* the fit, at most */
#define RANK_ITERS   2          /* ranking an elimination candidate */
#define POLISH_PASSES 3

/** tables and fixed-point math **/

/* 2^(i/256) Q31; log2(1 + i/256) Q24; 1 / (1 + i/256) Q32, [0] saturated.
 * One array, which the assembly reaches through one base. */
const uint32_t eq_fit_tab[3][256] =
{
    {
        0x80000000, 0x8058d7d3, 0x80b1ed50, 0x810b40a2, 0x8164d1f4, 0x81bea171,
        0x8218af43, 0x8272fb98, 0x82cd8699, 0x83285072, 0x8383594f, 0x83dea15c,
        0x843a28c4, 0x8495efb3, 0x84f1f656, 0x854e3cd9, 0x85aac368, 0x86078a2f,
        0x8664915c, 0x86c1d91a, 0x871f6197, 0x877d2aff, 0x87db3580, 0x88398147,
        0x88980e81, 0x88f6dd5b, 0x8955ee03, 0x89b540a8, 0x8a14d575, 0x8a74ac9a,
        0x8ad4c645, 0x8b3522a4, 0x8b95c1e4, 0x8bf6a435, 0x8c57c9c4, 0x8cb932c2,
        0x8d1adf5b, 0x8d7ccfc1, 0x8ddf0420, 0x8e417ca9, 0x8ea4398b, 0x8f073af6,
        0x8f6a8118, 0x8fce0c22, 0x9031dc43, 0x9095f1ac, 0x90fa4c8c, 0x915eed14,
        0x91c3d374, 0x9228ffdc, 0x928e727e, 0x92f42b89, 0x935a2b2f, 0x93c071a1,
        0x9426ff10, 0x948dd3ad, 0x94f4efa9, 0x955c5337, 0x95c3fe87, 0x962bf1cc,
        0x96942d37, 0x96fcb0fb, 0x97657d4a, 0x97ce9256, 0x9837f052, 0x98a1976f,
        0x990b87e2, 0x9975c1dd, 0x99e04593, 0x9a4b1337, 0x9ab62afd, 0x9b218d17,
        0x9b8d39ba, 0x9bf93119, 0x9c657368, 0x9cd200dc, 0x9d3ed9a7, 0x9dabfdff,
        0x9e196e19, 0x9e872a27, 0x9ef53261, 0x9f6386f9, 0x9fd22825, 0xa041161b,
        0xa0b05110, 0xa11fd938, 0xa18faecb, 0xa1ffd1fc, 0xa2704303, 0xa2e10215,
        0xa3520f69, 0xa3c36b34, 0xa43515ae, 0xa4a70f0d, 0xa5195787, 0xa58bef53,
        0xa5fed6aa, 0xa6720dc1, 0xa6e594d0, 0xa7596c0f, 0xa7cd93b5, 0xa8420bfa,
        0xa8b6d516, 0xa92bef42, 0xa9a15ab5, 0xaa1717a8, 0xaa8d2653, 0xab0386ef,
        0xab7a39b6, 0xabf13edf, 0xac6896a5, 0xace04140, 0xad583eea, 0xadd08fdd,
        0xae493453, 0xaec22c85, 0xaf3b78ad, 0xafb51907, 0xb02f0dcc, 0xb0a95736,
        0xb123f582, 0xb19ee8e9, 0xb21a31a6, 0xb295cff6, 0xb311c413, 0xb38e0e38,
        0xb40aaea2, 0xb487a58d, 0xb504f334, 0xb58297d4, 0xb60093a8, 0xb67ee6ef,
        0xb6fd91e3, 0xb77c94c3, 0xb7fbefcb, 0xb87ba338, 0xb8fbaf47, 0xb97c1437,
        0xb9fcd245, 0xba7de9af, 0xbaff5ab2, 0xbb81258d, 0xbc034a7f, 0xbc85c9c5,
        0xbd08a39f, 0xbd8bd84c, 0xbe0f680a, 0xbe935318, 0xbf1799b6, 0xbf9c3c25,
        0xc0213aa2, 0xc0a6956f, 0xc12c4cca, 0xc1b260f6, 0xc238d231, 0xc2bfa0bd,
        0xc346ccda, 0xc3ce56ca, 0xc4563ecc, 0xc4de8524, 0xc5672a11, 0xc5f02dd7,
        0xc67990b6, 0xc70352f0, 0xc78d74c9, 0xc817f681, 0xc8a2d85d, 0xc92e1a9d,
        0xc9b9bd86, 0xca45c15b, 0xcad2265e, 0xcb5eecd4, 0xcbec14ff, 0xcc799f24,
        0xcd078b86, 0xcd95da6b, 0xce248c15, 0xceb3a0ca, 0xcf4318cf, 0xcfd2f468,
        0xd06333db, 0xd0f3d76c, 0xd184df62, 0xd2164c02, 0xd2a81d92, 0xd33a5458,
        0xd3ccf09a, 0xd45ff29e, 0xd4f35aac, 0xd587290a, 0xd61b5dff, 0xd6aff9d2,
        0xd744fccb, 0xd7da6731, 0xd870394c, 0xd9067365, 0xd99d15c2, 0xda3420ae,
        0xdacb946f, 0xdb637150, 0xdbfbb798, 0xdc946791, 0xdd2d8185, 0xddc705bd,
        0xde60f482, 0xdefb4e20, 0xdf9612df, 0xe031430a, 0xe0ccdeec, 0xe168e6d0,
        0xe2055b00, 0xe2a23bc8, 0xe33f8973, 0xe3dd444c, 0xe47b6ca0, 0xe51a02bb,
        0xe5b906e7, 0xe6587973, 0xe6f85aab, 0xe798aadb, 0xe8396a50, 0xe8da9958,
        0xe97c3840, 0xea1e4756, 0xeac0c6e8, 0xeb63b743, 0xec0718b6, 0xecaaeb90,
        0xed4f301f, 0xedf3e6b2, 0xee990f98, 0xef3eab21, 0xefe4b99c, 0xf08b3b59,
        0xf13230a8, 0xf1d999d9, 0xf281773c, 0xf329c923, 0xf3d28fde, 0xf47bcbbe,
        0xf5257d15, 0xf5cfa434, 0xf67a416c, 0xf7255511, 0xf7d0df73, 0xf87ce0e6,
        0xf92959bb, 0xf9d64a47, 0xfa83b2db, 0xfb3193cc, 0xfbdfed6d, 0xfc8ec011,
        0xfd3e0c0d, 0xfdedd1b5, 0xfe9e115c, 0xff4ecb59,
    },
    {
        0x00000000, 0x0001709c, 0x0002dfca, 0x00044d8c, 0x0005b9e6, 0x000724d9,
        0x00088e69, 0x0009f698, 0x000b5d6a, 0x000cc2e0, 0x000e26fd, 0x000f89c5,
        0x0010eb39, 0x00124b5b, 0x0013aa30, 0x001507b8, 0x001663f7, 0x0017beef,
        0x001918a1, 0x001a7112, 0x001bc842, 0x001d1e35, 0x001e72ec, 0x001fc66a,
        0x002118b1, 0x002269c3, 0x0023b9a3, 0x00250853, 0x002655d4, 0x0027a229,
        0x0028ed54, 0x002a3757, 0x002b8034, 0x002cc7ee, 0x002e0e86, 0x002f53fe,
        0x00309858, 0x0031db96, 0x00331dba, 0x00345ec6, 0x00359ebc, 0x0036dd9e,
        0x00381b6e, 0x0039582c, 0x003a93dd, 0x003bce80, 0x003d0818, 0x003e40a6,
        0x003f782d, 0x0040aeaf, 0x0041e42b, 0x004318a6, 0x00444c1f, 0x00457e9a,
        0x0046b017, 0x0047e098, 0x0049101f, 0x004a3ead, 0x004b6c44, 0x004c98e6,
        0x004dc493, 0x004eef4f, 0x00501919, 0x005141f4, 0x005269e1, 0x005390e2,
        0x0054b6f8, 0x0055dc24, 0x00570069, 0x005823c7, 0x00594640, 0x005a67d5,
        0x005b8887, 0x005ca859, 0x005dc74b, 0x005ee55f, 0x00600296, 0x00611ef1,
        0x00623a72, 0x0063551a, 0x00646eea, 0x006587e4, 0x0066a009, 0x0067b75a,
        0x0068cdd8, 0x0069e385, 0x006af862, 0x006c0c70, 0x006d1fb0, 0x006e3223,
        0x006f43cc, 0x007054aa, 0x007164bf, 0x0072740c, 0x00738292, 0x00749053,
        0x00759d50, 0x0076a989, 0x0077b4ff, 0x0078bfb5, 0x0079c9ab, 0x007ad2e1,
        0x007bdb5a, 0x007ce316, 0x007dea16, 0x007ef05b, 0x007ff5e6, 0x0080fab9,
        0x0081fed4, 0x00830239, 0x008404e8, 0x008506e2, 0x00860828, 0x008708bc,
        0x0088089e, 0x008907cf, 0x008a0650, 0x008b0422, 0x008c0146, 0x008cfdbe,
        0x008df989, 0x008ef4a9, 0x008fef1f, 0x0090e8eb, 0x0091e20f, 0x0092da8b,
        0x0093d260, 0x0094c990, 0x0095c01a, 0x0096b601, 0x0097ab44, 0x00989fe4,
        0x009993e3, 0x009a8742, 0x009b7a00, 0x009c6c1f, 0x009d5da0, 0x009e4e83,
        0x009f3eca, 0x00a02e74, 0x00a11d84, 0x00a20bf9, 0x00a2f9d5, 0x00a3e718,
        0x00a4d3c2, 0x00a5bfd6, 0x00a6ab53, 0x00a7963a, 0x00a8808c, 0x00a96a4a,
        0x00aa5374, 0x00ab3c0c, 0x00ac2411, 0x00ad0b85, 0x00adf268, 0x00aed8bc,
        0x00afbe80, 0x00b0a3b5, 0x00b1885c, 0x00b26c77, 0x00b35004, 0x00b43306,
        0x00b5157d, 0x00b5f769, 0x00b6d8cb, 0x00b7b9a4, 0x00b899f5, 0x00b979bd,
        0x00ba58ff, 0x00bb37b9, 0x00bc15ee, 0x00bcf39d, 0x00bdd0c8, 0x00bead6e,
        0x00bf8991, 0x00c06531, 0x00c1404f, 0x00c21aeb, 0x00c2f506, 0x00c3cea0,
        0x00c4a7ba, 0x00c58055, 0x00c65872, 0x00c73010, 0x00c80731, 0x00c8ddd4,
        0x00c9b3fb, 0x00ca89a7, 0x00cb5ed7, 0x00cc338c, 0x00cd07c7, 0x00cddb88,
        0x00ceaed0, 0x00cf819f, 0x00d053f7, 0x00d125d7, 0x00d1f740, 0x00d2c832,
        0x00d398af, 0x00d468b6, 0x00d53848, 0x00d60765, 0x00d6d60f, 0x00d7a446,
        0x00d87209, 0x00d93f5a, 0x00da0c3a, 0x00dad8a8, 0x00dba4a4, 0x00dc7031,
        0x00dd3b4e, 0x00de05fb, 0x00ded039, 0x00df9a09, 0x00e0636a, 0x00e12c5e,
        0x00e1f4e5, 0x00e2bcff, 0x00e384ad, 0x00e44bf0, 0x00e512c7, 0x00e5d933,
        0x00e69f35, 0x00e764cd, 0x00e829fb, 0x00e8eec1, 0x00e9b31e, 0x00ea7712,
        0x00eb3a9f, 0x00ebfdc5, 0x00ecc083, 0x00ed82db, 0x00ee44cd, 0x00ef065a,
        0x00efc781, 0x00f08843, 0x00f148a1, 0x00f2089b, 0x00f2c832, 0x00f38765,
        0x00f44636, 0x00f504a4, 0x00f5c2b0, 0x00f6805a, 0x00f73da4, 0x00f7fa8c,
        0x00f8b714, 0x00f9733c, 0x00fa2f04, 0x00faea6d, 0x00fba578, 0x00fc6023,
        0x00fd1a71, 0x00fdd460, 0x00fe8df2, 0x00ff4728,
    },
    {
        0xffffffff, 0xff00ff00, 0xfe03f80f, 0xfd08e550, 0xfc0fc0fc, 0xfb188565,
        0xfa232cf2, 0xf92fb221, 0xf83e0f83, 0xf74e3fc2, 0xf6603d98, 0xf57403d5,
        0xf4898d5f, 0xf3a0d52c, 0xf2b9d648, 0xf1d48bce, 0xf0f0f0f0, 0xf00f00f0,
        0xef2eb71f, 0xee500ee5, 0xed7303b5, 0xec979118, 0xebbdb2a5, 0xeae56403,
        0xea0ea0ea, 0xe939651f, 0xe865ac7b, 0xe79372e2, 0xe6c2b448, 0xe5f36cb0,
        0xe525982a, 0xe45932d7, 0xe38e38e3, 0xe2c4a688, 0xe1fc780e, 0xe135a9c9,
        0xe070381c, 0xdfac1f74, 0xdee95c4c, 0xde27eb2c, 0xdd67c8a6, 0xdca8f158,
        0xdbeb61ee, 0xdb2f171d, 0xda740da7, 0xd9ba4256, 0xd901b203, 0xd84a598e,
        0xd79435e5, 0xd6df43fc, 0xd62b80d6, 0xd578e97c, 0xd4c77b03, 0xd4173289,
        0xd3680d36, 0xd2ba083b, 0xd20d20d2, 0xd161543e, 0xd0b69fcb, 0xd00d00d0,
        0xcf6474a8, 0xcebcf8bb, 0xce168a77, 0xcd712752, 0xcccccccc, 0xcc29786c,
        0xcb8727c0, 0xcae5d85f, 0xca4587e6, 0xc9a633fc, 0xc907da4e, 0xc86a7890,
        0xc7ce0c7c, 0xc73293d7, 0xc6980c69, 0xc5fe7403, 0xc565c87b, 0xc4ce07b0,
        0xc4372f85, 0xc3a13de6, 0xc30c30c3, 0xc2780613, 0xc1e4bbd5, 0xc152500c,
        0xc0c0c0c0, 0xc0300c03, 0xbfa02fe8, 0xbf112a8a, 0xbe82fa0b, 0xbdf59c91,
        0xbd691047, 0xbcdd535d, 0xbc52640b, 0xbbc8408c, 0xbb3ee721, 0xbab65610,
        0xba2e8ba2, 0xb9a7862a, 0xb92143fa, 0xb89bc36c, 0xb81702e0, 0xb79300b7,
        0xb70fbb5a, 0xb68d3134, 0xb60b60b6, 0xb58a4855, 0xb509e68a, 0xb48a39d4,
        0xb40b40b4, 0xb38cf9b0, 0xb30f6352, 0xb2927c29, 0xb21642c8, 0xb19ab5c4,
        0xb11fd3b8, 0xb0a59b41, 0xb02c0b02, 0xafb321a1, 0xaf3addc6, 0xaec33e1f,
        0xae4c415c, 0xadd5e632, 0xad602b58, 0xaceb0f89, 0xac769184, 0xac02b00a,
        0xab8f69e2, 0xab1cbdd3, 0xaaaaaaaa, 0xaa392f35, 0xa9c84a47, 0xa957fab5,
        0xa8e83f57, 0xa8791708, 0xa80a80a8, 0xa79c7b16, 0xa72f0539, 0xa6c21df6,
        0xa655c439, 0xa5e9f6ed, 0xa57eb502, 0xa513fd6b, 0xa4a9cf1d, 0xa4402910,
        0xa3d70a3d, 0xa36e71a2, 0xa3065e3f, 0xa29ecf16, 0xa237c32b, 0xa1d13985,
        0xa16b312e, 0xa105a932, 0xa0a0a0a0, 0xa03c1688, 0x9fd809fd, 0x9f747a15,
        0x9f1165e7, 0x9eaecc8d, 0x9e4cad23, 0x9deb06c9, 0x9d89d89d, 0x9d2921c3,
        0x9cc8e160, 0x9c69169b, 0x9c09c09c, 0x9baade8e, 0x9b4c6f9e, 0x9aee72fc,
        0x9a90e7d9, 0x9a33cd67, 0x99d722da, 0x997ae76b, 0x991f1a51, 0x98c3bac7,
        0x9868c809, 0x980e4156, 0x97b425ed, 0x975a750f, 0x97012e02, 0x96a85009,
        0x964fda6c, 0x95f7cc72, 0x95a02568, 0x9548e497, 0x94f2094f, 0x949b92dd,
        0x94458094, 0x93efd1c5, 0x939a85c4, 0x93459be6, 0x92f11384, 0x929cebf4,
        0x92492492, 0x91f5bcb8, 0x91a2b3c4, 0x91500915, 0x90fdbc09, 0x90abcc02,
        0x905a3863, 0x90090090, 0x8fb823ee, 0x8f67a1e3, 0x8f1779d9, 0x8ec7ab39,
        0x8e78356d, 0x8e2917e0, 0x8dda5202, 0x8d8be33f, 0x8d3dcb08, 0x8cf008cf,
        0x8ca29c04, 0x8c55841c, 0x8c08c08c, 0x8bbc50c8, 0x8b70344a, 0x8b246a87,
        0x8ad8f2fb, 0x8a8dcd1f, 0x8a42f870, 0x89f87469, 0x89ae4089, 0x89645c4f,
        0x891ac73a, 0x88d180cd, 0x88888888, 0x883fddf0, 0x87f78087, 0x87af6fd5,
        0x8767ab5f, 0x872032ac, 0x86d90544, 0x869222b1, 0x864b8a7d, 0x86053c34,
        0x85bf3761, 0x85797b91, 0x85340853, 0x84eedd35, 0x84a9f9c8, 0x84655d9b,
        0x84210842, 0x83dcf94d, 0x83993052, 0x8355ace3, 0x83126e97, 0x82cf7503,
        0x828cbfbe, 0x824a4e60, 0x82082082, 0x81c635bc, 0x81848da8, 0x814327e3,
        0x81020408, 0x80c121b2, 0x80808080, 0x80402010,
    },
};
#define exp2_tab eq_fit_tab[0]
#define log2_tab eq_fit_tab[1]
#define rcp_tab  eq_fit_tab[2]

/* Continuous band used during fitting: log2(fc), gain in dB, log2(Q) */
struct band
{
    int slot;   /* EQ band index this came from */
    int type;   /* enum eq_filter_type */
    int32_t p[3];
};

/* Quantised band in Rockbox setting units */
struct qband
{
    int slot, type;
    int fc;     /* Hz */
    int q;      /* tenths */
    int g;      /* tenths of a dB */
};

/* Per-band constants for evaluating a response */
struct bcoef
{
    int type;
    int32_t l0;      /* 2*log2(tan(w0/2)), Q24 */
    int32_t off;     /* constant dB term, Q24 */
    int32_t A;       /* shelves: A = 10^(gain/40), Q28 */
    uint32_t am, dm; /* peak: A^2/Q^2 and 1/(A^2 Q^2); shelf: A/Q^2 in am.
                        Q31 mantissas in [1, 2) ... */
    int ash, dsh;    /* ... and the right shifts taking mantissa * v (Q62)
                        to Q56, never under -1: a Q56 sum holds less than
                        256, so a peak's terms stay under 256 and a shelf's
                        under 240, beside its (A-1)^2. model_qmin() is that
                        bound, and every band evaluated keeps to it. */
};

/* count leading zeros of x != 0.  ARMv4 has no CLZ instruction, and
 * libgcc's version is an out-of-line call. */
static inline __attribute__((always_inline)) int clz32(uint32_t x)
{
#if !defined(__arm__) || (defined(__ARM_ARCH) && __ARM_ARCH >= 5)
    return __builtin_clz(x);
#else
    int n = 0;
    if (x < 0x10000)    { n = 16; x <<= 16; }
    if (x < 0x1000000)  { n += 8; x <<= 8; }
    if (x < 0x10000000) { n += 4; x <<= 4; }
    if (x < 0x40000000) { n += 2; x <<= 2; }
    if (x < 0x80000000) n += 1;
    return n;
#endif
}

static inline int clz64(uint64_t x)
{
    uint32_t hi = (uint32_t)(x >> 32);
    return hi ? clz32(hi) : 32 + clz32((uint32_t)x);
}

/* log2(x) for x > 0, Q24 */
static int32_t log2_u64(uint64_t x)
{
    if (x == 0)
        return -(64 << 24);
    int lz = clz64(x);
    uint32_t m = (uint32_t)((x << lz) >> 32);       /* [1, 2), Q31 */
    unsigned idx = (m >> 23) & 0xff;
    /* r = m / (1 + idx/256) - 1 < 2^-8, then log2(1 + r) ~ (r - r^2/2)/ln2 */
    uint32_t r = (uint32_t)(((uint64_t)(m & 0x7fffff) * rcp_tab[idx]) >> 32);
    uint32_t u = r - (uint32_t)(((uint64_t)r * r) >> 32);
    int32_t frac = (int32_t)(((uint64_t)u * INV_LN2_Q30) >> 37);
    return ((63 - lz) << 24) + (int32_t)log2_tab[idx] + frac;
}

/* 2^(f / 2^24) for 0 <= f < 2^24: Q31, in [1, 2) */
static uint32_t exp2_frac(uint32_t f)
{
    uint32_t rem = f & 0xffff;
    /* 2^x ~ 1 + x ln2 + (x ln2)^2 / 2 for x < 2^-8 */
    uint32_t t = (uint32_t)(((uint64_t)rem * LN2_Q31) >> 24);
    uint32_t e = 0x80000000u + t + (uint32_t)(((uint64_t)t * t) >> 32);
    return (uint32_t)(((uint64_t)exp2_tab[f >> 16] * e) >> 31);
}

/* 2^x for Q24 x, as a Q31 mantissa in [1, 2) and an exponent */
static uint32_t exp2_me(int32_t x, int *ex)
{
    *ex = x >> 24;  /* floor */
    return exp2_frac((uint32_t)x & 0xffffff);
}

#ifndef CPU_ARM     /* the assembly curve has its own */
/* 2^-d for Q24 d >= 0, Q31 */
static uint32_t exp2_neg(uint32_t d)
{
    uint32_t n = d >> 24, f = d & 0xffffff;
    if (f == 0)
        return n >= 32 ? 0 : 0x80000000u >> n;
    if (n >= 31)
        return 0;
    return exp2_frac(ONE_Q24 - f) >> (n + 1);
}
#endif

/* round(2^x) for Q24 x in [0, 30) */
static int exp2_round(int32_t x)
{
    int ex;
    uint32_t m = exp2_me(x, &ex);
    return (int)(((uint64_t)m + (1ULL << (30 - ex))) >> (31 - ex));
}

static uint32_t isqrt64(uint64_t x)
{
    uint64_t r = 0, b = 1ULL << 62;
    while (b > x)
        b >>= 2;
    while (b)
    {
        if (x >= r + b)
        {
            x -= r + b;
            r = (r >> 1) + b;
        }
        else
            r >>= 1;
        b >>= 2;
    }
    return (uint32_t)r;
}

/* round(x / 2^24) */
static int round_q24(int64_t x)
{
    return x >= 0 ? (int)((x + (ONE_Q24 / 2)) >> 24)
                  : -(int)((-x + (ONE_Q24 / 2)) >> 24);
}

/* z * l / 2^30 for Q30 l, without overflowing for |z| < 2^61 */
static int64_t mul_q30(int64_t z, int32_t l)
{
    int32_t hi = (int32_t)(z >> 30);
    uint32_t lo = (uint32_t)z & 0x3fffffff;
    return (int64_t)hi * l + (((int64_t)lo * l) >> 30);
}

/* (z * m) >> s for |z| < 2^62, 0 <= s < 64, without a 128-bit product */
static int64_t mul_shr(int64_t z, uint32_t m, int s)
{
    int64_t hi = (int64_t)(int32_t)(z >> 32) * m;
    uint64_t lo = (uint64_t)(uint32_t)z * m;
    if (s >= 32)
        return (hi >> (s - 32)) + (int64_t)(lo >> s);
    return hi * ((int64_t)1 << (32 - s)) + (int64_t)(lo >> s);
}

/* Reciprocal of d > 0 for use with mul_shr: z / d = mul_shr(z, inv, sh) / 2^k
 * where 2^62 / (d << n) = inv and the returned shift is 62 - n - k.  Here
 * k is chosen by the caller, so return n. */
static uint32_t recip(uint32_t d, int *n)
{
    *n = clz32(d);
    return (uint32_t)((1ULL << 62) / (d << *n));
}

static int64_t clamp64(int64_t x, int64_t lim)
{
    return x > lim ? lim : (x < -lim ? -lim : x);
}

/** filter response **/

#ifdef CPU_ARM
/* eq_fit_arm.S: the per-point loops, bit for bit the C beside them */
void eq_fit_curve_asm(const struct bcoef *c, const int32_t *l, int n,
                      int32_t *out);
int32_t eq_fit_dot128_asm(const int16_t *a, const int16_t *b);
uint64_t eq_fit_sumsq128_asm(const int32_t *col);
void eq_fit_normcol128_asm(int32_t *col, const int32_t *resid, int16_t *jh,
                           uint32_t inv, int sh, int64_t *g);
#endif

/* log2(pi / fs), set for each fit */
static int32_t l2_pi_fs;


/* 2*log2(tan(pi f / fs)) for p = log2(f), Q24 */
static int32_t tan_l(int32_t p)
{
    /* Horner coefficients, Q30: sin(t)/t and cos(t) in powers of t^2 */
    static const int32_t sinc_c[6] =
        { 1073741824, -178956971, 8947849, -213044, 2959, -27 };
    static const int32_t cos_c[7] =
        { 1073741824, -536870912, 44739243, -1491308, 26631, -296, 2 };
    int32_t lt = p + l2_pi_fs;                  /* log2(theta) */
    int ex;
    uint32_t m = exp2_me(lt, &ex);
    uint32_t th = m >> (1 - ex);                /* theta < 1.43, Q30 */
    uint32_t th2 = (uint32_t)(((uint64_t)th * th) >> 30);
    int32_t s = sinc_c[5], c = cos_c[6];
    for (int k = 4; k >= 0; k--)
        s = sinc_c[k] + (int32_t)(((int64_t)s * th2) >> 30);
    for (int k = 5; k >= 0; k--)
        c = cos_c[k] + (int32_t)(((int64_t)c * th2) >> 30);
    /* log2(tan) = log2(theta) + log2(sin(theta)/theta) - log2(cos(theta)) */
    return 2 * (lt + log2_u64((uint32_t)s) - log2_u64((uint32_t)c));
}

/* m * v (Q31 * Q31) shifted to Q56 */
static inline uint64_t mv_q56(uint32_t m, uint32_t v, int sh)
{
    uint64_t p = (uint64_t)m * v;
    return sh >= 0 ? p >> sh : p << 1;
}

static int coef_shift(int ex)
{
    int sh = 6 - ex;
    return sh > 63 ? 63 : sh;
}

/* log2(A) for a gain in dB, Q24 */
static int32_t gain_l2a(int32_t gain)
{
    return (int32_t)(((int64_t)gain * C_L2A_Q30) >> 30);
}

/* The least log2(Q) band_coef() models at this gain (see struct bcoef),
 * with room for the Jacobian's step in gain */
static int32_t model_qmin(int type, int32_t gain)
{
    int32_t l2a = gain_l2a(gain);

    if (type == EQ_FILTER_LOW_SHELF || type == EQ_FILTER_HIGH_SHELF)
        return (l2a - L2_240) / 2 + 1 + ONE_Q24 / 64;
    return (l2a < 0 ? -l2a : l2a) - 4 * ONE_Q24 + 1 + ONE_Q24 / 64;
}

static void band_coef(int type, const int32_t p[3], struct bcoef *c)
{
    int32_t l2a = gain_l2a(p[1]);                                /* log2 A */
    int32_t l2q2 = 2 * p[2];                                     /* log2 Q^2 */
    int ex;

    c->type = type;
    c->l0 = tan_l(p[0]);
    if (type == EQ_FILTER_LOW_SHELF || type == EQ_FILTER_HIGH_SHELF)
    {
        c->am = exp2_me(l2a - l2q2, &ex);
        c->ash = coef_shift(ex);
        uint32_t a = exp2_me(l2a, &ex);         /* ex in [-2, 1] */
        c->A = (int32_t)(a >> (3 - ex));
        c->off = p[1] / 2;
    }
    else
    {
        c->am = exp2_me(2 * l2a - l2q2, &ex);
        c->ash = coef_shift(ex);
        c->dm = exp2_me(-2 * l2a - l2q2, &ex);
        c->dsh = coef_shift(ex);
        c->off = 0;
    }
}

#ifndef CPU_ARM
/* Response in dB (Q24) at n points given by their tan_l() values.
 *
 * Analog prototypes, with u = (tan(w/2)/tan(w0/2))^2:
 *   peak:  |H|^2 = ((1-u)^2 + u A^2/Q^2) / ((1-u)^2 + u/(A^2 Q^2))
 *   low shelf: A^2 ((A-u)^2 + u A/Q^2) / ((1-Au)^2 + u A/Q^2)
 *   high shelf: A^2 ((1-Au)^2 + u A/Q^2) / ((A-u)^2 + u A/Q^2)
 * Above w0, dividing through by u^2 gives the same forms in v = 1/u (the
 * shelves swap numerator and denominator), so v is always <= 1. */
static void coef_curve(const struct bcoef *c, const int32_t *l, int n,
                       int32_t *out)
{
    for (int i = 0; i < n; i++)
    {
        int32_t dl = l[i] - c->l0;
        uint32_t v = exp2_neg(dl < 0 ? -dl : dl);    /* Q31 */
        uint64_t num, den;

        if (c->type == EQ_FILTER_LOW_SHELF || c->type == EQ_FILTER_HIGH_SHELF)
        {
            int32_t amv = c->A - (int32_t)(v >> 3);                /* Q28 */
            int32_t omav = (1 << 28) - (int32_t)(((int64_t)c->A * v) >> 31);
            uint64_t x = (uint64_t)((int64_t)amv * amv);           /* Q56 */
            uint64_t y = (uint64_t)((int64_t)omav * omav);
            uint64_t sv = mv_q56(c->am, v, c->ash);
            int below = dl < 0;
            if (c->type == EQ_FILTER_HIGH_SHELF)
                below = !below;
            num = (below ? x : y) + sv;
            den = (below ? y : x) + sv;
        }
        else
        {
            uint32_t om = 0x80000000u - v;
            uint64_t t = ((uint64_t)om * om) >> 6;                 /* Q56 */
            num = t + mv_q56(c->am, v, c->ash);
            den = t + mv_q56(c->dm, v, c->dsh);
        }

        int32_t d = log2_u64(num) - log2_u64(den);
        out[i] = c->off + (int32_t)(((int64_t)d * K_DB_Q28) >> 28);
    }
}
#endif

static void band_curve(const struct band *b, const int32_t *l, int n,
                       int32_t *out)
{
    struct bcoef c;
    band_coef(b->type, b->p, &c);
#ifdef CPU_ARM
    eq_fit_curve_asm(&c, l, n, out);
#else
    coef_curve(&c, l, n, out);
#endif
}

static void band_from_q(const struct qband *q, struct band *b)
{
    b->slot = q->slot;
    b->type = q->type;
    b->p[0] = log2_u64(q->fc > 0 ? q->fc : 1);
    b->p[1] = (int32_t)(((int64_t)q->g * ONE_Q24) / 10);
    b->p[2] = log2_u64(q->q > 0 ? q->q : 1) - L2_10;
}

static void qband_curve(const struct qband *q, const int32_t *l, int n,
                        int32_t *out)
{
    struct band b;
    band_from_q(q, &b);
    band_curve(&b, l, n, out);
}

/** the grid, the target and the cost **/

static unsigned int fit_fs;
static int32_t grid_p[NGRID] __attribute__((aligned(4)));
static int32_t grid_l[NGRID];
static int32_t target[NGRID];
static int32_t curves[MAXB][NGRID];  /* per-band curves of current fit */
static int32_t tcurves[MAXB][NGRID]; /* trial curves */
static int32_t resid[NGRID];         /* residuals, Q24 */
static int32_t jac[MAXP][NGRID];     /* Jacobian, Q16, then normalised
                                        columns, Q30 */
static int32_t tmpc[NGRID];

static void setup_grid(unsigned int fs)
{
    fit_fs = fs;
    l2_pi_fs = L2_PI - log2_u64(fs);
    for (int i = 0; i < NGRID; i++)
    {
        int32_t p = L2_20 + (int32_t)(((int64_t)L2_1000 * i) / (NGRID - 1));
        grid_p[i] = p;
        grid_l[i] = tan_l(p);
    }
}

/* Sum of n curves at point i, saturated to the Q24 range */
static int32_t sum_at(int32_t (*cv)[NGRID], int n, int i)
{
    int64_t t = 0;
    for (int b = 0; b < n; b++)
        t += cv[b][i];
    return (int32_t)clamp64(t, INT32_MAX);
}

/* Residuals (Q24) and their sum of squares (Q32). Every point weighs the
 * same: a correction's lowest and highest bands matter as much as the
 * rest. */
static uint64_t eval_cost(int32_t (*cv)[NGRID], int nb, int32_t *res)
{
    uint64_t cost = 0;
    for (int i = 0; i < NGRID; i++)
    {
        int64_t t = (int64_t)sum_at(cv, nb, i) - target[i];
        int32_t r = (int32_t)clamp64(t, INT32_MAX);
        if (res)
            res[i] = r;
        int32_t s = r >> 8;
        cost += (uint64_t)((int64_t)s * s);
    }
    return cost;
}

static uint64_t gain_pen(int32_t gain)
{
    int32_t s = (int32_t)(((int64_t)REG_Q16 * gain) >> 24);       /* Q16 */
    return (uint64_t)((int64_t)s * s);
}

static uint64_t gain_penalty(const struct band *bs, int nb)
{
    uint64_t s = 0;
    for (int b = 0; b < nb; b++)
        s += gain_pen(bs[b].p[1]);
    return s;
}

/* Whether a band in the EQ's units plays as itself on the DSP at either
 * output rate, eq_apply_band() playing one that does not flat, and the fit
 * models it */
static bool qband_fits(const struct qband *q)
{
    struct eq_band_setting s = { q->type, q->fc, q->q, q->g };
    struct band b;

    /* From Q 0.3, alpha = sin(w0)/2Q is under 2 and a peak's
     * 1 + alpha * 10^(24/40) under 8 at any frequency the fit reaches, and
     * model_qmin() is under 0.26 at any gain: nothing to check, and the
     * check is a divide and a sine */
    if (q->q >= 3)
        return true;
    band_from_q(q, &b);
    return b.p[2] >= model_qmin(b.type, b.p[1])
        && eq_band_fits(&s, PLAY_SAMPR_MIN) && eq_band_fits(&s, PLAY_SAMPR_MAX);
}

static void quantise_round(const struct band *b, struct qband *q);

/* Within the ranges, no wider than model_qmin(), and wide enough a Q
 * that the band, rounded, fits the DSP: a wide filter high up overflows
 * its coefficients. */
static void clamp_band(struct band *b)
{
    static const int32_t lo[3] = { L2_20, -GAIN_MAX, L2_QMIN };
    static const int32_t hi[3] = { L2_20000, GAIN_MAX, L2_QMAX };
    struct qband q;

    for (int j = 0; j < 3; j++)
    {
        if (b->p[j] < lo[j]) b->p[j] = lo[j];
        if (b->p[j] > hi[j]) b->p[j] = hi[j];
    }
    b->p[2] = MAX(b->p[2], model_qmin(b->type, b->p[1]));
    for (quantise_round(b, &q); !qband_fits(&q) && b->p[2] < L2_QMAX;
         quantise_round(b, &q))
        b->p[2] += ONE_Q24 / 16;
}

/* Solve M y = c for symmetric positive definite M with unit diagonal and
 * |entries| <= 1, Q30 (row stride MAXP).  c and y are Q24.  Returns 0 if a
 * pivot is too small. */
static int cholesky_solve(int32_t (*M)[MAXP], const int64_t *c, int64_t *y,
                          int n)
{
    static int32_t L[MAXP][MAXP];
    static uint32_t inv[MAXP];
    static int ish[MAXP];
    const int64_t lim = 1LL << 52;

    for (int j = 0; j < n; j++)
    {
        int64_t s = (int64_t)M[j][j] << 30;                         /* Q60 */
        for (int k = 0; k < j; k++)
            s -= (int64_t)L[j][k] * L[j][k];
        if (s < (1LL << 40))   /* pivot below 2^-20 */
            return 0;
        int32_t ljj = (int32_t)isqrt64((uint64_t)s);                 /* Q30 */
        L[j][j] = ljj;
        /* x * 2^30 / ljj = mul_shr(x, inv, 32 - n) */
        inv[j] = recip((uint32_t)ljj, &ish[j]);
        ish[j] = 32 - ish[j];
        for (int i = j + 1; i < n; i++)
        {
            int64_t t = (int64_t)M[i][j] << 30;
            for (int k = 0; k < j; k++)
                t -= (int64_t)L[i][k] * L[j][k];
            t = mul_shr(clamp64(t >> 30, INT32_MAX), inv[j], ish[j]);
            L[i][j] = (int32_t)clamp64(t, 1 << 30);
        }
    }

    for (int i = 0; i < n; i++)
    {
        int64_t s = c[i];
        for (int k = 0; k < i; k++)
            s -= mul_q30(y[k], L[i][k]);
        y[i] = clamp64(mul_shr(clamp64(s, lim), inv[i], ish[i]), lim);
    }
    for (int i = n - 1; i >= 0; i--)
    {
        int64_t s = y[i];
        for (int k = i + 1; k < n; k++)
            s -= mul_q30(y[k], L[k][i]);
        y[i] = clamp64(mul_shr(clamp64(s, lim), inv[i], ish[i]), lim);
    }
    return 1;
}

/** the Levenberg-Marquardt fit **/

static bool (*abort_cb)(void);
static bool aborted;

/* Lets the rest of the player run; the fit gives up once asked to */
static void yield_cpu(void)
{
    yield();
    if (!aborted && abort_cb && abort_cb())
        aborted = true;
}


/* 2^30 / (1 + 2^lam) */
static int32_t damping_mu(int lam)
{
    if (lam >= 0)
        return (int32_t)((1ULL << 60) / ((1ULL << 30) + (1ULL << (30 + lam))));
    return (int32_t)((1ULL << (30 - lam)) / ((1ULL << -lam) + 1));
}

/* Levenberg-Marquardt refit of bs[0..nb-1] in place; returns the cost.
 *
 * With column norms D (penalty included), the scaled system
 * (B + lambda I) y = c has B = D^-1 (J'J + P) D^-1 with a unit diagonal and
 * y = D delta.  Dividing by 1 + lambda keeps every entry within +-1:
 * (mu B_offdiag + I) y = mu c, mu = 1 / (1 + lambda). */
static uint64_t lm_fit(struct band *bs, int nb, int maxit)
{
    static int32_t B[MAXP][MAXP], M[MAXP][MAXP];
    static int16_t jh[MAXP][NGRID] __attribute__((aligned(4)));
                                        /* normalised columns, Q14 */
    static uint32_t dinv[MAXP];         /* reciprocals of column norms */
    static int dsh[MAXP];
    static int64_t cv[MAXP], rhs[MAXP], y[MAXP];
    static const int hs[3] = { 10, 7, 10 };   /* steps 2^-hs */
    static const int32_t maxstep[3] =
        { 2 * ONE_Q24, 12 * ONE_Q24, 2 * ONE_Q24 };
    struct band trial[MAXB];
    int np = 3 * nb;
    int lam = -7;

    for (int b = 0; b < nb; b++)
        band_curve(&bs[b], grid_l, NGRID, curves[b]);
    uint64_t cost = eval_cost(curves, nb, resid) + gain_penalty(bs, nb);

    for (int it = 0; it < maxit; it++)
    {
        /* forward-difference Jacobian: only the perturbed band changes */
        for (int b = 0; b < nb; b++)
        {
            for (int j = 0; j < 3; j++)
            {
                struct band t = bs[b];
                t.p[j] += 1 << (24 - hs[j]);
                band_curve(&t, grid_l, NGRID, tmpc);
                int32_t *col = jac[3 * b + j];
                int sh = hs[j] - 8;
                for (int i = 0; i < NGRID; i++)
                {
                    int64_t d = (int64_t)(tmpc[i] - curves[b][i]);
                    d = sh >= 0 ? d * (1 << sh) : d >> -sh;
                    col[i] = (int32_t)clamp64(d, INT32_MAX);
                }
            }
            yield_cpu();        /* every three curves, a few ms */
            if (aborted)
                return cost;
        }

        /* normalise the columns; build the gradient */
        for (int r = 0; r < np; r++)
        {
            int32_t *col = jac[r];
#ifdef CPU_ARM
            uint64_t s = eq_fit_sumsq128_asm(col);
#else
            uint64_t s = 0;
            for (int i = 0; i < NGRID; i++)
                s += (uint64_t)((int64_t)col[i] * col[i]);
#endif
            if (r % 3 == 1)
                s += (uint64_t)REG_Q16 * REG_Q16;
            uint32_t d = isqrt64(s);
            if (d == 0)
                d = 1;
            int sh;
            uint32_t inv = recip(d, &sh);
            dinv[r] = inv;
            dsh[r] = sh;

            /* col * 2^30 / d (Q30) for the gradient, and a Q14 copy for
             * the Hessian estimate */
            int64_t g = 0;
#ifdef CPU_ARM
            eq_fit_normcol128_asm(col, resid, jh[r], inv, sh, &g);
#else
            for (int i = 0; i < NGRID; i++)
            {
                col[i] = (int32_t)(((int64_t)col[i] * inv) >> (32 - sh));
                g += (int64_t)col[i] * (resid[i] >> 4);             /* Q50 */
                jh[r][i] = (int16_t)(col[i] >> 16);
            }
#endif
            g >>= 26;                                               /* Q24 */
            if (r % 3 == 1)
            {
                /* penalty gradient REG^2 gain / d */
                int64_t pg = (int64_t)REG_Q16 * REG_Q16 * bs[r / 3].p[1];
                g += mul_shr(pg, inv, 62 - sh) >> 16;
            }
            cv[r] = -g;
        }

        for (int r = 0; r < np; r++)
        {
            /* only the step depends on B, not where the fit converges, so
             * Q14 is plenty; |B| <= 1 keeps the 32-bit sum in range */
            for (int c = 0; c < r; c++)
            {
#ifdef CPU_ARM
                int32_t s = eq_fit_dot128_asm(jh[r], jh[c]);
#else
                int32_t s = 0;
                for (int i = 0; i < NGRID; i++)
                    s += jh[r][i] * jh[c][i];
#endif
                B[r][c] = B[c][r] = s * 4;
            }
            if (r % 12 == 11)
                yield_cpu();
        }
        if (aborted)
            return cost;

        uint64_t old = cost;
        int improved = 0;
        for (int tries = 0; tries < 10 && !improved; tries++)
        {
            int32_t mu = damping_mu(lam);
            for (int r = 0; r < np; r++)
            {
                for (int c = 0; c < np; c++)
                    M[r][c] = (int32_t)(((int64_t)B[r][c] * mu) >> 30);
                M[r][r] = 1 << 30;
                rhs[r] = mul_q30(cv[r], mu);
            }

            if (!cholesky_solve(M, rhs, y, np))
            {
                lam = lam + 3 > 30 ? 30 : lam + 3;
                continue;
            }

            for (int b = 0; b < nb; b++)
            {
                trial[b] = bs[b];
                for (int j = 0; j < 3; j++)
                {
                    int r = 3 * b + j;
                    /* y * 2^16 / d */
                    int64_t dlt = mul_shr(clamp64(y[r], 1LL << 46), dinv[r],
                                          46 - dsh[r]);
                    trial[b].p[j] += (int32_t)clamp64(dlt, maxstep[j]);
                }
                clamp_band(&trial[b]);
                band_curve(&trial[b], grid_l, NGRID, tcurves[b]);
                if (b % 3 == 2)
                    yield_cpu();
            }
            if (aborted)
                return cost;

            uint64_t tc = eval_cost(tcurves, nb, NULL) +
                          gain_penalty(trial, nb);
            if (tc < cost)
            {
                for (int b = 0; b < nb; b++)
                {
                    bs[b] = trial[b];
                    for (int i = 0; i < NGRID; i++)
                        curves[b][i] = tcurves[b][i];
                }
                cost = eval_cost(curves, nb, resid) + gain_penalty(bs, nb);
                lam = lam - 2 < -24 ? -24 : lam - 2;
                improved = 1;
            }
            else
            {
                lam = lam + 2 > 30 ? 30 : lam + 2;
            }
        }

        yield_cpu();

        /* stop when an iteration gains less than 2^-13 of the cost */
        if (aborted || !improved || old - cost < (old >> 13) + 1)
            break;
    }
    return cost;
}

/** rounding and the polish **/

static void quantise_round(const struct band *b, struct qband *q)
{
    q->slot = b->slot;
    q->type = b->type;
    q->fc = exp2_round(b->p[0]);
    q->q = exp2_round(b->p[2] + L2_10);
    q->g = round_q24((int64_t)b->p[1] * 10);
    if (q->q < 1)
        q->q = 1;
    if (q->q > 64)
        q->q = 64;
    if (q->g == 0) /* zero gain would disable the band */
        q->g = b->p[1] < 0 ? -1 : 1;
}

/* Rounded to the EQ's units, Q widened if rounding took the band past what
 * the DSP plays */
static void quantise(const struct band *b, struct qband *q)
{
    quantise_round(b, q);
    while (!qband_fits(q) && q->q < 64)
        q->q++;
}

static int qband_valid(const struct qband *q)
{
    return q->fc >= 20 && q->fc <= 20000 && q->q >= 1 && q->q <= 64 &&
           q->g != 0 && q->g >= -240 && q->g <= 240 && qband_fits(q);
}

static uint64_t qband_pen(const struct qband *q)
{
    return gain_pen((int32_t)(((int64_t)q->g * ONE_Q24) / 10));
}

/* Round to the EQ's units, then try +-1 step changes to each while the
 * error goes down. Upstream's runs to 25 passes; past the third they
 * rarely change anything. */
static void quantise_polish(const struct band *bs, int nb, struct qband *out)
{
    static int32_t total[NGRID];
    uint64_t pen = 0;

    for (int b = 0; b < nb; b++)
    {
        quantise(&bs[b], &out[b]);
        qband_curve(&out[b], grid_l, NGRID, curves[b]);
        pen += qband_pen(&out[b]);
    }
    for (int i = 0; i < NGRID; i++)
        total[i] = sum_at(curves, nb, i);
    uint64_t cost = eval_cost(curves, nb, NULL) + pen;

    for (int pass = 0; pass < POLISH_PASSES && !aborted; pass++)
    {
        int changed = 0;
        for (int b = 0; b < nb; b++)
        {
            for (int j = 0; j < 3; j++)
            {
                for (int dir = -1; dir <= 1; dir += 2)
                {
                    struct qband t = out[b];
                    if (j == 0)
                    {
                        int step = t.fc / 200;
                        t.fc += dir * (step > 0 ? step : 1);
                    }
                    else if (j == 1)
                        t.q += dir;
                    else
                        t.g += dir;
                    if (!qband_valid(&t))
                        continue;

                    qband_curve(&t, grid_l, NGRID, tmpc);
                    uint64_t tpen = pen - qband_pen(&out[b]) +
                                    qband_pen(&t);
                    uint64_t c = tpen;
                    for (int i = 0; i < NGRID; i++)
                    {
                        int64_t e = (int64_t)total[i] - curves[b][i] +
                                    tmpc[i] - target[i];
                        int32_t s = (int32_t)clamp64(e >> 8, INT32_MAX);
                        c += (uint64_t)((int64_t)s * s);
                    }
                    if (c < cost)
                    {
                        cost = c;
                        pen = tpen;
                        out[b] = t;
                        for (int i = 0; i < NGRID; i++)
                        {
                            total[i] += tmpc[i] - curves[b][i];
                            curves[b][i] = tmpc[i];
                        }
                        changed = 1;
                    }
                }
            }
            yield_cpu();
        }
        if (!changed)
            break;
    }
}

/* The worst difference between the bands given and a fit of them, on 512
 * points: the fit's own 128 miss up to 0.3 dB between them. */
static int32_t worst_error(const struct band *in, int nin,
                           const struct qband *fit, int nfit)
{
    static int32_t dense_l[NDENSE], want[NDENSE], have[NDENSE];
    static int32_t c[NDENSE];
    int32_t worst = 0;

    for (int i = 0; i < NDENSE; i++)
    {
        dense_l[i] = tan_l(L2_20 + (int32_t)(((int64_t)L2_1000 * i)
                                             / (NDENSE - 1)));
        want[i] = have[i] = 0;
    }
    for (int b = 0; b < nin; b++)
    {
        band_curve(&in[b], dense_l, NDENSE, c);
        for (int i = 0; i < NDENSE; i++)
            want[i] += c[i];
    }
    for (int b = 0; b < nfit; b++)
    {
        qband_curve(&fit[b], dense_l, NDENSE, c);
        for (int i = 0; i < NDENSE; i++)
            have[i] += c[i];
    }
    for (int i = 0; i < NDENSE; i++)
    {
        int32_t e = have[i] - want[i];
        if (e < 0)
            e = -e;
        if (e > worst)
            worst = e;
    }
    return worst;
}

/** the starts: greedy merge, backward elimination **/

/* Every fourth point of the grid: the merge only ranks its choices */
#define NCOARSE (NGRID / 4)

static void coarse_curve(const struct band *b, int32_t *out)
{
    static int32_t coarse_l[NCOARSE];
    for (int i = 0; i < NCOARSE; i++)
        coarse_l[i] = grid_l[4 * i + 2];
    band_curve(b, coarse_l, NCOARSE, out);
}

/* Sum of squares of a - b - c, any of which may be NULL, Q32 */
static uint64_t coarse_err(const int32_t *a, const int32_t *b,
                           const int32_t *c)
{
    uint64_t e = 0;
    for (int i = 0; i < NCOARSE; i++)
    {
        int64_t d = (a ? a[i] : 0) - (b ? b[i] : 0) - (c ? c[i] : 0);
        int32_t s = (int32_t)clamp64(d >> 8, INT32_MAX);
        e += (uint64_t)((int64_t)s * s);
    }
    return e;
}

/* How much a band weighs in placing a merge between two: its gain over its
 * Q, so a large narrow band stays where it is. Q16. */
static uint32_t merge_weight(const struct band *b)
{
    int ex;
    uint32_t m = exp2_me(-b->p[2], &ex);            /* 1/Q, Q31 mantissa */
    uint32_t inv_q = m >> (15 - ex);                /* Q16; Q >= 0.1 */
    uint32_t g = (uint32_t)(b->p[1] < 0 ? -b->p[1] : b->p[1]) >> 8; /* Q16 */
    return (uint32_t)(((uint64_t)g * inv_q) >> 16) + 1;
}

/* Merge or drop, a band at a time, whichever changes the curve least, down
 * to `to`: each same-type pair tried as one band at four Qs (each's own,
 * their geometric mean, half the narrower), each band tried left out. */
static int greedy_merge(struct band *b, int n, int to)
{
    static int32_t r[MAXB][NCOARSE], t[NCOARSE];

    for (int i = 0; i < n; i++)
        coarse_curve(&b[i], r[i]);
    while (n > to && !aborted)
    {
        uint64_t best = UINT64_MAX;
        int bi = -1, bj = -1;
        struct band bm = b[0];

        for (int i = 0; i < n; i++)
        {
            uint64_t e = coarse_err(r[i], NULL, NULL);
            if (e < best)
            {
                best = e;
                bi = i;
                bj = -1;
            }
            for (int j = i + 1; j < n; j++)
            {
                if (b[i].type != b[j].type)
                    continue;
                uint32_t wi = merge_weight(&b[i]), wj = merge_weight(&b[j]);
                int32_t qs[4] = {
                    b[i].p[2], b[j].p[2], (b[i].p[2] + b[j].p[2]) / 2,
                    MIN(b[i].p[2], b[j].p[2]) - ONE_Q24,
                };
                for (int c = 0; c < 4; c++)
                {
                    struct band m = b[i];
                    m.p[0] = (int32_t)(((int64_t)wi * b[i].p[0] +
                                        (int64_t)wj * b[j].p[0]) /
                                       ((int64_t)wi + wj));
                    m.p[1] = b[i].p[1] + b[j].p[1];
                    m.p[2] = qs[c];
                    clamp_band(&m);
                    coarse_curve(&m, t);
                    e = coarse_err(t, r[i], r[j]);
                    if (e < best)
                    {
                        best = e;
                        bi = i;
                        bj = j;
                        bm = m;
                    }
                }
            }
            yield_cpu();
        }
        if (bj >= 0)
        {
            b[bi] = bm;
            coarse_curve(&b[bi], r[bi]);
            b[bj] = b[n - 1];
            memcpy(r[bj], r[n - 1], sizeof r[0]);
        }
        else
        {
            b[bi] = b[n - 1];
            memcpy(r[bi], r[n - 1], sizeof r[0]);
        }
        n--;
    }
    return n;
}

/* Upstream's backward elimination, from all of b down to `to`: each band
 * tried left out with a short refit, the best two refitted fully. b is
 * left holding the fit. */
static void eliminate(struct band *b, int n, int to)
{
    static struct band trial[MAXB], best[2][MAXB];

    for (int k = n; k > to && !aborted; k--)
    {
        uint64_t bestcost[2] = { UINT64_MAX, UINT64_MAX };
        int ncur = k - 1;
        for (int c = 0; c < k && !aborted; c++)
        {
            int m = 0;
            for (int i = 0; i < k; i++)
                if (i != c)
                    trial[m++] = b[i];
            uint64_t cost = lm_fit(trial, ncur, RANK_ITERS);
            if (cost < bestcost[1])
            {
                int slot = 1;
                if (cost < bestcost[0])
                {
                    bestcost[1] = bestcost[0];
                    memcpy(best[1], best[0], ncur * sizeof b[0]);
                    slot = 0;
                }
                bestcost[slot] = cost;
                memcpy(best[slot], trial, ncur * sizeof b[0]);
            }
        }
        if (aborted)
            return;
        int pick = 0;
        uint64_t c0 = lm_fit(best[0], ncur, LM_ITERS);
        if (bestcost[1] != UINT64_MAX && lm_fit(best[1], ncur, LM_ITERS) < c0)
            pick = 1;
        memcpy(b, best[pick], ncur * sizeof b[0]);
    }
}

/** the fit **/

int eq_fit(const struct eq_fit_band *in, int n, int most, unsigned int fs,
           struct eq_band_setting *out, bool (*abort)(void))
{
    static struct band given[MAXB], work[MAXB];
    static struct qband q[FITB];
    int k;

    most = MAX(1, MIN(most, FITB));
    abort_cb = abort;
    aborted = false;
    setup_grid(fs);

    /* The target: the bands as given, Q in hundredths */
    for (int i = 0; i < NGRID; i++)
        target[i] = 0;
    for (int b = 0; b < n; b++)
    {
        given[b].slot = b;
        given[b].type = in[b].type;
        given[b].p[0] = log2_u64(in[b].cutoff > 0 ? in[b].cutoff : 1);
        given[b].p[1] = (int32_t)(((int64_t)in[b].gain * ONE_Q24) / 10);
        given[b].p[2] = log2_u64(in[b].q100 > 0 ? in[b].q100 : 1)
                        - 2 * L2_10;
        if (given[b].p[2] < model_qmin(given[b].type, given[b].p[1]))
            return EQ_FIT_NONE;     /* wider than the fit models */
        band_curve(&given[b], grid_l, NGRID, tmpc);
        for (int i = 0; i < NGRID; i++)
            target[i] += tmpc[i];
    }

    /* Quick: the greedy merge, one fit and the polish */
    memcpy(work, given, n * sizeof work[0]);
    for (int b = 0; b < n; b++)
        clamp_band(&work[b]);
    k = greedy_merge(work, n, most);
    lm_fit(work, k, LM_ITERS);
    quantise_polish(work, k, q);
    if (aborted)
        return EQ_FIT_ABORTED;

    /* Then, if that misses, the long way round: only to the DSP's ten,
     * since it costs many times the rest */
    int32_t err = worst_error(given, n, q, k);
    if (err > PASS_DB && n > FITB && most == FITB)
    {
        memcpy(work, given, n * sizeof work[0]);
        for (int b = 0; b < n; b++)
            clamp_band(&work[b]);
        eliminate(work, n, FITB);
        k = FITB;
        quantise_polish(work, k, q);
        if (aborted)
            return EQ_FIT_ABORTED;
        if (worst_error(given, n, q, k) > PASS_DB)
            return EQ_FIT_NONE;
    }
    else if (err > PASS_DB)
        return EQ_FIT_NONE;

    /* Then a band at a time fewer, while it still passes: each one saved
     * is a filter less playing for as long as the fit does */
    for (int b = 0; b < k; b++)
        band_from_q(&q[b], &work[b]);
    while (k > 1)
    {
        static struct band fewer[MAXB];
        static struct qband qf[FITB];

        memcpy(fewer, work, k * sizeof fewer[0]);
        int kf = greedy_merge(fewer, k, k - 1);
        lm_fit(fewer, kf, LM_ITERS);
        quantise_polish(fewer, kf, qf);
        if (aborted)
            break;              /* the passing fit in hand stands */
        if (worst_error(given, n, qf, kf) > FEWER_DB)
            break;
        k = kf;
        memcpy(work, fewer, k * sizeof work[0]);
        memcpy(q, qf, k * sizeof q[0]);
    }

    /* Cuts before boosts: the sum is the same in any order, but a fit can
     * pair a large boost with a large cut, and the level between them is
     * whichever runs first */
    for (int b = 0; b < k; b++)
    {
        int i;
        for (i = b; i > 0 && out[i - 1].gain > q[b].g; i--)
            out[i] = out[i - 1];
        out[i].type = q[b].type;
        out[i].cutoff = q[b].fc;
        out[i].q = q[b].q;
        out[i].gain = q[b].g;
    }
    return k;
}
