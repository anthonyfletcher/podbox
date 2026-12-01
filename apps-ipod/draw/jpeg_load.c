/***************************************************************************
 * Original code from RockBox
 * was: apps/recorder/jpeg_load.c
 * JPEG image viewer
 * (This is a real mess if it has to be coded in one single C file)
 *
 * A baseline and progressive JPEG decoder that decodes straight to the
 * target size rather than decoding full-size and scaling afterwards -- there
 * is not enough RAM to hold a full-resolution photo. That is what the
 * "fractional decode" in the credits below means: the IDCT can emit an 8x8
 * block as 1x1, 2x2, 4x4, 8x8 or 16x16 pixels, so choosing a scale factor
 * happens before decoding, in calc_scale(), and the rest of the pipeline
 * follows it.
 *
 * Output is produced a row at a time through a callback rather than into a
 * whole-image buffer, which is why store_row_jpeg() exists and why the
 * decoder is driven from outside rather than looping to completion itself.
 *
 * A progressive image is decoded the same way, one row of MCUs at a time.
 * Every scan covers the whole image, so each one is resumed in turn for the
 * row and suspended at its end: its file position and bit-reader state are
 * kept, never its coefficients. Only the coefficients the scale factor uses
 * are stored, one MCU row's worth, so memory grows with the image's width and
 * not its area; scans that only carry coefficients the scale discards are
 * never decoded at all.
 *
 * A four-component image is CMYK, or YCCK under an Adobe marker that says
 * so: K is decoded into each pixel's spare byte, and the row turned to RGB
 * as it is handed out.
 *
 * Parts, in order:
 *   - IDCT: the scaled inverse DCT, vertical then horizontal pass
 *   - input: buffered reads, including the ID3 unsync and base64 variants
 *   - markers: parsing headers, quantisation and Huffman tables
 *   - Huffman decoding: derived tables, the bit buffer, restart markers
 *   - progressive: the scan index, resuming a scan, the coefficient stripe
 *   - baseline: each MCU block's plan, then decoding a block over the bit
 *     buffer held in locals, with coefficients past the scale skipped
 *   - store_row_jpeg(): handing decoded rows out
 *   - read_jpeg_file()/read_jpeg_fd(): scale selection and the entry points
 *
 * The maths below is inherited from the IJG implementation and is best read
 * against that; the comments in it are the original authors'.
 *
 * Copyright (C) 2009 Andrew Mahone fractional decode, split IDCT - 16-point
 *   IDCT based on IJG jpeg-7 pre-release
 * File scrolling addition (C) 2005 Alexander Spyridakis
 * Copyright (C) 2004 Jörg Hohensohn aka [IDC]Dragon
 * Heavily borrowed from the IJG implementation (C) Thomas G. Lane
 * Small & fast downscaling IDCT (C) 2002 by Guido Vollbeding  JPEGclub.org
 * GNU General Public License (version 2+)
 *
 * Baseline JPEG decoder used for album art: Huffman decode, IDCT and
 * YUV-to-native conversion straight into a rockbox bitmap.
 ****************************************************************************/
#include <string.h>
#include "metadata_common.h"
#include "debug.h"
#include "jpeg_load.h"
/*#define JPEG_BS_DEBUG*/
/* #define ROCKBOX_DEBUG_JPEG */
/* for portability of below JPEG code */
#define MEMSET(p,v,c) memset(p,v,c)
#define MEMCPY(d,s,c) memcpy(d,s,c)
#define INLINE static inline
#define ENDIAN_SWAP16(n) n /* only for poor little endian machines */
#ifdef ROCKBOX_DEBUG_JPEG
#define JDEBUGF DEBUGF
#else
#define JDEBUGF(...)
#endif

#if (__GNUC__ >= 6)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshift-negative-value"
#endif

/**************** begin JPEG code ********************/

typedef struct uint8_rgb jpeg_pix_t;
#define JPEG_IDCT_TRANSPOSE
#define JPEG_PIX_SZ (sizeof(jpeg_pix_t))
#define COLOR_EXTRA_IDCT_WS 64
#define V_OUT(n) ws2[8*n]
#define V_IN_ST 1
#define TRANSPOSE_EXTRA_IDCT_WS 64
#define IDCT_WS_SIZE (64 + TRANSPOSE_EXTRA_IDCT_WS + COLOR_EXTRA_IDCT_WS)

/* What a four-component image's C, M, Y (or Y, Cb, Cr) and K hold: Adobe's
 * are stored inverted, 255 for no ink. */
#define JPEG_CMYK       1
#define JPEG_CMYK_ADOBE 2
#define JPEG_YCCK_ADOBE 3

/* process_markers() flag of this decoder's own, set only for a progressive
 * image, whose scans are indexed through to the end of the file. */
#define EOI_SEEN 0x0100

/* More scans than this and the image is refused. libjpeg writes 10 for a
 * colour image and 6 for a grey one. */
#define PROG_MAX_SCANS 32

/* Huffman table slots: four, as the standard allows. A baseline image uses
 * two; an encoder optimising each scan of a progressive one may use all four */
#define HUFF_TBLS 4

/* One scan of a progressive image, and where it was left: everything needed
 * to carry on decoding it from the next row of MCUs. */
struct prog_scan
{
    long pos;                   /* next entropy-coded byte in the file */
    unsigned long bitbuf;
    int bitbuf_bits;
    int marker_val;
    int last_dc_val[4];
    int eobrun;                 /* blocks still to skip in an end-of-band run */
    int restart_interval;
    int restart;                /* MCUs until the next restart marker */
    const unsigned char *dc_tbl[HUFF_TBLS]; /* Huffman tables by slot, as DHT
                                             * bytes */
    const unsigned char *ac_tbl[HUFF_TBLS];
    unsigned char comps;        /* components in the scan */
    unsigned char comp[4];      /* their frame component indices */
    unsigned char dc_sel[4];
    unsigned char ac_sel[4];
    unsigned char ss, se, ah, al; /* spectral band, successive approximation */
    int read_size;              /* bytes to refill with: about a row's */
    int past_end;               /* bytes it asked for past the data */
    bool needed;
};

/* A progressive image's index of scans and its coefficient stripe: one row
 * of MCUs, holding the first nstore coefficients of each block in zig-zag
 * order. Past nstore only whether a coefficient is non-zero is kept, and
 * only for a component with refinement scans that need to know. */
struct prog
{
    struct prog_scan *scans;
    int nscans;
    long end_pos;               /* file offset just past the image */
    int row;                    /* MCU row the stripe is decoded for next */
    bool spent;                 /* every scan has run past the data */
    int eobrun;
    int restart;
    const unsigned char *loaded_dc[HUFF_TBLS]; /* tables now in the derived
                                                * slots */
    const unsigned char *loaded_ac[HUFF_TBLS];
    bool refines[4];            /* component has AC refinement scans */
    int nstore[4];
    int stripe_w[4];            /* blocks across the stripe */
    int bw[4], bh[4];           /* blocks across and down the component */
    int16_t *coef[4];
    uint32_t *nz[4];            /* two words a block, or NULL */
    void *stripe;
    size_t stripe_bytes;
};

/* This can't be in jpeg_load.h because plugin.h includes it, and it conflicts
 * with the definition in jpeg_decoder.h
 */
struct jpeg
{
    int fd;
    int buf_left;
    int buf_index;
    int read_size; /* most bytes a refill reads */
    int read_cap; /* and the most it may ever read: see clip_jpeg_fd() */
    bool read_failed; /* a refill came back empty before the image's end */

    int (*read_buf)(struct jpeg* p_jpeg, size_t count);
    bool (*skip_bytes_seek)(struct jpeg* p_jpeg);
    void* custom_param;
    unsigned long len;
    unsigned long int bitbuf;
    int bitbuf_bits;
    int marker_val;
    int past_end; /* bytes the decoder asked for past the end of the data */
    unsigned char marker;
    int x_size, y_size; /* size of image (can be less than block boundary) */
    int x_phys, y_phys; /* physical size, block aligned */
    int x_mbl; /* x dimension of MBL */
    int y_mbl; /* y dimension of MBL */
    int blocks; /* blocks per MB */
    int restart_interval; /* number of MCUs between RSTm markers */
    int restart; /* blocks until next restart marker */
    int mcu_row; /* current row relative to first row of this row of MCUs */
    unsigned char *out_ptr; /* pointer to current row to output */
    int cur_row; /* current row relative to top of image */
    int set_rows;
    int store_pos[4]; /* for Y block ordering */
    bool jfif; /* saw a JFIF APP0 marker */
    unsigned char adobe; /* Adobe APP14 transform flag + 1, 0 if none */
    bool rgb; /* the components are R, G, B rather than Y, Cb, Cr */
    unsigned char cmyk; /* JPEG_CMYK_*, 0 for three components or one */
    int last_dc_val[4];
    int h_scale[2]; /* horizontal scalefactor = (2**N) / 8 */
    int v_scale[2]; /* same as above, for vertical direction */
    int k_need[2]; /* per component coefficients needed, in zig-zag order */
    int zero_need[2]; /* per compenent number of coefficients to zero */
    jpeg_pix_t *img_buf;

    int16_t quanttable[4][QUANT_TABLE_LENGTH];/* raw quantization tables 0-3 */

    struct huffman_table hufftable[HUFF_TBLS]; /* Huffman tables  */
    struct derived_tbl dc_derived_tbls[HUFF_TBLS]; /* Huffman-LUTs */
    struct derived_tbl ac_derived_tbls[HUFF_TBLS];

    struct frame_component frameheader[4]; /* Component descriptor */
    struct scan_component scanheader[4]; /* Huffman tables per component */
    int scan_comps; /* the scan header's component count, and its */
    int scan_ss, scan_se, scan_ah, scan_al; /* band and approximation */
    int ncomp; /* components in the frame */
    int dht_gen; /* counts Huffman tables defined */
    bool progressive;
    struct prog prog;

    int mcu_membership[10]; /* component of each block */
    unsigned char mcu_pos[10]; /* position of each block in its component */
    bool resize;
    unsigned char buf[JPEG_READ_BUF_SIZE];
    struct img_part part;
};


INLINE unsigned range_limit(int value)
{
#if defined(CPU_ARM)
    /* Note: Uses knowledge that only the low byte of the result is used */
    asm (
        "cmp     %[v], #255          \n"  /* out of range 0..255? */
        "mvnhi   %[v], %[v], asr #31 \n"  /* yes: set all bits to ~(sign_bit) */
        : /* outputs */
        [v]"+r"(value)
    );
    return value;
#else
    /* Both hardware targets are ARM. A simulator is not: config.h ties
     * CPU_ARM to ARCH, which a sim build leaves unset. */
    if ((unsigned)value <= 255)
        return value;

    if (value < 0)
        return 0;

    return 255;
#endif
}

INLINE unsigned scale_output(int value)
{
#if defined(CPU_ARM) && ARM_ARCH >= 6
    asm (
        "usat %[v], #8, %[v], asr #18\n"
        : [v] "+r" (value)
    );
    return value;
#else
    return range_limit(value >> 18);
#endif
}

/* IDCT implementation */


#define CONST_BITS 13
#define PASS1_BITS 2


/* Some C compilers fail to reduce "FIX(constant)" at compile time, thus
* causing a lot of useless floating-point operations at run time.
* To get around this we use the following pre-calculated constants.
* If you change CONST_BITS you may want to add appropriate values.
* (With a reasonable C compiler, you can just rely on the FIX() macro...)
*/
#define FIX_0_298631336  2446 /* FIX(0.298631336) */
#define FIX_0_390180644  3196 /* FIX(0.390180644) */
#define FIX_0_541196100  4433 /* FIX(0.541196100) */
#define FIX_0_765366865  6270 /* FIX(0.765366865) */
#define FIX_0_899976223  7373 /* FIX(0.899976223) */
#define FIX_1_175875602  9633 /* FIX(1.175875602) */
#define FIX_1_501321110 12299 /* FIX(1.501321110) */
#define FIX_1_847759065 15137 /* FIX(1.847759065) */
#define FIX_1_961570560 16069 /* FIX(1.961570560) */
#define FIX_2_053119869 16819 /* FIX(2.053119869) */
#define FIX_2_562915447 20995 /* FIX(2.562915447) */
#define FIX_3_072711026 25172 /* FIX(3.072711026) */



/* Multiply an long variable by an long constant to yield an long result.
* For 8-bit samples with the recommended scaling, all the variable
* and constant values involved are no more than 16 bits wide, so a
* 16x16->32 bit multiply can be used instead of a full 32x32 multiply.
* For 12-bit samples, a full 32-bit multiplication will be needed.
*/
#define MULTIPLY(var1, var2) ((var1) * (var2))

#if defined(CPU_COLDFIRE) || (defined(CPU_ARM) && ARM_ARCH > 4)
#define MULTIPLY16(var,const)  (((short) (var)) * ((short) (const)))
#else
#define MULTIPLY16 MULTIPLY
#endif

/*
 * Macros for handling fixed-point arithmetic; these are used by many
 * but not all of the DCT/IDCT modules.
 *
 * All values are expected to be of type INT32.
 * Fractional constants are scaled left by CONST_BITS bits.
 * CONST_BITS is defined within each module using these macros,
 * and may differ from one module to the next.
 */
#define ONE ((long)1)
#define CONST_SCALE (ONE << CONST_BITS)

/* Convert a positive real constant to an integer scaled by CONST_SCALE.
 * Caution: some C compilers fail to reduce "FIX(constant)" at compile time,
 * thus causing a lot of useless floating-point operations at run time.
 */
#define FIX(x) ((long) ((x) * CONST_SCALE + 0.5))
#define RIGHT_SHIFT(x,shft)     ((x) >> (shft))

/* Descale and correctly round an int value that's scaled by N bits.
* We assume RIGHT_SHIFT rounds towards minus infinity, so adding
* the fudge factor is correct for either sign of X.
*/
#define DESCALE(x,n) (((x) + (1l << ((n)-1))) >> (n))

#define DS_OUT ((CONST_BITS)+(PASS1_BITS)+3)

/*
 * Conversion of full 0-255 range YCrCb to RGB:
 *   |R|   |1.000000 -0.000001  1.402000| |Y'|
 *   |G| = |1.000000 -0.334136 -0.714136| |Pb|
 *   |B|   |1.000000  1.772000  0.000000| |Pr|
 * Scaled (yields s15-bit output):
 *   |R|   |128    0  179| |Y       |
 *   |G| = |128  -43  -91| |Cb - 128|
 *   |B|   |128  227    0| |Cr - 128|
 */
#define YFAC            128
#define RVFAC           179
#define GUFAC           (-43)
#define GVFAC           (-91)
#define BUFAC           227
#define COMPONENT_SHIFT  15

/* The 1-, 2-, 4- and 8-point IDCT passes. Both hardware targets take the
 * hand-written ARM versions from jpeg_idct_arm.S, which SOURCES builds under
 * CPU_ARM; a simulator is not ARM and needs these. Verbatim from upstream
 * apps/recorder/jpeg_load.c -- the 16-point pass below never had an assembler
 * version and is shared. */
#ifndef CPU_ARM
/* horizontal-pass 1-point IDCT */
static void jpeg_idct1h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep)
{
    for (; ws < end; ws += 8)
    {
        *out = range_limit(128 + (int) DESCALE(*ws, 3 + PASS1_BITS));
        out += rowstep;
    }
}

/* vertical-pass 2-point IDCT */
static void jpeg_idct2v(int16_t *ws, int16_t *end)
{
    for (; ws < end; ws++)
    {
        int tmp1 = ws[0*8];
        int tmp2 = ws[1*8];
        ws[0*8] = tmp1 + tmp2;
        ws[1*8] = tmp1 - tmp2;
    }
}

/* horizontal-pass 2-point IDCT */
static void jpeg_idct2h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep)
{
    for (; ws < end; ws += 8, out += rowstep)
    {
        int tmp1 = ws[0] + (ONE << (PASS1_BITS + 2))
                   + (128 << (PASS1_BITS + 3));
        int tmp2 = ws[1];
        out[JPEG_PIX_SZ*0] = range_limit((int) RIGHT_SHIFT(tmp1 + tmp2,
            PASS1_BITS + 3));
        out[JPEG_PIX_SZ*1] = range_limit((int) RIGHT_SHIFT(tmp1 - tmp2,
            PASS1_BITS + 3));
    }
}

/* vertical-pass 4-point IDCT */
static void jpeg_idct4v(int16_t *ws, int16_t *end)
{
    for (; ws < end; ws++)
    {
        int tmp0, tmp2, tmp10, tmp12;
        int z1, z2, z3;
        /* Even part */

        tmp0 = ws[8*0];
        tmp2 = ws[8*2];

        tmp10 = (tmp0 + tmp2) << PASS1_BITS;
        tmp12 = (tmp0 - tmp2) << PASS1_BITS;

        /* Odd part */
        /* Same rotation as in the even part of the 8x8 LL&M IDCT */

        z2 = ws[8*1];
        z3 = ws[8*3];

        z1 = MULTIPLY16(z2 + z3, FIX_0_541196100) +
            (ONE << (CONST_BITS - PASS1_BITS - 1));
        tmp0 = RIGHT_SHIFT(z1 + MULTIPLY16(z3, - FIX_1_847759065),
            CONST_BITS-PASS1_BITS);
        tmp2 = RIGHT_SHIFT(z1 + MULTIPLY16(z2, FIX_0_765366865),
            CONST_BITS-PASS1_BITS);

        /* Final output stage */
        ws[8*0] = (int) (tmp10 + tmp2);
        ws[8*3] = (int) (tmp10 - tmp2);
        ws[8*1] = (int) (tmp12 + tmp0);
        ws[8*2] = (int) (tmp12 - tmp0);
    }
}

/* horizontal-pass 4-point IDCT */
static void jpeg_idct4h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep)
{
    for (; ws < end; out += rowstep, ws += 8)
    {
        int tmp0, tmp2, tmp10, tmp12;
        int z1, z2, z3;
        /* Even part */

        tmp0 = (int) ws[0] + (ONE << (PASS1_BITS + 2))
               + (128 << (PASS1_BITS + 3));
        tmp2 = (int) ws[2];

        tmp10 = (tmp0 + tmp2) << CONST_BITS;
        tmp12 = (tmp0 - tmp2) << CONST_BITS;

        /* Odd part */
        /* Same rotation as in the even part of the 8x8 LL&M IDCT */

        z2 = (int) ws[1];
        z3 = (int) ws[3];

        z1 = MULTIPLY16(z2 + z3, FIX_0_541196100);
        tmp0 = z1 - MULTIPLY16(z3, FIX_1_847759065);
        tmp2 = z1 + MULTIPLY16(z2, FIX_0_765366865);

        /* Final output stage */

        out[JPEG_PIX_SZ*0] = range_limit((int) RIGHT_SHIFT(tmp10 + tmp2,
            DS_OUT));
        out[JPEG_PIX_SZ*3] = range_limit((int) RIGHT_SHIFT(tmp10 - tmp2,
            DS_OUT));
        out[JPEG_PIX_SZ*1] = range_limit((int) RIGHT_SHIFT(tmp12 + tmp0,
            DS_OUT));
        out[JPEG_PIX_SZ*2] = range_limit((int) RIGHT_SHIFT(tmp12 - tmp0,
            DS_OUT));
    }
}

/* vertical-pass 8-point IDCT */
static void jpeg_idct8v(int16_t *ws, int16_t *end)
{
    long tmp0, tmp1, tmp2, tmp3;
    long tmp10, tmp11, tmp12, tmp13;
    long z1, z2, z3, z4, z5;
#ifdef JPEG_IDCT_TRANSPOSE
    int16_t *ws2 = ws + 64;
    for (; ws < end; ws += 8, ws2++)
    {
#else
    for (; ws < end; ws++)
    {
#endif
    /* Due to quantization, we will usually find that many of the input
    * coefficients are zero, especially the AC terms.  We can exploit this
    * by short-circuiting the IDCT calculation for any column in which all
    * the AC terms are zero.  In that case each output is equal to the
    * DC coefficient (with scale factor as needed).
    * With typical images and quantization tables, half or more of the
    * column DCT calculations can be simplified this way.
    */
        if ((ws[V_IN_ST*1] | ws[V_IN_ST*2] | ws[V_IN_ST*3]
           | ws[V_IN_ST*4] | ws[V_IN_ST*5] | ws[V_IN_ST*6] | ws[V_IN_ST*7]) == 0)
        {
            /* AC terms all zero */
            int dcval = ws[V_IN_ST*0] << PASS1_BITS;

            V_OUT(0) = V_OUT(1) = V_OUT(2) = V_OUT(3) = V_OUT(4) = V_OUT(5) =
                       V_OUT(6) = V_OUT(7) = dcval;
            continue;
        }

        /* Even part: reverse the even part of the forward DCT. */
        /* The rotator is sqrt(2)*c(-6). */

        z2 = ws[V_IN_ST*2];
        z3 = ws[V_IN_ST*6];

        z1 = MULTIPLY16(z2 + z3, FIX_0_541196100);
        tmp2 = z1 + MULTIPLY16(z3, - FIX_1_847759065);
        tmp3 = z1 + MULTIPLY16(z2, FIX_0_765366865);

        z2 = ws[V_IN_ST*0] << CONST_BITS;
        z2 += ONE << (CONST_BITS - PASS1_BITS - 1);
        z3 = ws[V_IN_ST*4] << CONST_BITS;

        tmp0 = (z2 + z3);
        tmp1 = (z2 - z3);

        tmp10 = tmp0 + tmp3;
        tmp13 = tmp0 - tmp3;
        tmp11 = tmp1 + tmp2;
        tmp12 = tmp1 - tmp2;

        /* Odd part per figure 8; the matrix is unitary and hence its
           transpose is its inverse.  i0..i3 are y7,y5,y3,y1 respectively. */

        tmp0 = ws[V_IN_ST*7];
        tmp1 = ws[V_IN_ST*5];
        tmp2 = ws[V_IN_ST*3];
        tmp3 = ws[V_IN_ST*1];

        z1 = tmp0 + tmp3;
        z2 = tmp1 + tmp2;
        z3 = tmp0 + tmp2;
        z4 = tmp1 + tmp3;
        z5 = MULTIPLY16(z3 + z4, FIX_1_175875602); /* sqrt(2) * c3 */

        tmp0 = MULTIPLY16(tmp0, FIX_0_298631336); /* sqrt(2) * (-c1+c3+c5-c7) */
        tmp1 = MULTIPLY16(tmp1, FIX_2_053119869); /* sqrt(2) * ( c1+c3-c5+c7) */
        tmp2 = MULTIPLY16(tmp2, FIX_3_072711026); /* sqrt(2) * ( c1+c3+c5-c7) */
        tmp3 = MULTIPLY16(tmp3, FIX_1_501321110); /* sqrt(2) * ( c1+c3-c5-c7) */
        z1 = MULTIPLY16(z1, - FIX_0_899976223); /* sqrt(2) * (c7-c3) */
        z2 = MULTIPLY16(z2, - FIX_2_562915447); /* sqrt(2) * (-c1-c3) */
        z3 = MULTIPLY16(z3, - FIX_1_961570560); /* sqrt(2) * (-c3-c5) */
        z4 = MULTIPLY16(z4, - FIX_0_390180644); /* sqrt(2) * (c5-c3) */

        z3 += z5;
        z4 += z5;

        tmp0 += z1 + z3;
        tmp1 += z2 + z4;
        tmp2 += z2 + z3;
        tmp3 += z1 + z4;

        /* Final output stage: inputs are tmp10..tmp13, tmp0..tmp3 */

        V_OUT(0) = (int) RIGHT_SHIFT(tmp10 + tmp3, CONST_BITS-PASS1_BITS);
        V_OUT(7) = (int) RIGHT_SHIFT(tmp10 - tmp3, CONST_BITS-PASS1_BITS);
        V_OUT(1) = (int) RIGHT_SHIFT(tmp11 + tmp2, CONST_BITS-PASS1_BITS);
        V_OUT(6) = (int) RIGHT_SHIFT(tmp11 - tmp2, CONST_BITS-PASS1_BITS);
        V_OUT(2) = (int) RIGHT_SHIFT(tmp12 + tmp1, CONST_BITS-PASS1_BITS);
        V_OUT(5) = (int) RIGHT_SHIFT(tmp12 - tmp1, CONST_BITS-PASS1_BITS);
        V_OUT(3) = (int) RIGHT_SHIFT(tmp13 + tmp0, CONST_BITS-PASS1_BITS);
        V_OUT(4) = (int) RIGHT_SHIFT(tmp13 - tmp0, CONST_BITS-PASS1_BITS);
    }
}

/* horizontal-pass 8-point IDCT */
static void jpeg_idct8h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep)
{
    long tmp0, tmp1, tmp2, tmp3;
    long tmp10, tmp11, tmp12, tmp13;
    long z1, z2, z3, z4, z5;
    for (; ws < end; out += rowstep, ws += 8)
    {
        /* Rows of zeroes can be exploited in the same way as we did with
         * columns. However, the column calculation has created many nonzero AC
         * terms, so the simplification applies less often (typically 5% to 10%
         * of the time). On machines with very fast multiplication, it's
         * possible that the test takes more time than it's worth.  In that
         * case this section may be commented out.
        */

#ifndef NO_ZERO_ROW_TEST
        if ((ws[1] | ws[2] | ws[3]
           | ws[4] | ws[5] | ws[6] | ws[7]) == 0)
        {
            /* AC terms all zero */
            unsigned char dcval = range_limit(128 + (int) DESCALE((long) ws[0],
                PASS1_BITS+3));

            out[JPEG_PIX_SZ*0] = dcval;
            out[JPEG_PIX_SZ*1] = dcval;
            out[JPEG_PIX_SZ*2] = dcval;
            out[JPEG_PIX_SZ*3] = dcval;
            out[JPEG_PIX_SZ*4] = dcval;
            out[JPEG_PIX_SZ*5] = dcval;
            out[JPEG_PIX_SZ*6] = dcval;
            out[JPEG_PIX_SZ*7] = dcval;
            continue;
        }
#endif

        /* Even part: reverse the even part of the forward DCT. */
        /* The rotator is sqrt(2)*c(-6). */

        z2 = (long) ws[2];
        z3 = (long) ws[6];

        z1 = MULTIPLY16(z2 + z3, FIX_0_541196100);
        tmp2 = z1 + MULTIPLY16(z3, - FIX_1_847759065);
        tmp3 = z1 + MULTIPLY16(z2, FIX_0_765366865);

        z4 = (long) ws[0] + (ONE << (PASS1_BITS + 2))
             + (128 << (PASS1_BITS + 3));
        z4 <<= CONST_BITS;
        z5 = (long) ws[4] << CONST_BITS;
        tmp0 = z4 + z5;
        tmp1 = z4 - z5;

        tmp10 = tmp0 + tmp3;
        tmp13 = tmp0 - tmp3;
        tmp11 = tmp1 + tmp2;
        tmp12 = tmp1 - tmp2;

        /* Odd part per figure 8; the matrix is unitary and hence its
        * transpose is its inverse. i0..i3 are y7,y5,y3,y1 respectively. */

        tmp0 = (long) ws[7];
        tmp1 = (long) ws[5];
        tmp2 = (long) ws[3];
        tmp3 = (long) ws[1];

        z1 = tmp0 + tmp3;
        z2 = tmp1 + tmp2;
        z3 = tmp0 + tmp2;
        z4 = tmp1 + tmp3;
        z5 = MULTIPLY16(z3 + z4, FIX_1_175875602); /* sqrt(2) * c3 */

        tmp0 = MULTIPLY16(tmp0, FIX_0_298631336); /* sqrt(2) * (-c1+c3+c5-c7) */
        tmp1 = MULTIPLY16(tmp1, FIX_2_053119869); /* sqrt(2) * ( c1+c3-c5+c7) */
        tmp2 = MULTIPLY16(tmp2, FIX_3_072711026); /* sqrt(2) * ( c1+c3+c5-c7) */
        tmp3 = MULTIPLY16(tmp3, FIX_1_501321110); /* sqrt(2) * ( c1+c3-c5-c7) */
        z1 = MULTIPLY16(z1, - FIX_0_899976223); /* sqrt(2) * (c7-c3) */
        z2 = MULTIPLY16(z2, - FIX_2_562915447); /* sqrt(2) * (-c1-c3) */
        z3 = MULTIPLY16(z3, - FIX_1_961570560); /* sqrt(2) * (-c3-c5) */
        z4 = MULTIPLY16(z4, - FIX_0_390180644); /* sqrt(2) * (c5-c3) */

        z3 += z5;
        z4 += z5;

        tmp0 += z1 + z3;
        tmp1 += z2 + z4;
        tmp2 += z2 + z3;
        tmp3 += z1 + z4;

        /* Final output stage: inputs are tmp10..tmp13, tmp0..tmp3 */

        out[JPEG_PIX_SZ*0] = range_limit((int) RIGHT_SHIFT(tmp10 + tmp3,
            DS_OUT));
        out[JPEG_PIX_SZ*7] = range_limit((int) RIGHT_SHIFT(tmp10 - tmp3,
            DS_OUT));
        out[JPEG_PIX_SZ*1] = range_limit((int) RIGHT_SHIFT(tmp11 + tmp2,
            DS_OUT));
        out[JPEG_PIX_SZ*6] = range_limit((int) RIGHT_SHIFT(tmp11 - tmp2,
            DS_OUT));
        out[JPEG_PIX_SZ*2] = range_limit((int) RIGHT_SHIFT(tmp12 + tmp1,
            DS_OUT));
        out[JPEG_PIX_SZ*5] = range_limit((int) RIGHT_SHIFT(tmp12 - tmp1,
            DS_OUT));
        out[JPEG_PIX_SZ*3] = range_limit((int) RIGHT_SHIFT(tmp13 + tmp0,
            DS_OUT));
        out[JPEG_PIX_SZ*4] = range_limit((int) RIGHT_SHIFT(tmp13 - tmp0,
            DS_OUT));
    }
}

#else
extern void jpeg_idct1h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep);
extern void jpeg_idct2v(int16_t *ws, int16_t *end);
extern void jpeg_idct2h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep);
extern void jpeg_idct4v(int16_t *ws, int16_t *end);
extern void jpeg_idct4h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep);
extern void jpeg_idct8v(int16_t *ws, int16_t *end);
extern void jpeg_idct8h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep);
#endif

/* vertical-pass 16-point IDCT */
static void jpeg_idct16v(int16_t *ws, int16_t *end)
{
    long tmp0, tmp1, tmp2, tmp3, tmp10, tmp11, tmp12, tmp13;
    long tmp20, tmp21, tmp22, tmp23, tmp24, tmp25, tmp26, tmp27;
    long z1, z2, z3, z4;
    int16_t *ws2 = ws + 64;
    for (; ws < end; ws += 8, ws2++)
    {
        /* Even part */

        tmp0 = ws[V_IN_ST*0] << CONST_BITS;
        /* Add fudge factor here for final descale. */
        tmp0 += 1 << (CONST_BITS-PASS1_BITS-1);

        z1 = ws[V_IN_ST*4];
        tmp1 = MULTIPLY(z1, FIX(1.306562965));      /* c4[16] = c2[8] */
        tmp2 = MULTIPLY(z1, FIX_0_541196100);       /* c12[16] = c6[8] */

        tmp10 = tmp0 + tmp1;
        tmp11 = tmp0 - tmp1;
        tmp12 = tmp0 + tmp2;
        tmp13 = tmp0 - tmp2;

        z1 = ws[V_IN_ST*2];
        z2 = ws[V_IN_ST*6];
        z3 = z1 - z2;
        z4 = MULTIPLY(z3, FIX(0.275899379));        /* c14[16] = c7[8] */
        z3 = MULTIPLY(z3, FIX(1.387039845));        /* c2[16] = c1[8] */

        /* (c6+c2)[16] = (c3+c1)[8] */
        tmp0 = z3 + MULTIPLY(z2, FIX_2_562915447);
        /* (c6-c14)[16] = (c3-c7)[8] */
        tmp1 = z4 + MULTIPLY(z1, FIX_0_899976223);
        /* (c2-c10)[16] = (c1-c5)[8] */
        tmp2 = z3 - MULTIPLY(z1, FIX(0.601344887));
        /* (c10-c14)[16] = (c5-c7)[8] */
        tmp3 = z4 - MULTIPLY(z2, FIX(0.509795579));

        tmp20 = tmp10 + tmp0;
        tmp27 = tmp10 - tmp0;
        tmp21 = tmp12 + tmp1;
        tmp26 = tmp12 - tmp1;
        tmp22 = tmp13 + tmp2;
        tmp25 = tmp13 - tmp2;
        tmp23 = tmp11 + tmp3;
        tmp24 = tmp11 - tmp3;

        /* Odd part */

        z1 = ws[V_IN_ST*1];
        z2 = ws[V_IN_ST*3];
        z3 = ws[V_IN_ST*5];
        z4 = ws[V_IN_ST*7];

        tmp11 = z1 + z3;

        tmp1  = MULTIPLY(z1 + z2, FIX(1.353318001));   /* c3 */
        tmp2  = MULTIPLY(tmp11,   FIX(1.247225013));   /* c5 */
        tmp3  = MULTIPLY(z1 + z4, FIX(1.093201867));   /* c7 */
        tmp10 = MULTIPLY(z1 - z4, FIX(0.897167586));   /* c9 */
        tmp11 = MULTIPLY(tmp11,   FIX(0.666655658));   /* c11 */
        tmp12 = MULTIPLY(z1 - z2, FIX(0.410524528));   /* c13 */
        tmp0  = tmp1 + tmp2 + tmp3 -
            MULTIPLY(z1, FIX(2.286341144));        /* c7+c5+c3-c1 */
        tmp13 = tmp10 + tmp11 + tmp12 -
            MULTIPLY(z1, FIX(1.835730603));        /* c9+c11+c13-c15 */
        z1    = MULTIPLY(z2 + z3, FIX(0.138617169));   /* c15 */
        tmp1  += z1 + MULTIPLY(z2, FIX(0.071888074));  /* c9+c11-c3-c15 */
        tmp2  += z1 - MULTIPLY(z3, FIX(1.125726048));  /* c5+c7+c15-c3 */
        z1    = MULTIPLY(z3 - z2, FIX(1.407403738));   /* c1 */
        tmp11 += z1 - MULTIPLY(z3, FIX(0.766367282));  /* c1+c11-c9-c13 */
        tmp12 += z1 + MULTIPLY(z2, FIX(1.971951411));  /* c1+c5+c13-c7 */
        z2    += z4;
        z1    = MULTIPLY(z2, - FIX(0.666655658));      /* -c11 */
        tmp1  += z1;
        tmp3  += z1 + MULTIPLY(z4, FIX(1.065388962));  /* c3+c11+c15-c7 */
        z2    = MULTIPLY(z2, - FIX(1.247225013));      /* -c5 */
        tmp10 += z2 + MULTIPLY(z4, FIX(3.141271809));  /* c1+c5+c9-c13 */
        tmp12 += z2;
        z2    = MULTIPLY(z3 + z4, - FIX(1.353318001)); /* -c3 */
        tmp2  += z2;
        tmp3  += z2;
        z2    = MULTIPLY(z4 - z3, FIX(0.410524528));   /* c13 */
        tmp10 += z2;
        tmp11 += z2;

        /* Final output stage */
        V_OUT(0)  = (int) RIGHT_SHIFT(tmp20 + tmp0,  CONST_BITS-PASS1_BITS);
        V_OUT(15) = (int) RIGHT_SHIFT(tmp20 - tmp0,  CONST_BITS-PASS1_BITS);
        V_OUT(1)  = (int) RIGHT_SHIFT(tmp21 + tmp1,  CONST_BITS-PASS1_BITS);
        V_OUT(14) = (int) RIGHT_SHIFT(tmp21 - tmp1,  CONST_BITS-PASS1_BITS);
        V_OUT(2)  = (int) RIGHT_SHIFT(tmp22 + tmp2,  CONST_BITS-PASS1_BITS);
        V_OUT(13) = (int) RIGHT_SHIFT(tmp22 - tmp2,  CONST_BITS-PASS1_BITS);
        V_OUT(3)  = (int) RIGHT_SHIFT(tmp23 + tmp3,  CONST_BITS-PASS1_BITS);
        V_OUT(12) = (int) RIGHT_SHIFT(tmp23 - tmp3,  CONST_BITS-PASS1_BITS);
        V_OUT(4)  = (int) RIGHT_SHIFT(tmp24 + tmp10, CONST_BITS-PASS1_BITS);
        V_OUT(11) = (int) RIGHT_SHIFT(tmp24 - tmp10, CONST_BITS-PASS1_BITS);
        V_OUT(5)  = (int) RIGHT_SHIFT(tmp25 + tmp11, CONST_BITS-PASS1_BITS);
        V_OUT(10) = (int) RIGHT_SHIFT(tmp25 - tmp11, CONST_BITS-PASS1_BITS);
        V_OUT(6)  = (int) RIGHT_SHIFT(tmp26 + tmp12, CONST_BITS-PASS1_BITS);
        V_OUT(9)  = (int) RIGHT_SHIFT(tmp26 - tmp12, CONST_BITS-PASS1_BITS);
        V_OUT(7)  = (int) RIGHT_SHIFT(tmp27 + tmp13, CONST_BITS-PASS1_BITS);
        V_OUT(8)  = (int) RIGHT_SHIFT(tmp27 - tmp13, CONST_BITS-PASS1_BITS);
    }
}

/* horizontal-pass 16-point IDCT */
static void jpeg_idct16h(int16_t *ws, unsigned char *out, int16_t *end, int rowstep)
{
    long tmp0, tmp1, tmp2, tmp3, tmp10, tmp11, tmp12, tmp13;
    long tmp20, tmp21, tmp22, tmp23, tmp24, tmp25, tmp26, tmp27;
    long z1, z2, z3, z4;
    for (; ws < end; out += rowstep, ws += 8)
    {
        /* Even part */

        /* Add fudge factor here for final descale. */
        tmp0 = (long) ws[0] + (ONE << (PASS1_BITS+2))
               + (128 << (PASS1_BITS + 3));
        tmp0 <<= CONST_BITS;

        z1 = (long) ws[4];
        tmp1 = MULTIPLY(z1, FIX(1.306562965));      /* c4[16] = c2[8] */
        tmp2 = MULTIPLY(z1, FIX_0_541196100);       /* c12[16] = c6[8] */

        tmp10 = tmp0 + tmp1;
        tmp11 = tmp0 - tmp1;
        tmp12 = tmp0 + tmp2;
        tmp13 = tmp0 - tmp2;

        z1 = (long) ws[2];
        z2 = (long) ws[6];
        z3 = z1 - z2;
        z4 = MULTIPLY(z3, FIX(0.275899379));        /* c14[16] = c7[8] */
        z3 = MULTIPLY(z3, FIX(1.387039845));        /* c2[16] = c1[8] */

        /* (c6+c2)[16] = (c3+c1)[8] */
        tmp0 = z3 + MULTIPLY(z2, FIX_2_562915447);
        /* (c6-c14)[16] = (c3-c7)[8] */
        tmp1 = z4 + MULTIPLY(z1, FIX_0_899976223);
        /* (c2-c10)[16] = (c1-c5)[8] */
        tmp2 = z3 - MULTIPLY(z1, FIX(0.601344887));
        /* (c10-c14)[16] = (c5-c7)[8] */
        tmp3 = z4 - MULTIPLY(z2, FIX(0.509795579));

        tmp20 = tmp10 + tmp0;
        tmp27 = tmp10 - tmp0;
        tmp21 = tmp12 + tmp1;
        tmp26 = tmp12 - tmp1;
        tmp22 = tmp13 + tmp2;
        tmp25 = tmp13 - tmp2;
        tmp23 = tmp11 + tmp3;
        tmp24 = tmp11 - tmp3;

        /* Odd part */

        z1 = (long) ws[1];
        z2 = (long) ws[3];
        z3 = (long) ws[5];
        z4 = (long) ws[7];

        tmp11 = z1 + z3;

        tmp1  = MULTIPLY(z1 + z2, FIX(1.353318001));   /* c3 */
        tmp2  = MULTIPLY(tmp11,   FIX(1.247225013));   /* c5 */
        tmp3  = MULTIPLY(z1 + z4, FIX(1.093201867));   /* c7 */
        tmp10 = MULTIPLY(z1 - z4, FIX(0.897167586));   /* c9 */
        tmp11 = MULTIPLY(tmp11,   FIX(0.666655658));   /* c11 */
        tmp12 = MULTIPLY(z1 - z2, FIX(0.410524528));   /* c13 */
        tmp0  = tmp1 + tmp2 + tmp3 -
            MULTIPLY(z1, FIX(2.286341144));        /* c7+c5+c3-c1 */
        tmp13 = tmp10 + tmp11 + tmp12 -
            MULTIPLY(z1, FIX(1.835730603));        /* c9+c11+c13-c15 */
        z1    = MULTIPLY(z2 + z3, FIX(0.138617169));   /* c15 */
        tmp1  += z1 + MULTIPLY(z2, FIX(0.071888074));  /* c9+c11-c3-c15 */
        tmp2  += z1 - MULTIPLY(z3, FIX(1.125726048));  /* c5+c7+c15-c3 */
        z1    = MULTIPLY(z3 - z2, FIX(1.407403738));   /* c1 */
        tmp11 += z1 - MULTIPLY(z3, FIX(0.766367282));  /* c1+c11-c9-c13 */
        tmp12 += z1 + MULTIPLY(z2, FIX(1.971951411));  /* c1+c5+c13-c7 */
        z2    += z4;
        z1    = MULTIPLY(z2, - FIX(0.666655658));      /* -c11 */
        tmp1  += z1;
        tmp3  += z1 + MULTIPLY(z4, FIX(1.065388962));  /* c3+c11+c15-c7 */
        z2    = MULTIPLY(z2, - FIX(1.247225013));      /* -c5 */
        tmp10 += z2 + MULTIPLY(z4, FIX(3.141271809));  /* c1+c5+c9-c13 */
        tmp12 += z2;
        z2    = MULTIPLY(z3 + z4, - FIX(1.353318001)); /* -c3 */
        tmp2  += z2;
        tmp3  += z2;
        z2    = MULTIPLY(z4 - z3, FIX(0.410524528));   /* c13 */
        tmp10 += z2;
        tmp11 += z2;

        /* Final output stage */

        out[JPEG_PIX_SZ*0]  = scale_output(tmp20 + tmp0);
        out[JPEG_PIX_SZ*15] = scale_output(tmp20 - tmp0);
        out[JPEG_PIX_SZ*1]  = scale_output(tmp21 + tmp1);
        out[JPEG_PIX_SZ*14] = scale_output(tmp21 - tmp1);
        out[JPEG_PIX_SZ*2]  = scale_output(tmp22 + tmp2);
        out[JPEG_PIX_SZ*13] = scale_output(tmp22 - tmp2);
        out[JPEG_PIX_SZ*3]  = scale_output(tmp23 + tmp3);
        out[JPEG_PIX_SZ*12] = scale_output(tmp23 - tmp3);
        out[JPEG_PIX_SZ*4]  = scale_output(tmp24 + tmp10);
        out[JPEG_PIX_SZ*11] = scale_output(tmp24 - tmp10);
        out[JPEG_PIX_SZ*5]  = scale_output(tmp25 + tmp11);
        out[JPEG_PIX_SZ*10] = scale_output(tmp25 - tmp11);
        out[JPEG_PIX_SZ*6]  = scale_output(tmp26 + tmp12);
        out[JPEG_PIX_SZ*9]  = scale_output(tmp26 - tmp12);
        out[JPEG_PIX_SZ*7]  = scale_output(tmp27 + tmp13);
        out[JPEG_PIX_SZ*8]  = scale_output(tmp27 - tmp13);
    }
}

struct idct_entry {
    int scale;
    void (*v_idct)(int16_t *ws, int16_t *end);
    void (*h_idct)(int16_t *ws, unsigned char *out, int16_t *end, int rowstep);
};

static const struct idct_entry idct_tbl[] = {
    { PASS1_BITS, NULL, jpeg_idct1h },
    { PASS1_BITS, jpeg_idct2v, jpeg_idct2h },
    { 0, jpeg_idct4v, jpeg_idct4h },
    { 0, jpeg_idct8v, jpeg_idct8h },
    { 0, jpeg_idct16v, jpeg_idct16h },
};

/* JPEG decoder implementation */


/* A read that ends on a 4 KB boundary of the file if it can, or a 512-byte
 * one: every read after the first is then whole sectors, which the file
 * system reads straight into the buffer rather than a sector at a time
 * through its cache. */
static int read_buf(struct jpeg* p_jpeg, size_t count)
{
    off_t pos = lseek(p_jpeg->fd, 0, SEEK_CUR);

    if (pos >= 0)
    {
        off_t end = (pos + count) & ~(off_t)4095;

        if (end <= pos)
            end = (pos + count) & ~(off_t)511;
        if (end > pos)
            count = end - pos;
    }
    return read(p_jpeg->fd, p_jpeg->buf, count);
}

INLINE void fill_buf(struct jpeg* p_jpeg)
{
    p_jpeg->buf_left = p_jpeg->read_buf(p_jpeg,
        MIN((unsigned long)MIN(p_jpeg->read_size, p_jpeg->read_cap),
            p_jpeg->len));
    p_jpeg->buf_index = 0;
    if (p_jpeg->buf_left > 0)
        p_jpeg->len -= p_jpeg->buf_left;
    else if (p_jpeg->len > 0)
        p_jpeg->read_failed = true;
}

static int read_buf_id3_unsync(struct jpeg* p_jpeg, size_t count)
{
    count = read(p_jpeg->fd, p_jpeg->buf, count);
    return id3_unsynchronize(p_jpeg->buf, count, (bool*) &p_jpeg->custom_param);
}

static int read_buf_vorbis_base64(struct jpeg* p_jpeg, size_t count)
{
    struct ogg_file* ogg = p_jpeg->custom_param;
    unsigned char* buf = p_jpeg->buf;
    count = ogg_file_read(ogg, buf, count);
    if (count == (size_t) -1)
        return 0;

    return base64_decode(buf, count, buf);
}

/* when pjpeg->read_buf involves additional data processing (like base64 decoding)
 * we can't use lseek and have to call pjpeg->read_buf for proper seek */
static bool skip_bytes_read_buf(struct jpeg* p_jpeg)
{
    do
    {
        int count = -p_jpeg->buf_left;
        fill_buf(p_jpeg);
        /* Nothing read is the end of it, not a reason to ask again: `count`
         * does not shrink when the refill is empty, so the loop would take
         * the same turn forever -- and with len exhausted the read costs no
         * disk and does not yield, which makes it a spin rather than a
         * stall. jpeg_getc() draws the same line at the same place. */
        if (p_jpeg->buf_left <= 0)
            return false;
        p_jpeg->buf_left -= count;
        p_jpeg->buf_index += count;
    } while (p_jpeg->buf_left < 0);
    return true;
}


static unsigned char *jpeg_getc(struct jpeg* p_jpeg)
{
    if (UNLIKELY(p_jpeg->buf_left < 1))
        fill_buf(p_jpeg);
    if (UNLIKELY(p_jpeg->buf_left < 1))
        return NULL;
    p_jpeg->buf_left--;
    return (p_jpeg->buf_index++) + p_jpeg->buf;
}

static bool skip_bytes_seek(struct jpeg* p_jpeg)
{
    if (UNLIKELY(lseek(p_jpeg->fd, -p_jpeg->buf_left, SEEK_CUR) < 0))
        return false;
    /* the bytes seeked over are no longer to come: counted, a file cut
     * short after them decodes as far as it goes */
    p_jpeg->len -= MIN(p_jpeg->len, (unsigned long)-p_jpeg->buf_left);
    p_jpeg->buf_left = 0;
    return true;
}

static bool skip_bytes(struct jpeg* p_jpeg, int count)
{
    p_jpeg->buf_left -= count;
    p_jpeg->buf_index += count;
    return p_jpeg->buf_left >= 0 || p_jpeg->skip_bytes_seek(p_jpeg);
}

static void jpeg_putc(struct jpeg* p_jpeg)
{
    p_jpeg->buf_left++;
    p_jpeg->buf_index--;
}

/* A segment shorter than what was read of it leaves a negative count,
 * which would move the read position back before the buffer. */
#define e_skip_bytes(jpeg, count) \
do {\
    if (UNLIKELY((count) < 0 || !skip_bytes((jpeg),(count)))) \
        return -1; \
} while (0)

#define e_getc(jpeg, code) \
({ \
    unsigned char *c; \
    if (UNLIKELY(!(c = jpeg_getc(jpeg)))) \
        return (code); \
    *c; \
})

#define d_getc(jpeg, def) \
({ \
    unsigned char *cp = jpeg_getc(jpeg); \
    unsigned char c; \
    if (LIKELY(cp)) \
        c = *cp; \
    else \
    { \
        c = (def); \
        (jpeg)->past_end++; \
    } \
    c; \
})

/* Preprocess the JPEG JFIF file */
/* Is this a real prefix code, or does it claim more codes of some length than
 * that length has room for?
 *
 * Nothing else asks, and the length check beside the call sites is not the
 * same question. fix_huff_tbl() generates codes by the canonical rule, and an
 * over-subscribed table simply runs that generator past the end of its length:
 * huffcode[p] grows beyond 2^l, and the lookahead fill shifts it left into
 * look_nbits[], which has 256 entries. 162 codes of length one -- which the
 * AC length check permits -- puts the write about 80 KB past the end of it,
 * through the rest of struct jpeg and out the far side. The same overflow
 * leaves mincode[] above any code that can actually be read, so the slow
 * decode path indexes pub[] from a negative offset as well.
 *
 * The bookkeeping is DEFLATE's, and the same this tree already uses in
 * files/inflate.c's construct(): every length doubles the codes available and
 * spends what the table asks for, so going negative means it asked for more
 * than exist. An incomplete table (left > 0) is left alone -- it decodes, and
 * refusing it would reject files that work.
 */
static bool huff_counts_ok(const int *counts)
{
    int l, left = 1;

    for (l = 0; l < 16; l++)
    {
        left <<= 1;
        left -= counts[l];
        if (left < 0)
            return false;
    }
    return true;
}

static int process_markers(struct jpeg* p_jpeg)
{
    unsigned char c;
    int marker_size; /* variable length of marker segment */
    int i, j, n;
    int ret = 0; /* returned flags */
    bool done = false;

    while (!done)
    {
        c = e_getc(p_jpeg, -1);
        if (c != 0xFF) /* no marker? */
        {
            JDEBUGF("Non-marker data\n");
            continue; /* discard */
        }

        c = e_getc(p_jpeg, -1);
        JDEBUGF("marker value %X\n",c);
        switch (c)
        {
        case 0xFF: /* Previous FF was fill byte */
            jpeg_putc(p_jpeg); /* This FF could be start of a marker */
            continue;
        case 0x00: /* Zero stuffed byte */
            break; /* discard */

        case 0xC0: /* SOF Huff  - Baseline DCT */
        case 0xC1: /* SOF Huff  - Extended sequential DCT (8 bit samples) */
        case 0xC2: /* SOF Huff  - Progressive DCT*/
            {
                JDEBUGF("SOF marker ");
                /* Indexing a progressive image reads on past its first scan,
                 * where a second frame header would resize everything
                 * already laid out from the first. */
                if (p_jpeg->progressive)
                    return -2;
                p_jpeg->progressive = (c == 0xC2);
                ret |= SOF0;
                marker_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                marker_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                JDEBUGF("len: %d\n", marker_size);
                n = e_getc(p_jpeg, -1); /* sample precision (= 8 or 12) */
                if (n != 8)
                {
                    return(-1); /* Unsupported sample precision */
                }
                p_jpeg->y_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                p_jpeg->y_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                p_jpeg->x_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                p_jpeg->x_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                JDEBUGF("  dimensions: %dx%d\n", p_jpeg->x_size,
                    p_jpeg->y_size);

                n = (marker_size-2-6)/3;
                if (e_getc(p_jpeg, -1) != n || n < 1 || n == 2 || n > 4)
                {
                    return(-2); /* Unsupported SOF0 component specification */
                }
                for (i=0; i<n; i++)
                {
                    /* Component info */
                    p_jpeg->frameheader[i].ID = e_getc(p_jpeg, -1);
                    p_jpeg->frameheader[i].horizontal_sampling =
                        (c = e_getc(p_jpeg, -1)) >> 4;
                    p_jpeg->frameheader[i].vertical_sampling = c & 0x0F;
                    p_jpeg->frameheader[i].quanttable_select =
                        e_getc(p_jpeg, -1);
                    if (p_jpeg->frameheader[i].quanttable_select > 3)
                        return -8; /* Unsupported quantization table */
                    /* Zero is rejected as firmly as too-large: fix_headers()
                     * divides by the luma factors, and set_idct_scale()
                     * subtracts the chroma ones. A sampling factor of 0 is
                     * not legal JPEG; only a corrupt or hostile file carries
                     * one, and the artwork cache decodes whatever the
                     * library holds. */
                    if (p_jpeg->frameheader[i].horizontal_sampling > 2
                     || p_jpeg->frameheader[i].vertical_sampling > 2
                     || p_jpeg->frameheader[i].horizontal_sampling < 1
                     || p_jpeg->frameheader[i].vertical_sampling < 1)
                    return -3; /* Unsupported SOF0 subsampling */
                }
                p_jpeg->blocks = n;
                p_jpeg->ncomp = n;
                for (i=1; i<n; i++)
                {   /* chroma must be one block per MCU, or sampled like
                       luma when that is 1x2 or 2x1 (2x2 on all components
                       would exceed 10 blocks per MCU), and both chroma
                       components alike: set_idct_scale() sizes them both
                       from the first. K may instead be sampled like luma,
                       which comp_class() gives luma's scale. */
                    int h = p_jpeg->frameheader[i].horizontal_sampling;
                    int v = p_jpeg->frameheader[i].vertical_sampling;
                    if (i == 3
                     && h == p_jpeg->frameheader[0].horizontal_sampling
                     && v == p_jpeg->frameheader[0].vertical_sampling)
                        continue;
                    if ((h != 1 || v != 1)
                     && (h != p_jpeg->frameheader[0].horizontal_sampling
                      || v != p_jpeg->frameheader[0].vertical_sampling
                      || h == v))
                        return -3; /* Unsupported SOF0 subsampling */
                    if (h != p_jpeg->frameheader[1].horizontal_sampling
                     || v != p_jpeg->frameheader[1].vertical_sampling)
                        return -3;
                }
                /* A single-component scan is non-interleaved: the MCU is one
                   8x8 block regardless of the sampling factors (T.81 A.2.2) */
                if (n == 1)
                {
                    p_jpeg->frameheader[0].horizontal_sampling = 1;
                    p_jpeg->frameheader[0].vertical_sampling = 1;
                }
            }
            break;

        case 0xC3: /* SOF Huff  - Spatial (sequential) lossless*/
        case 0xC5: /* SOF Huff  - Differential sequential DCT*/
        case 0xC6: /* SOF Huff  - Differential progressive DCT*/
        case 0xC7: /* SOF Huff  - Differential spatial*/
        case 0xC8: /* SOF Arith - Reserved for JPEG extensions*/
        case 0xC9: /* SOF Arith - Extended sequential DCT*/
        case 0xCA: /* SOF Arith - Progressive DCT*/
        case 0xCB: /* SOF Arith - Spatial (sequential) lossless*/
        case 0xCD: /* SOF Arith - Differential sequential DCT*/
        case 0xCE: /* SOF Arith - Differential progressive DCT*/
        case 0xCF: /* SOF Arith - Differential spatial*/
            {
                return (-4); /* other DCT model than baseline not implemented */
            }

        case 0xC4: /* Define Huffman Table(s) */
            {
                ret |= DHT;
                marker_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                marker_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                marker_size -= 2;

                while (marker_size > 17) /* another table */
                {
                    c = e_getc(p_jpeg, -1);
                    marker_size--;
                    p_jpeg->dht_gen++;
                    int sum = 0;
                    i = c & 0x0F; /* table index */
                    if (i >= HUFF_TBLS)
                    {
                        return (-5); /* Huffman table index out of range */
                    } else {
                        if (c & 0xF0) /* AC table */
                        {
                            for (j=0; j<16; j++)
                            {
                                p_jpeg->hufftable[i].huffmancodes_ac[j] =
                                    (c = e_getc(p_jpeg, -1));
                                sum += c;
                                marker_size -= 1;
                            }
                            if(16 + sum > AC_LEN)
                                return -10; /* longer than allowed */
                            if(!huff_counts_ok(
                                   p_jpeg->hufftable[i].huffmancodes_ac))
                                return -12; /* not a prefix code */

                            for (; j < 16 + sum; j++)
                            {
                                p_jpeg->hufftable[i].huffmancodes_ac[j] =
                                    e_getc(p_jpeg, -1);
                                marker_size--;
                            }
                        }
                        else /* DC table */
                        {
                            for (j=0; j<16; j++)
                            {
                                p_jpeg->hufftable[i].huffmancodes_dc[j] =
                                    (c = e_getc(p_jpeg, -1));
                                sum += c;
                                marker_size--;
                            }
                            if(16 + sum > DC_LEN)
                                return -11; /* longer than allowed */
                            if(!huff_counts_ok(
                                   p_jpeg->hufftable[i].huffmancodes_dc))
                                return -13; /* not a prefix code */

                            /* a DC symbol is the bit count of the difference
                               that follows, which get_bits() takes up to 16
                               of; more would shift past the bit buffer */
                            for (; j < 16 + sum; j++)
                            {
                                c = e_getc(p_jpeg, -1);
                                if (c > 16)
                                    return -15; /* DC symbol out of range */
                                p_jpeg->hufftable[i].huffmancodes_dc[j] = c;
                                marker_size--;
                            }
                        }
                    }
                } /* while */
                e_skip_bytes(p_jpeg, marker_size);
            }
            break;

        case 0xCC: /* Define Arithmetic coding conditioning(s) */
            return(-6); /* Arithmetic coding not supported */

        case 0xD8: /* Start of Image */
            JDEBUGF("SOI\n");
            break;
        case 0xD9: /* End of Image */
            JDEBUGF("EOI\n");
            if (p_jpeg->progressive)
            {
                ret |= EOI_SEEN;
                done = true;
            }
            break;
        case 0x01: /* for temp private use arith code */
            JDEBUGF("private\n");
            break; /* skip parameterless marker */


        case 0xDA: /* Start of Scan */
            {
                ret |= SOS;
                marker_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                marker_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                marker_size -= 2;
                p_jpeg->rgb = p_jpeg->ncomp == 3 && jpeg_is_rgb(p_jpeg->jfif,
                    p_jpeg->adobe, p_jpeg->frameheader[0].ID,
                    p_jpeg->frameheader[1].ID, p_jpeg->frameheader[2].ID);
                p_jpeg->cmyk = p_jpeg->ncomp != 4 ? 0
                             : p_jpeg->adobe == 3 ? JPEG_YCCK_ADOBE
                             : p_jpeg->adobe ? JPEG_CMYK_ADOBE : JPEG_CMYK;

                if (p_jpeg->progressive)
                {
                    /* Any subset of the components, with the band and
                     * approximation the scan carries. The second half of
                     * the band test is what makes a DC scan DC only, and
                     * an AC one a single component's. */
                    n = e_getc(p_jpeg, -1);
                    if (n < 1 || n > p_jpeg->ncomp || marker_size != 4 + 2 * n)
                        return -7;
                    for (i = 0; i < n; i++)
                    {
                        p_jpeg->scanheader[i].ID = e_getc(p_jpeg, -1);
                        c = e_getc(p_jpeg, -1);
                        /* checked before it is stored: indexing stops at a
                         * bad scan and decodes the scans before it, and the
                         * selectors index the derived tables */
                        if ((c >> 4) >= HUFF_TBLS || (c & 0x0F) >= HUFF_TBLS)
                            return -7;
                        p_jpeg->scanheader[i].DC_select = c >> 4;
                        p_jpeg->scanheader[i].AC_select = c & 0x0F;
                    }
                    p_jpeg->scan_comps = n;
                    p_jpeg->scan_ss = e_getc(p_jpeg, -1);
                    p_jpeg->scan_se = e_getc(p_jpeg, -1);
                    c = e_getc(p_jpeg, -1);
                    p_jpeg->scan_ah = c >> 4;
                    p_jpeg->scan_al = c & 0x0F;
                    if (p_jpeg->scan_se > 63
                        || p_jpeg->scan_ss > p_jpeg->scan_se
                        || (p_jpeg->scan_ss == 0) != (p_jpeg->scan_se == 0)
                        || (p_jpeg->scan_ss != 0 && n != 1)
                        || p_jpeg->scan_ah > 13 || p_jpeg->scan_al > 13)
                        return -7;
                    done = true;
                    break;
                }

                n = (marker_size-1-3)/2;
                if (e_getc(p_jpeg, -1) != n || n < 1 || n == 2 || n > 4
                    /* one scan with all components; multi-scan files and
                       SOS before SOF are not supported (blocks = Nf here) */
                    || n != p_jpeg->blocks)
                {
                    return (-7); /* Unsupported SOS component specification */
                }
                marker_size--;
                for (i=0; i<n; i++)
                {
                    p_jpeg->scanheader[i].ID = e_getc(p_jpeg, -1);
                    if (p_jpeg->scanheader[i].ID != p_jpeg->frameheader[i].ID)
                    {
                        return (-7); /* components out of frame order */
                    }
                    p_jpeg->scanheader[i].DC_select = (c = e_getc(p_jpeg, -1))
                        >> 4;
                    p_jpeg->scanheader[i].AC_select = c & 0x0F;
                    marker_size -= 2;
                    if (p_jpeg->scanheader[i].DC_select >= HUFF_TBLS
                     || p_jpeg->scanheader[i].AC_select >= HUFF_TBLS)
                    {
                        return (-5); /* Huffman table index out of range */
                    }
                }
                /* skip spectral information */
                e_skip_bytes(p_jpeg, marker_size);
                done = true;
            }
            break;

        case 0xDB: /* Define quantization Table(s) */
            {
                ret |= DQT;
                marker_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                marker_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                marker_size -= 2;

                while (marker_size > QUANT_TABLE_LENGTH) /* another table */
                {
                    int id = e_getc(p_jpeg, -1); /* Pq: precision, Tq: ID */
                    int pq = id >> 4;
                    id &= 0x0F;
                    marker_size -= 1 + QUANT_TABLE_LENGTH * (pq + 1);
                    if (id >= 4 || pq > 1 || marker_size < 0)
                    {
                        return (-8); /* Unsupported quantization table */
                    }
                    /* Read Quantisation table: */
                    for (j=0; j<QUANT_TABLE_LENGTH; j++)
                    {
                        int q = e_getc(p_jpeg, -1);
                        if (pq) /* 16 bit entries (SOF1) */
                            q = q << 8 | e_getc(p_jpeg, -1);
                        if (q > 8191)
                            return (-8); /* too big once scaled for the IDCT */
                        p_jpeg->quanttable[id][j] = q;
                    }
                }
                e_skip_bytes(p_jpeg, marker_size);
            }
            break;

        case 0xDD: /* Define Restart Interval */
            {
                marker_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                marker_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                marker_size -= 4;
                /* Highbyte */
                p_jpeg->restart_interval = e_getc(p_jpeg, -1) << 8;
                p_jpeg->restart_interval |= e_getc(p_jpeg, -1); /* Lowbyte */
                e_skip_bytes(p_jpeg, marker_size); /* skip segment */
            }
            break;

        case 0xDC: /* Define Number of Lines */
        case 0xDE: /* Define Hierarchical progression */
        case 0xDF: /* Expand Reference Component(s) */
        case 0xE0: /* Application Field 0*/
        case 0xE1: /* Application Field 1*/
        case 0xE2: /* Application Field 2*/
        case 0xE3: /* Application Field 3*/
        case 0xE4: /* Application Field 4*/
        case 0xE5: /* Application Field 5*/
        case 0xE6: /* Application Field 6*/
        case 0xE7: /* Application Field 7*/
        case 0xE8: /* Application Field 8*/
        case 0xE9: /* Application Field 9*/
        case 0xEA: /* Application Field 10*/
        case 0xEB: /* Application Field 11*/
        case 0xEC: /* Application Field 12*/
        case 0xED: /* Application Field 13*/
        case 0xEE: /* Application Field 14*/
        case 0xEF: /* Application Field 15*/
        case 0xFE: /* Comment */
            {
                unsigned char id[12];
                int marker = c;
                marker_size = e_getc(p_jpeg, -1) << 8; /* Highbyte */
                marker_size |= e_getc(p_jpeg, -1); /* Lowbyte */
                marker_size -= 2;
                n = 0;
                if (marker == 0xE0 || marker == 0xEE)
                {   /* JFIF or Adobe: may say which colour space is used */
                    n = MIN(marker_size, (int)sizeof(id));
                    for (i = 0; i < n; i++)
                        id[i] = e_getc(p_jpeg, -1);
                    jpeg_app_colorspace(marker, id, n, &p_jpeg->jfif,
                                        &p_jpeg->adobe);
                }
                JDEBUGF("unhandled marker len %d\n", marker_size);
                e_skip_bytes(p_jpeg, marker_size - n); /* skip segment */
            }
            break;

        case 0xF0: /* Reserved for JPEG extensions */
        case 0xF1: /* Reserved for JPEG extensions */
        case 0xF2: /* Reserved for JPEG extensions */
        case 0xF3: /* Reserved for JPEG extensions */
        case 0xF4: /* Reserved for JPEG extensions */
        case 0xF5: /* Reserved for JPEG extensions */
        case 0xF6: /* Reserved for JPEG extensions */
        case 0xF7: /* Reserved for JPEG extensions */
        case 0xF8: /* Reserved for JPEG extensions */
        case 0xF9: /* Reserved for JPEG extensions */
        case 0xFA: /* Reserved for JPEG extensions */
        case 0xFB: /* Reserved for JPEG extensions */
        case 0xFC: /* Reserved for JPEG extensions */
        case 0xFD: /* Reserved for JPEG extensions */
        case 0x02: /* Reserved */
        default:
            return (-9); /* Unknown marker */
        } /* switch */
    } /* while */

    return (ret); /* return flags with seen markers */
}

const struct huffman_table jpeg_std_luma =
{
    {
        0x00,0x01,0x05,0x01,0x01,0x01,0x01,0x01,0x01,0x00,0x00,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B
    },
    {
        0x00,0x02,0x01,0x03,0x03,0x02,0x04,0x03,0x05,0x05,0x04,0x04,0x00,0x00,
        0x01,0x7D,0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,
        0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,0x23,0x42,
        0xB1,0xC1,0x15,0x52,0xD1,0xF0,0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,
        0x17,0x18,0x19,0x1A,0x25,0x26,0x27,0x28,0x29,0x2A,0x34,0x35,0x36,0x37,
        0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,
        0x56,0x57,0x58,0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,
        0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
        0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,0xA4,0xA5,
        0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7,0xB8,0xB9,0xBA,
        0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,
        0xD7,0xD8,0xD9,0xDA,0xE1,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,
        0xF1,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA
    }
};

const struct huffman_table jpeg_std_chroma =
{
    {
        0x00,0x03,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x00,0x00,0x00,
        0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A,0x0B
    },
    {
        0x00,0x02,0x01,0x02,0x04,0x04,0x03,0x04,0x07,0x05,0x04,0x04,0x00,0x01,
        0x02,0x77,0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,
        0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xA1,0xB1,
        0xC1,0x09,0x23,0x33,0x52,0xF0,0x15,0x62,0x72,0xD1,0x0A,0x16,0x24,0x34,
        0xE1,0x25,0xF1,0x17,0x18,0x19,0x1A,0x26,0x27,0x28,0x29,0x2A,0x35,0x36,
        0x37,0x38,0x39,0x3A,0x43,0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,
        0x55,0x56,0x57,0x58,0x59,0x5A,0x63,0x64,0x65,0x66,0x67,0x68,0x69,0x6A,
        0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x82,0x83,0x84,0x85,0x86,0x87,
        0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2,0xA3,
        0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7,0xB8,
        0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,
        0xD5,0xD6,0xD7,0xD8,0xD9,0xDA,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,
        0xEA,0xF2,0xF3,0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA
    }
};

static void default_huff_tbl(struct jpeg* p_jpeg)
{

    MEMCPY(&p_jpeg->hufftable[0], &jpeg_std_luma, sizeof(jpeg_std_luma));
    MEMCPY(&p_jpeg->hufftable[1], &jpeg_std_chroma, sizeof(jpeg_std_chroma));

    return;
}

/* Compute the derived values for a Huffman table */
static void fix_huff_tbl(int* htbl, struct derived_tbl* dtbl)
{
    int p, i, l, si;
    int lookbits, ctr;
    char huffsize[257];
    unsigned int huffcode[257];
    unsigned int code;

    dtbl->pub = htbl; /* fill in back link */

    /* Figure C.1: make table of Huffman code length for each symbol */
    /* Note that this is in code-length order. */

    p = 0;
    for (l = 1; l <= 16; l++)
    {    /* all possible code length */
        for (i = 1; i <= (int) htbl[l-1]; i++)  /* all codes per length */
            huffsize[p++] = (char) l;
    }
    huffsize[p] = 0;

    /* Figure C.2: generate the codes themselves */
    /* Note that this is in code-length order. */

    code = 0;
    si = huffsize[0];
    p = 0;
    while (huffsize[p])
    {
        while (((int) huffsize[p]) == si)
        {
            huffcode[p++] = code;
            code++;
        }
        code <<= 1;
        si++;
    }

    /* Figure F.15: generate decoding tables for bit-sequential decoding */

    p = 0;
    for (l = 1; l <= 16; l++)
    {
        if (htbl[l-1])
        {
            /* huffval[] index of 1st symbol of code length l */
            dtbl->valptr[l] = p;
            dtbl->mincode[l] = huffcode[p]; /* minimum code of length l */
            p += htbl[l-1];
            dtbl->maxcode[l] = huffcode[p-1]; /* maximum code of length l */
        }
        else
        {
            dtbl->maxcode[l] = -1;  /* -1 if no codes of this length */
        }
    }
    dtbl->maxcode[17] = 0xFFFFFL; /* ensures huff_DECODE terminates */

    /* Compute lookahead tables to speed up decoding.
    * First we set all the table entries to 0, indicating "too long";
    * then we iterate through the Huffman codes that are short enough and
    * fill in all the entries that correspond to bit sequences starting
    * with that code.
    */

    MEMSET(dtbl->look_nbits, 0, sizeof(dtbl->look_nbits));
    MEMSET(dtbl->look_skip, 0, sizeof(dtbl->look_skip));

    p = 0;
    for (l = 1; l <= HUFF_LOOKAHEAD; l++)
    {
        for (i = 1; i <= (int) htbl[l-1]; i++, p++)
        {
            int sym = htbl[16+p], run = sym >> 4, size = sym & 15;
            int skip = (l + size) |
                       ((size || run == 15 ? run + 1 : 64) << 8);

            /* l = current code's length, p = its index in huffcode[] &
             * huffval[]. Generate left-justified code followed by all possible
             * bit sequences
             */
            lookbits = huffcode[p] << (HUFF_LOOKAHEAD-l);
            for (ctr = 1 << (HUFF_LOOKAHEAD-l); ctr > 0; ctr--)
            {
                dtbl->look_nbits[lookbits] = l;
                dtbl->look_sym[lookbits] = sym;
                dtbl->look_skip[lookbits] = skip;
                lookbits++;
            }
        }
    }
}


/* zag[i] is the natural-order position of the i'th element of zigzag order. */
static const unsigned char zag[] =
{
      0,   8,   1,   2,   9,  16,  24,  17,
     10,   3,   4,  11,  18,  25,  32,  40,
     33,  26,  19,  12,   5,   6,  13,  20,
     27,  34,  41,  48,  56,  49,  42,  35,
     28,  21,  14,   7,  15,  22,  29,  36,
     43,  50,  57,  58,  51,  44,  37,  30,
     23,  31,  38,  45,  52,  59,  60,  53,
     46,  39,  47,  54,  61,  62,  55,  63,
      0,   1,   8,  16,   9,   2,   3,  10,
     17,  24,  32,  25,  18,  11,   4,   5,
     12,  19,  26,  33,  40,  48,  41,  34,
     27,  20,  13,   6,   7,  14,  21,  28,
     35,  42,  49,  56,  57,  50,  43,  36,
     29,  22,  15,  23,  30,  37,  44,  51,
     58,  59,  52,  45,  38,  31,  39,  46,
     53,  60,  61,  54,  47,  55,  62,  63,
};

/* zig[i] is the the zig-zag order position of the i'th element of natural
 * order, reading left-to-right then top-to-bottom.
 */
static const unsigned char zig[] =
{
     0,  1,  5,  6, 14, 15, 27, 28,
     2,  4,  7, 13, 16, 26, 29, 42,
     3,  8, 12, 17, 25, 30, 41, 43,
     9, 11, 18, 24, 31, 40, 44, 53,
    10, 19, 23, 32, 39, 45, 52, 54,
    20, 22, 33, 38, 46, 51, 55, 60,
    21, 34, 37, 47, 50, 56, 59, 61,
    35, 36, 48, 49, 57, 58, 62, 63
};

/* Which of h_scale[], k_need[] and the rest a component takes: 0 for luma,
 * and for a K sampled like it; 1 for chroma. */
INLINE int comp_class(const struct jpeg *p_jpeg, int c)
{
    return c && !(c == 3
                  && p_jpeg->frameheader[3].horizontal_sampling
                     == p_jpeg->frameheader[0].horizontal_sampling
                  && p_jpeg->frameheader[3].vertical_sampling
                     == p_jpeg->frameheader[0].vertical_sampling);
}

/* Reformat some image header data so that the decoder can use it properly. */
INLINE void fix_headers(struct jpeg* p_jpeg)
{
    int h = p_jpeg->frameheader[0].horizontal_sampling;
    int v = p_jpeg->frameheader[0].vertical_sampling;
    int ncomp = p_jpeg->ncomp;
    int i, c, b;

    for (i=0; i<4; i++)
        p_jpeg->store_pos[i] = i; /* default ordering */
    if (h == 1 && v == 2)
    {   /* the second block of a component goes below the first */
        p_jpeg->store_pos[1] = 2;
        p_jpeg->store_pos[2] = 1;
    }

    p_jpeg->x_mbl = (p_jpeg->x_size + 8*h - 1) / (8*h);
    p_jpeg->x_phys = p_jpeg->x_mbl * 8*h;
    p_jpeg->y_mbl = (p_jpeg->y_size + 8*v - 1) / (8*v);
    p_jpeg->y_phys = p_jpeg->y_mbl * 8*v;

    /* Blocks in MCU order: each component's blocks in turn, H x V of them.
       Chroma is either 1x1 or sampled like luma (checked in SOF), so an MCU
       holds at most 6 blocks, and 10 with a K sampled like luma. */
    b = 0;
    for (c = 0; c < ncomp; c++)
    {
        int n = p_jpeg->frameheader[c].horizontal_sampling
              * p_jpeg->frameheader[c].vertical_sampling;
        for (i = 0; i < n; i++, b++)
        {
            p_jpeg->mcu_membership[b] = c;
            p_jpeg->mcu_pos[b] = i;
        }
    }
    p_jpeg->blocks = b;
}

INLINE void fix_huff_tables(struct jpeg *p_jpeg)
{
    int i;

    for (i = 0; i < HUFF_TBLS; i++)
    {
        fix_huff_tbl(p_jpeg->hufftable[i].huffmancodes_dc,
            &p_jpeg->dc_derived_tbls[i]);
        fix_huff_tbl(p_jpeg->hufftable[i].huffmancodes_ac,
            &p_jpeg->ac_derived_tbls[i]);
    }
}

/* Because some of the IDCT routines never multiply by any constants, and
 * therefore do not produce shifted output, we add the shift into the
 * quantization table when one of these IDCT routines is used, rather than
 * have the IDCT shift each value it processes.
 */
/* Pre-scale the quantization tables for the IDCT. Luma and chroma can use
 * different IDCT scales, so a table that both select is copied to a slot no
 * component selects before scaling; each component's quanttable_select is
 * rewritten to the slot it should use. There are 4 slots and at most 4
 * components: when component c needs a copy, at most c slots are in use and
 * 3 - c more are wanted by the components after it, so one is free. */
INLINE void fix_quant_tables(struct jpeg *p_jpeg)
{
    int want[4] = { -1, -1, -1, -1 }; /* scale shift wanted for each slot */
    int orig[4] = { 0, 1, 2, 3 }; /* table each slot holds */
    int c, c2, f, j;

    const int nc = p_jpeg->ncomp;

    for (c = 0; c < nc; c++)
    {
        int t = p_jpeg->frameheader[c].quanttable_select;
        int shift = idct_tbl[p_jpeg->v_scale[comp_class(p_jpeg, c)]].scale;

        for (f = 0; f < 4; f++) /* a slot already holding t at this scale? */
            if (orig[f] == t && want[f] == shift)
                break;
        if (f == 4 && want[t] < 0)
            f = t; /* first use of t */
        if (f == 4)
        {   /* t is in use at another scale: copy it to a free slot that no
               later component still needs */
            for (f = 0; f < 4; f++)
            {
                if (want[f] >= 0)
                    continue;
                for (c2 = c + 1; c2 < nc; c2++)
                    if (p_jpeg->frameheader[c2].quanttable_select == f)
                        break;
                if (c2 == nc)
                    break;
            }
            MEMCPY(p_jpeg->quanttable[f], p_jpeg->quanttable[t],
                sizeof(p_jpeg->quanttable[f]));
            orig[f] = t;
        }
        want[f] = shift;
        p_jpeg->frameheader[c].quanttable_select = f;
    }

    for (f = 0; f < 4; f++)
    {
        if (want[f] > 0)
        {
            for (j = 0; j < 64; j++)
                p_jpeg->quanttable[f][j] <<= want[f];
        }
    }
}

/*
* These functions/macros provide the in-line portion of bit fetching.
* Use check_bit_buffer to ensure there are N bits in get_buffer
* before using get_bits, peek_bits, or drop_bits.
*  check_bit_buffer(state,n,action);
*    Ensure there are N bits in get_buffer; if suspend, take action.
*  val = get_bits(n);
*    Fetch next N bits.
*  val = peek_bits(n);
*    Fetch next N bits without removing them from the buffer.
*  drop_bits(n);
*    Discard next N bits.
* The value N should be a simple variable, not an expression, because it
* is evaluated multiple times.
*/

static unsigned int fill_byte_slow(struct jpeg* p_jpeg)
{
    unsigned int byte = d_getc(p_jpeg, 0), marker;

    if (byte == 0xFF) /* stuffing, or a marker */
    {
        do
            marker = d_getc(p_jpeg, 0);
        while (marker == 0xFF);
        if (marker)
        {
            p_jpeg->marker_val = marker;
            byte = 0;
        }
    }
    return byte;
}

/* Fill the bit buffer to at least 25 bits, a byte at a time. A marker stops
 * it: from there it supplies zero bits until search_restart() takes the
 * marker, as it does past the end of the data. */
static void fill_bit_buffer(struct jpeg* p_jpeg)
{
    unsigned long bitbuf = p_jpeg->bitbuf;
    int bits = p_jpeg->bitbuf_bits;

    while (bits <= 24)
    {
        unsigned int byte = 0;

        if (!p_jpeg->marker_val)
        {
            if (LIKELY(p_jpeg->buf_left > 0) &&
                (byte = p_jpeg->buf[p_jpeg->buf_index]) != 0xFF)
            {
                p_jpeg->buf_index++;
                p_jpeg->buf_left--;
            }
            else
                byte = fill_byte_slow(p_jpeg);
        }
        bitbuf = (bitbuf << 8) | byte;
        bits += 8;
    }
    p_jpeg->bitbuf = bitbuf;
    p_jpeg->bitbuf_bits = bits;
}

INLINE void check_bit_buffer(struct jpeg *p_jpeg, int nbits)
{
    if (nbits > p_jpeg->bitbuf_bits)
        fill_bit_buffer(p_jpeg);
}

INLINE int get_bits(struct jpeg *p_jpeg, int nbits)
{
#ifdef JPEG_BS_DEBUG
    if (nbits > p_jpeg->bitbuf_bits)
        DEBUGF("bitbuffer underrun\n");
    int mask = BIT_N(p_jpeg->bitbuf_bits - 1);
    int i;
    DEBUGF("get %d bits: ", nbits);
    for (i = 0; i < nbits; i++)
        DEBUGF("%d",!!(p_jpeg->bitbuf & (mask >>= 1)));
    DEBUGF("\n");
#endif
    return ((int) (p_jpeg->bitbuf >> (p_jpeg->bitbuf_bits -= nbits))) &
        (BIT_N(nbits)-1);
}

INLINE int peek_bits(struct jpeg *p_jpeg, int nbits)
{
#ifdef JPEG_BS_DEBUG
    int mask = BIT_N(p_jpeg->bitbuf_bits - 1);
    int i;
    DEBUGF("peek %d bits: ", nbits);
    for (i = 0; i < nbits; i++)
        DEBUGF("%d",!!(p_jpeg->bitbuf & (mask >>= 1)));
    DEBUGF("\n");
#endif
    return ((int) (p_jpeg->bitbuf >> (p_jpeg->bitbuf_bits - nbits))) &
        (BIT_N(nbits)-1);
}

INLINE void drop_bits(struct jpeg *p_jpeg, int nbits)
{
#ifdef JPEG_BS_DEBUG
    int mask = BIT_N(p_jpeg->bitbuf_bits - 1);
    int i;
    DEBUGF("drop %d bits: ", nbits);
    for (i = 0; i < nbits; i++)
        DEBUGF("%d",!!(p_jpeg->bitbuf & (mask >>= 1)));
    DEBUGF("\n");
#endif
    p_jpeg->bitbuf_bits -= nbits;
}

/* re-synchronize to entropy data (skip restart marker) */
static void search_restart(struct jpeg *p_jpeg)
{
    int marker = p_jpeg->marker_val;

    p_jpeg->marker_val = 0;
    p_jpeg->bitbuf_bits = 0;
    if ((marker & ~7) == 0xD0)
        return;
    unsigned char byte;
    while ((byte = d_getc(p_jpeg, 0xFF)))
    {
        if (byte == 0xff)
        {
            byte = d_getc(p_jpeg, 0xD0);
            if ((byte & ~7) == 0xD0)
            {
                return;
            }
            else
                jpeg_putc(p_jpeg);
        }
    }
}

/* Figure F.12: extend sign bit. */
/* This saves some code and data size, benchmarks about the same on RAM */
#define HUFF_EXTEND(x,s) \
({ \
    int x__ = x; \
    int s__ = s; \
    x__ & BIT_N(s__- 1) ? x__ : x__ + (-1 << s__) + 1; \
})

/* A code longer than HUFF_LOOKAHEAD bits; an invalid one decodes as a zero.
 * Leaves at least 25 bits in the buffer. */
static int huff_decode_slow(struct jpeg *p_jpeg, const struct derived_tbl *tbl)
{
    int nb = HUFF_LOOKAHEAD + 1, s = 0;
    long code;

    check_bit_buffer(p_jpeg, nb);
    code = get_bits(p_jpeg, nb);
    while (code > tbl->maxcode[nb])
    {
        code <<= 1;
        check_bit_buffer(p_jpeg, 1);
        code |= get_bits(p_jpeg, 1);
        nb++;
    }
    if (nb <= 16 && code >= tbl->mincode[nb])
        s = tbl->pub[16 + tbl->valptr[nb] + (int)(code - tbl->mincode[nb])];
    check_bit_buffer(p_jpeg, 25);
    return s;
}

/* Decode a single value */
#define huff_decode_ac(p_jpeg, tbl, s) \
{ \
    int nb, look; \
\
    check_bit_buffer((p_jpeg), HUFF_LOOKAHEAD); \
    look = peek_bits((p_jpeg), HUFF_LOOKAHEAD); \
    if ((nb = (tbl)->look_nbits[look]) != 0) \
    { \
        drop_bits((p_jpeg), nb); \
        s = (tbl)->look_sym[look]; \
    } \
    else \
        s = huff_decode_slow((p_jpeg), (tbl)); \
}

#define huff_decode_dc(p_jpeg, tbl, s, r) \
{ \
    huff_decode_ac(p_jpeg, tbl, s); \
    check_bit_buffer((p_jpeg), s); \
    r = get_bits((p_jpeg), s); \
}

/* The same over a copy of the bit buffer in two locals, `bitbuf` and
 * `bits`, for a block's whole decode. After BITS_FILL at least 25 bits are
 * in hand: a code of up to HUFF_LOOKAHEAD bits and its magnitude bits. */
#define BITS_OUT() \
    (p_jpeg->bitbuf = bitbuf, p_jpeg->bitbuf_bits = bits)
#define BITS_IN() \
    (bitbuf = p_jpeg->bitbuf, bits = p_jpeg->bitbuf_bits)
#define BITS_FILL() \
do { \
    while (bits <= 24) \
    { \
        unsigned int byte_; \
        if (LIKELY(p_jpeg->buf_left > 0) && !p_jpeg->marker_val && \
            (byte_ = p_jpeg->buf[p_jpeg->buf_index]) != 0xFF) \
        { \
            p_jpeg->buf_index++; \
            p_jpeg->buf_left--; \
            bitbuf = (bitbuf << 8) | byte_; \
            bits += 8; \
        } \
        else \
        { \
            BITS_OUT(); \
            fill_bit_buffer(p_jpeg); \
            BITS_IN(); \
        } \
    } \
} while (0)
#define BITS_PEEK(n) ((int)(bitbuf >> (bits - (n))) & (BIT_N(n) - 1))
#define BITS_HUFF(tbl, s) \
do { \
    int look_ = BITS_PEEK(HUFF_LOOKAHEAD); \
    int nb_ = (tbl)->look_nbits[look_]; \
    if (LIKELY(nb_)) \
    { \
        bits -= nb_; \
        s = (tbl)->look_sym[look_]; \
    } \
    else \
    { \
        BITS_OUT(); \
        s = huff_decode_slow(p_jpeg, (tbl)); \
        BITS_IN(); \
    } \
} while (0)

/* The file offset of the next byte jpeg_getc() returns, and moving it. Exact
 * only for the plain read_buf(): the unsync and base64 readers hand out
 * fewer bytes than they read, which is why a progressive image is refused
 * through them. */
static long jpeg_tell(struct jpeg *p_jpeg)
{
    return lseek(p_jpeg->fd, 0, SEEK_CUR) - p_jpeg->buf_left;
}

static bool jpeg_seek(struct jpeg *p_jpeg, long pos)
{
    if (lseek(p_jpeg->fd, pos, SEEK_SET) != pos)
        return false;
    p_jpeg->len = p_jpeg->prog.end_pos - pos;
    p_jpeg->buf_left = 0;
    return true;
}

/* Skip a scan's entropy-coded data, leaving the marker after it to be read
 * next. 1 at a marker, 0 at the end of the data, -1 on a failed seek. */
static int prog_skip_scan(struct jpeg *p_jpeg)
{
    unsigned char *c;

    while (true)
    {
        unsigned char *at, *ff;
        int n;

        if (p_jpeg->buf_left < 1)
        {
            fill_buf(p_jpeg);
            if (p_jpeg->buf_left < 1)
                return 0;
        }
        /* memchr() looks a word at a time */
        at = p_jpeg->buf + p_jpeg->buf_index;
        ff = memchr(at, 0xFF, p_jpeg->buf_left);
        n = ff ? ff - at + 1 : p_jpeg->buf_left;
        p_jpeg->buf_index += n;
        p_jpeg->buf_left -= n;
        if (!ff)
            continue;
        do
        {
            if (!(c = jpeg_getc(p_jpeg)))
                return 0;
        } while (*c == 0xFF);
        if (*c == 0 || (*c & ~7) == 0xD0)
            continue;               /* stuffed byte or restart marker */
        if (p_jpeg->buf_index >= 2)
        {
            jpeg_putc(p_jpeg);
            jpeg_putc(p_jpeg);
            return 1;
        }
        return jpeg_seek(p_jpeg, jpeg_tell(p_jpeg) - 2) ? 1 : -1;
    }
}

/* Index every scan, starting from the one process_markers() has just read
 * the header of. The records sit just below `top`, and the Huffman tables
 * each scan decodes with are copied below them -- once per definition, since
 * an optimised progressive image redefines them for nearly every scan.
 * Returns the bytes used, or -1. A truncated file ends the index where it
 * ends; the scans it has are decoded. */
static int prog_index(struct jpeg *p_jpeg, char *top, char *floor)
{
    struct prog *pr = &p_jpeg->prog;
    const unsigned char *cur_dc[HUFF_TBLS] = { NULL };
    const unsigned char *cur_ac[HUFF_TBLS] = { NULL };
    uint64_t want[4], done[4] = { 0, 0, 0, 0 };
    int seen_gen = -1;
    unsigned char *tbl;
    int i, j;

    pr->scans = (struct prog_scan *)
        ((uintptr_t)(top - PROG_MAX_SCANS * sizeof(struct prog_scan))
         & ~(sizeof(long) - 1));
    tbl = (unsigned char *)pr->scans;
    if (tbl < (unsigned char *)floor)
        return -1;
    pr->end_pos = lseek(p_jpeg->fd, 0, SEEK_CUR) + p_jpeg->len;
    pr->nscans = 0;
    memset(pr->refines, 0, sizeof(pr->refines));
    for (i = 0; i < 4; i++)
    {
        int kn = p_jpeg->k_need[!!i];
        want[i] = kn == 64 ? ~(uint64_t)0 : ((uint64_t)1 << kn) - 1;
    }

    while (true)
    {
        struct prog_scan *sc;
        uint64_t band;
        int status;

        if (pr->nscans == PROG_MAX_SCANS)
            return -1;
        sc = &pr->scans[pr->nscans++];
        memset(sc, 0, sizeof(*sc));
        if (seen_gen != p_jpeg->dht_gen)
        {
            memset(cur_dc, 0, sizeof(cur_dc));
            memset(cur_ac, 0, sizeof(cur_ac));
            seen_gen = p_jpeg->dht_gen;
        }

        sc->comps = p_jpeg->scan_comps;
        sc->ss = p_jpeg->scan_ss;
        sc->se = p_jpeg->scan_se;
        sc->ah = p_jpeg->scan_ah;
        sc->al = p_jpeg->scan_al;
        for (i = 0; i < sc->comps; i++)
        {
            int dc = p_jpeg->scanheader[i].DC_select;
            int ac = p_jpeg->scanheader[i].AC_select;

            for (j = 0; j < p_jpeg->ncomp; j++)
                if (p_jpeg->frameheader[j].ID == p_jpeg->scanheader[i].ID)
                    break;
            if (j == p_jpeg->ncomp)
                return -1;
            sc->comp[i] = j;
            sc->dc_sel[i] = dc;
            sc->ac_sel[i] = ac;
            if (sc->ss == 0 && sc->ah == 0 && !cur_dc[dc])
            {
                tbl -= DC_LEN;
                if (tbl < (unsigned char *)floor)
                    return -1;
                for (j = 0; j < DC_LEN; j++)
                    tbl[j] = p_jpeg->hufftable[dc].huffmancodes_dc[j];
                cur_dc[dc] = tbl;
            }
            else if (sc->ss && !cur_ac[ac])
            {
                tbl -= AC_LEN;
                if (tbl < (unsigned char *)floor)
                    return -1;
                for (j = 0; j < AC_LEN; j++)
                    tbl[j] = p_jpeg->hufftable[ac].huffmancodes_ac[j];
                cur_ac[ac] = tbl;
            }
            if (sc->ss && sc->ah)
                pr->refines[sc->comp[i]] = true;
        }
        memcpy(sc->dc_tbl, cur_dc, sizeof(cur_dc));
        memcpy(sc->ac_tbl, cur_ac, sizeof(cur_ac));
        sc->restart_interval = p_jpeg->restart_interval;
        sc->restart = p_jpeg->restart_interval;
        sc->pos = jpeg_tell(p_jpeg);

        /* A coefficient's last bits come in a scan with Al = 0, and nothing
         * after that scan can change it: once every coefficient the scale
         * keeps has had its last bits, no further scan is needed or read.
         * A smaller scale chosen after indexing keeps fewer. */
        band = (((uint64_t)2 << sc->se) - 1) & ~(((uint64_t)1 << sc->ss) - 1);
        if (sc->al == 0)
            for (i = 0; i < sc->comps; i++)
                done[sc->comp[i]] |= band;
        for (i = 0; i < p_jpeg->ncomp; i++)
            if ((done[i] & want[i]) != want[i])
                break;
        if (i == p_jpeg->ncomp)
            break;

        i = prog_skip_scan(p_jpeg);
        if (i < 0)
            return -1;
        if (i == 0)
            break;
        status = process_markers(p_jpeg);
        if (status < 0 || !(status & SOS))
            break;
    }
    return top - (char *)tbl;
}

/* What the progressive path decodes: chroma at one block an MCU, under any
 * luma sampling fix_headers() knows, through the one reader it can seek. */
static bool prog_supported(struct jpeg *p_jpeg)
{
    int c;

    if (p_jpeg->read_buf != read_buf)
        return false;
    for (c = 1; c < p_jpeg->ncomp; c++)
        if (p_jpeg->frameheader[c].horizontal_sampling != 1
            || p_jpeg->frameheader[c].vertical_sampling != 1)
            return false;
    return true;
}

/* Size the coefficient stripe for the scale now set, and lay it out at `buf`
 * when there is one. Returns the bytes it takes. */
static size_t prog_setup(struct jpeg *p_jpeg, char *buf)
{
    struct prog *pr = &p_jpeg->prog;
    int h0 = p_jpeg->frameheader[0].horizontal_sampling;
    int v0 = p_jpeg->frameheader[0].vertical_sampling;
    int blocks[4];
    size_t bytes = 0;
    int c;

    for (c = 0; c < p_jpeg->ncomp; c++)
    {
        int hs = c ? 1 : h0, vs = c ? 1 : v0;
        int kn = p_jpeg->k_need[!!c];

        pr->nstore[c] = kn;
        pr->stripe_w[c] = p_jpeg->x_mbl * hs;
        pr->bw[c] = ((p_jpeg->x_size * hs + h0 - 1) / h0 + 7) / 8;
        pr->bh[c] = ((p_jpeg->y_size * vs + v0 - 1) / v0 + 7) / 8;
        blocks[c] = pr->stripe_w[c] * vs;
        bytes += blocks[c] * pr->nstore[c] * sizeof(int16_t);
        if (pr->refines[c] && pr->nstore[c] < 64)
            bytes += blocks[c] * 2 * sizeof(uint32_t);
    }
    pr->stripe_bytes = bytes;
    if (buf)
    {
        char *p = (char *)(((uintptr_t)buf + 3) & ~3);

        pr->stripe = p;
        for (c = 0; c < p_jpeg->ncomp; c++)
        {
            pr->nz[c] = NULL;
            if (pr->refines[c] && pr->nstore[c] < 64)
            {
                pr->nz[c] = (uint32_t *)p;
                p += blocks[c] * 2 * sizeof(uint32_t);
            }
        }
        for (c = 0; c < p_jpeg->ncomp; c++)
        {
            pr->coef[c] = (int16_t *)p;
            p += blocks[c] * pr->nstore[c] * sizeof(int16_t);
        }
    }
    return bytes + 3;
}

/* Mark the scans worth decoding at this scale, working back from the last.
 * A scan is needed if it carries a coefficient that is kept, or whose
 * history a later needed refinement scan reads: refining a band means
 * knowing which of its coefficients are already non-zero, kept or not. */
static void prog_plan(struct jpeg *p_jpeg)
{
    struct prog *pr = &p_jpeg->prog;
    uint64_t want[4];
    int c, i, j;

    for (c = 0; c < 4; c++)
    {
        int kn = p_jpeg->k_need[!!c];
        want[c] = kn == 64 ? ~(uint64_t)0 : ((uint64_t)1 << kn) - 1;
    }
    for (i = pr->nscans - 1; i >= 0; i--)
    {
        struct prog_scan *sc = &pr->scans[i];
        uint64_t band = (((uint64_t)2 << sc->se) - 1)
                        & ~(((uint64_t)1 << sc->ss) - 1);

        long end = i + 1 < pr->nscans ? sc[1].pos : pr->end_pos;

        sc->needed = false;
        for (j = 0; j < sc->comps; j++)
            if (want[sc->comp[j]] & band)
                sc->needed = true;
        if (sc->needed && sc->ss && sc->ah)
            want[sc->comp[0]] |= band;
        /* A scan is resumed for every row, so a refill much larger than a
         * row's share of it is read again by the next row's resume. */
        sc->read_size = MIN((long)JPEG_READ_BUF_SIZE,
                            MAX(end - sc->pos, 0) / p_jpeg->y_mbl + 512);
    }
}

static void prog_resume(struct jpeg *p_jpeg, struct prog_scan *sc)
{
    struct prog *pr = &p_jpeg->prog;
    int i, j;

    if (jpeg_tell(p_jpeg) != sc->pos && !jpeg_seek(p_jpeg, sc->pos))
        p_jpeg->len = 0;    /* read zeros rather than another scan's data */
    p_jpeg->read_size = sc->read_size;
    p_jpeg->bitbuf = sc->bitbuf;
    p_jpeg->bitbuf_bits = sc->bitbuf_bits;
    p_jpeg->marker_val = sc->marker_val;
    memcpy(p_jpeg->last_dc_val, sc->last_dc_val, sizeof(sc->last_dc_val));
    pr->eobrun = sc->eobrun;
    pr->restart = sc->restart;

    for (i = 0; i < sc->comps; i++)
    {
        int dc = sc->dc_sel[i], ac = sc->ac_sel[i];

        if (sc->ss == 0 && sc->ah == 0 && pr->loaded_dc[dc] != sc->dc_tbl[dc])
        {
            for (j = 0; j < DC_LEN; j++)
                p_jpeg->hufftable[dc].huffmancodes_dc[j] = sc->dc_tbl[dc][j];
            fix_huff_tbl(p_jpeg->hufftable[dc].huffmancodes_dc,
                         &p_jpeg->dc_derived_tbls[dc]);
            pr->loaded_dc[dc] = sc->dc_tbl[dc];
        }
        else if (sc->ss && pr->loaded_ac[ac] != sc->ac_tbl[ac])
        {
            for (j = 0; j < AC_LEN; j++)
                p_jpeg->hufftable[ac].huffmancodes_ac[j] = sc->ac_tbl[ac][j];
            fix_huff_tbl(p_jpeg->hufftable[ac].huffmancodes_ac,
                         &p_jpeg->ac_derived_tbls[ac]);
            pr->loaded_ac[ac] = sc->ac_tbl[ac];
        }
    }
}

static void prog_suspend(struct jpeg *p_jpeg, struct prog_scan *sc)
{
    sc->pos = jpeg_tell(p_jpeg);
    sc->bitbuf = p_jpeg->bitbuf;
    sc->bitbuf_bits = p_jpeg->bitbuf_bits;
    sc->marker_val = p_jpeg->marker_val;
    memcpy(sc->last_dc_val, p_jpeg->last_dc_val, sizeof(sc->last_dc_val));
    sc->eobrun = p_jpeg->prog.eobrun;
    sc->restart = p_jpeg->prog.restart;
}

/* Taken before each MCU, so the scan's last one never goes looking for a
 * restart marker that is not there. */
static void prog_restart(struct jpeg *p_jpeg, struct prog_scan *sc)
{
    struct prog *pr = &p_jpeg->prog;

    if (!sc->restart_interval)
        return;
    if (pr->restart == 0)
    {
        search_restart(p_jpeg);
        memset(p_jpeg->last_dc_val, 0, sizeof(p_jpeg->last_dc_val));
        pr->eobrun = 0;
        pr->restart = sc->restart_interval;
    }
    pr->restart--;
}

INLINE bool prog_nonzero(const int16_t *coef, const uint32_t *nz, int n, int k)
{
    if (k < n)
        return coef[k] != 0;
    return nz && ((nz[k >> 5] >> (k & 31)) & 1);
}

/* Read a refinement scan's correction bit for a non-zero coefficient, over
 * the bit buffer's locals. */
#define PROG_CORRECT(k) do {     BITS_FILL();     if (BITS_PEEK(1) && (k) < n && !(coef[k] & p1))         coef[k] += coef[k] >= 0 ? p1 : -p1;     bits--; } while (0)

INLINE int popcount32(uint32_t w)
{
    w = w - ((w >> 1) & 0x55555555);
    w = (w & 0x33333333) + ((w >> 2) & 0x33333333);
    w = (w + (w >> 4)) & 0x0f0f0f0f;
    return (w * 0x01010101) >> 24;
}

/* The correction bits of coefficients k to se, all at or past the stored
 * ones: one for each that is already non-zero. */
static int prog_corrections(const uint32_t *nz, int k, int se)
{
    int count = 0, w;

    for (w = k >> 5; w <= se >> 5; w++)
    {
        uint32_t set = nz[w];

        if (w == k >> 5)
            set &= ~0u << (k & 31);
        if (w == se >> 5 && (se & 31) != 31)
            set &= (2u << (se & 31)) - 1;
        count += popcount32(set);
    }
    return count;
}

/* Decode one block of a DC scan into stripe block `b` of the scan's i'th
 * component: Annex G.1.2, in the shape of IJG's jdphuff.c. The bit buffer
 * is the caller's locals, and stays in registers once this is inlined. */
static FORCE_INLINE void prog_decode_dc(struct jpeg *p_jpeg,
                                        struct prog_scan *sc, int i, int b,
                                        unsigned long *bitbufp, int *bitsp)
{
    struct prog *pr = &p_jpeg->prog;
    int c = sc->comp[i];
    int16_t *coef = pr->coef[c] + b * pr->nstore[c];
    unsigned long bitbuf = *bitbufp;
    int bits = *bitsp;
    int r, s;

    BITS_FILL();
    if (sc->ah == 0)
    {
        BITS_HUFF(&p_jpeg->dc_derived_tbls[sc->dc_sel[i]], s);
        s &= 15;
        r = BITS_PEEK(s);
        bits -= s;
        if (s)
            p_jpeg->last_dc_val[c] += HUFF_EXTEND(r, s);
        coef[0] = p_jpeg->last_dc_val[c] * (1 << sc->al);
    }
    else
    {
        if (BITS_PEEK(1))
            coef[0] |= 1 << sc->al;
        bits--;
    }
    *bitbufp = bitbuf;
    *bitsp = bits;
}

/* The same for an AC scan: a band of one component's coefficients. It
 * takes the bit buffer from the struct and puts it back. */
static void prog_decode_block(struct jpeg *p_jpeg, struct prog_scan *sc,
                              int i, int b)
{
    struct prog *pr = &p_jpeg->prog;
    int c = sc->comp[i];
    int n = pr->nstore[c];
    int16_t *coef = pr->coef[c] + b * n;
    uint32_t *nz = pr->nz[c] ? pr->nz[c] + 2 * b : NULL;
    struct derived_tbl *actbl = &p_jpeg->ac_derived_tbls[sc->ac_sel[i]];
    unsigned long bitbuf = p_jpeg->bitbuf;
    int bits = p_jpeg->bitbuf_bits;
    int k, r, s, p1;

    if (sc->ah == 0)
    {
        if (pr->eobrun)
        {
            pr->eobrun--;
            return;
        }
        for (k = sc->ss; k <= sc->se; k++)
        {
            BITS_FILL();
            BITS_HUFF(actbl, s);
            r = s >> 4;
            s &= 15;
            if (s)
            {
                k += r;
                r = BITS_PEEK(s);
                bits -= s;
                if (k > sc->se)
                    break;
                if (k < n)
                    coef[k] = HUFF_EXTEND(r, s) * (1 << sc->al);
                else if (nz)
                    nz[k >> 5] |= 1u << (k & 31);
            }
            else if (r == 15)
                k += 15;
            else
            {
                pr->eobrun = (1 << r) - 1 + BITS_PEEK(r);
                bits -= r;
                break;
            }
        }
        BITS_OUT();
        return;
    }

    /* Refinement: a newly non-zero coefficient lands after `r` coefficients
     * that are still zero, and every already non-zero one passed on the way
     * takes a correction bit. */
    p1 = 1 << sc->al;
    k = sc->ss;
    if (!pr->eobrun)
    {
        for (; k <= sc->se; k++)
        {
            BITS_FILL();
            BITS_HUFF(actbl, s);
            r = s >> 4;
            s &= 15;
            if (s)
            {
                s = BITS_PEEK(1) ? p1 : -p1;
                bits--;
            }
            else if (r != 15)
            {
                pr->eobrun = (1 << r) + BITS_PEEK(r);
                bits -= r;
                break;
            }
            do
            {
                if (prog_nonzero(coef, nz, n, k))
                    PROG_CORRECT(k);
                else if (--r < 0)
                    break;
                k++;
            } while (k <= sc->se);
            if (s && k <= sc->se)
            {
                if (k < n)
                    coef[k] = s;
                else if (nz)
                    nz[k >> 5] |= 1u << (k & 31);
            }
        }
    }
    if (pr->eobrun)
    {
        for (; k <= sc->se && k < n; k++)
            if (coef[k])
                PROG_CORRECT(k);
        if (nz && k <= sc->se)
        {
            int count = prog_corrections(nz, k, sc->se);

            while (count > 0)
            {
                int c = MIN(count, 16);

                BITS_FILL();
                bits -= c;
                count -= c;
            }
        }
        pr->eobrun--;
    }
    BITS_OUT();
}

/* The calls in prog_scan_row() that read the bit buffer in the struct. */
#define PROG_RESTART() do {     if (sc->restart_interval)     {         BITS_OUT();         prog_restart(p_jpeg, sc);         BITS_IN();     } } while (0)
#define PROG_DECODE_AC(i, b) do {     BITS_OUT();     prog_decode_block(p_jpeg, sc, (i), (b));     BITS_IN(); } while (0)

/* Decode the stripe's MCU row from one scan. An interleaved scan codes
 * whole MCUs, padding blocks included; a single-component one codes only
 * the component's own blocks, row by row. */
static void prog_scan_row(struct jpeg *p_jpeg, struct prog_scan *sc)
{
    struct prog *pr = &p_jpeg->prog;
    int h0 = p_jpeg->frameheader[0].horizontal_sampling;
    int v0 = p_jpeg->frameheader[0].vertical_sampling;
    unsigned long bitbuf;
    int bits;
    int i, x, v, h;

    prog_resume(p_jpeg, sc);
    BITS_IN();
    if (sc->comps > 1)
    {
        for (x = 0; x < p_jpeg->x_mbl; x++)
        {
            PROG_RESTART();
            for (i = 0; i < sc->comps; i++)
            {
                int c = sc->comp[i];
                int hs = c ? 1 : h0, vs = c ? 1 : v0;

                for (v = 0; v < vs; v++)
                    for (h = 0; h < hs; h++)
                    {
                        int b = v * pr->stripe_w[c] + x * hs + h;

                        if (sc->ss == 0)
                            prog_decode_dc(p_jpeg, sc, i, b, &bitbuf, &bits);
                        else
                            PROG_DECODE_AC(i, b);
                    }
            }
        }
    }
    else
    {
        int c = sc->comp[0];
        int vs = c ? 1 : v0;
        int rows = MIN(vs, pr->bh[c] - pr->row * vs);

        for (v = 0; v < rows; v++)
            for (x = 0; x < pr->bw[c]; x++)
            {
                int b = v * pr->stripe_w[c] + x;

                PROG_RESTART();
                if (sc->ss == 0)
                    prog_decode_dc(p_jpeg, sc, 0, b, &bitbuf, &bits);
                else
                    PROG_DECODE_AC(0, b);
            }
    }
    BITS_OUT();
    prog_suspend(p_jpeg, sc);
}

/* more than the bit buffer's few bytes of a whole file's last row */
#define JPEG_PAST_END_SLACK 16

static void prog_decode_row(struct jpeg *p_jpeg)
{
    struct prog *pr = &p_jpeg->prog;
    int i;

    memset(pr->stripe, 0, pr->stripe_bytes);
    pr->spent = true;
    for (i = 0; i < pr->nscans; i++)
    {
        struct prog_scan *sc = &pr->scans[i];
        int past_end = p_jpeg->past_end;

        if (!sc->needed)
            continue;
        prog_scan_row(p_jpeg, sc);
        /* A scan cut short is dropped from the rows after, which keep what
         * the scans before it decode */
        sc->past_end += p_jpeg->past_end - past_end;
        if (sc->past_end > JPEG_PAST_END_SLACK)
            sc->needed = false;
        else
            pr->spent = false;
        yield();
    }
    pr->row++;
}

/* What one block of an MCU needs, the same for every MCU in the image. */
struct block_plan
{
    const struct derived_tbl *dc, *ac;
    const int16_t *qt;
    const unsigned char *order;     /* zig-zag to the IDCT's layout */
    int *last_dc;
    void (*v_idct)(int16_t *ws, int16_t *end);
    void (*h_idct)(int16_t *ws, unsigned char *out, int16_t *end, int rowstep);
    int16_t *v_end, *h_ws, *h_end;  /* into the block being decoded */
    int out_offs;                   /* bytes into the MCU's output */
    int k_need;
    int zero_bytes;
    const int16_t *coef;            /* progressive: MCU 0's block in the */
    int coef_step;                  /* stripe, and the step to the next */
};

static void plan_blocks(struct jpeg *p_jpeg, struct block_plan *plan,
                        int16_t *block, const int *store_offs)
{
    int blkn;

    for (blkn = 0; blkn < p_jpeg->blocks; blkn++)
    {
        struct block_plan *bp = &plan[blkn];
        int ci = p_jpeg->mcu_membership[blkn]; /* component index */
        int cl = comp_class(p_jpeg, ci);
        int hs = p_jpeg->h_scale[cl], vs = p_jpeg->v_scale[cl];
        int idct_cols = BIT_N(MIN(hs, 3));
        int idct_rows = BIT_N(vs);

        bool transpose = vs > 2;

        bp->dc = &p_jpeg->dc_derived_tbls[p_jpeg->scanheader[ci].DC_select];
        bp->ac = &p_jpeg->ac_derived_tbls[p_jpeg->scanheader[ci].AC_select];
        bp->qt = p_jpeg->quanttable[p_jpeg->frameheader[ci].quanttable_select];
        bp->order = transpose ? zag : zag + 64;
        bp->last_dc = &p_jpeg->last_dc_val[ci];
        bp->k_need = p_jpeg->k_need[cl];
        bp->zero_bytes = p_jpeg->zero_need[cl] * sizeof(int);
        bp->v_idct = idct_tbl[vs].v_idct;
        bp->v_end = transpose ? block + 8 * idct_cols : block + idct_cols;
        bp->h_idct = idct_tbl[hs].h_idct;
        bp->h_ws = transpose ? block + 64 : block;
        bp->h_end = bp->h_ws + idct_rows * 8;
        /* Y, Cb, Cr (or C, M, Y) go to bytes 0-2 for the conversion, and
           K to byte 3; R, G, B to their places in struct uint8_rgb */
        bp->out_offs = (p_jpeg->rgb ? 2 - ci : ci)
            + store_offs[p_jpeg->mcu_pos[blkn]];
        if (p_jpeg->progressive)
        {
            struct prog *pr = &p_jpeg->prog;
            int h0 = ci ? 1 : p_jpeg->frameheader[0].horizontal_sampling;

            bp->coef = pr->coef[ci] + pr->nstore[ci] *
                (ci ? 0 : (blkn / h0) * pr->stripe_w[0] + blkn % h0);
            bp->coef_step = h0 * pr->nstore[ci];
        }
    }
}

/* Fill the IDCT's input for one block of MCU `x` from the stripe, exactly
 * as decode_block() fills it from the bitstream. */
static void prog_fill_block(int16_t *block, const struct block_plan *bp,
                            int x)
{
    const int16_t *coef = bp->coef + x * bp->coef_step;
    const int16_t *q = bp->qt;
    int k;

    block[0] = MULTIPLY16(coef[0], q[0]);
    if (bp->zero_bytes) /* none at 1/8, and a call to skip */
        MEMSET(block + 1, 0, bp->zero_bytes);
    for (k = 1; k < bp->k_need; k++)
        if (coef[k])
            block[bp->order[k]] = MULTIPLY16(coef[k], q[k]);
}

/* Decode one baseline block into `block`, dequantised and in the IDCT's
 * order: the coefficients the scale keeps, and the rest only read past. */
static void decode_block(struct jpeg *p_jpeg, int16_t *block,
                         const struct block_plan *bp)
{
    const struct derived_tbl *dctbl = bp->dc;
    const struct derived_tbl *actbl = bp->ac;
    const int16_t *qt = bp->qt;
    const unsigned char *order = bp->order;
    int k_need = bp->k_need;
    unsigned long bitbuf = p_jpeg->bitbuf;
    int bits = p_jpeg->bitbuf_bits;
    int k, s, r;

    /* Section F.2.2.1: the DC coefficient's difference */
    BITS_FILL();
    BITS_HUFF(dctbl, s);
    s &= 15;
    r = BITS_PEEK(s);
    bits -= s;
    if (s)
        *bp->last_dc += HUFF_EXTEND(r, s);
    block[0] = MULTIPLY16(*bp->last_dc, qt[0]);
    if (bp->zero_bytes) /* none at 1/8, and a call to skip */
        MEMSET(block + 1, 0, bp->zero_bytes);

    /* Section F.2.2.2: the AC coefficients the scale keeps... */
    for (k = 1; k < k_need; k++)
    {
        BITS_FILL();
        BITS_HUFF(actbl, s);
        r = s >> 4;
        s &= 15;
        k += r;
        if (s)
        {
            if (k >= k_need)
            {
                bits -= s;
                k++;
                break;
            }
            r = BITS_PEEK(s);
            bits -= s;
            block[order[k]] = MULTIPLY16(HUFF_EXTEND(r, s), qt[k]);
        }
        else if (r != 15)
            goto done;
    }
    /* ...and the rest, by the skip table */
    while (k < 64)
    {
        int look, skip;

        BITS_FILL();
        look = BITS_PEEK(HUFF_LOOKAHEAD);
        skip = actbl->look_skip[look];
        if (LIKELY(skip))
        {
            bits -= skip & 0xff;
            k += skip >> 8;
        }
        else
        {
            BITS_OUT();
            s = huff_decode_slow(p_jpeg, actbl);
            BITS_IN();
            r = s >> 4;
            s &= 15;
            if (!s && r != 15)
                break;
            bits -= s;
            k += r + 1;
        }
    }
done:
    BITS_OUT();
}

/* A row of C, M, Y (or Y, Cb, Cr) and K as R, G, B, without a profile:
 * each ink takes its share of the light the black has left. */
static void cmyk_to_rgb(unsigned char *px, unsigned width, int kind)
{
    unsigned char *end = px + width * JPEG_PIX_SZ;

    for (; px < end; px += JPEG_PIX_SZ)
    {
        unsigned c = px[0], m = px[1], y = px[2], k = px[3];

        if (kind == JPEG_YCCK_ADOBE)
        {   /* the YCC of the inverted inks, inverted again */
            unsigned r, g, b;

            yuv_to_rgb(c, m, y, &r, &g, &b);
            c = 255 - r;
            m = 255 - g;
            y = 255 - b;
        }
        else if (kind == JPEG_CMYK)
        {
            c = 255 - c;
            m = 255 - m;
            y = 255 - y;
            k = 255 - k;
        }
        /* now 255 is no ink; x * k / 255, rounded */
        c = c * k + 128;
        m = m * k + 128;
        y = y * k + 128;
        px[2] = (c + (c >> 8)) >> 8;
        px[1] = (m + (m >> 8)) >> 8;
        px[0] = (y + (y >> 8)) >> 8;
        px[3] = 0;
    }
}

/* What is left of the data after the headers, in the read buffer and after
   it: an upper bound, as a segment skipped by a seek isn't counted off. */
static uint64_t jpeg_data_left(const struct jpeg *p_jpeg)
{
    return (uint64_t)p_jpeg->len + MAX(p_jpeg->buf_left, 0);
}

/* The blocks the scan codes, after fix_headers(): every block of every MCU
   when its components are interleaved. A scan of one component isn't
   interleaved: it codes each 8 x 8 block of the picture. */
static uint64_t jpeg_coded_blocks(const struct jpeg *p_jpeg)
{
    if (p_jpeg->mcu_membership[p_jpeg->blocks - 1] == 0)
        return (uint64_t)((p_jpeg->x_size + 7) / 8) *
               ((p_jpeg->y_size + 7) / 8);
    return (uint64_t)p_jpeg->x_mbl * p_jpeg->y_mbl * p_jpeg->blocks;
}

static struct img_part *store_row_jpeg(void *jpeg_args)
{
    struct jpeg *p_jpeg = (struct jpeg*) jpeg_args;
    int mcu_hscale = (p_jpeg->h_scale[0] +
        p_jpeg->frameheader[0].horizontal_sampling - 1);
    int mcu_vscale = (p_jpeg->v_scale[0] +
        p_jpeg->frameheader[0].vertical_sampling - 1);
    unsigned int width = p_jpeg->x_mbl << mcu_hscale;
    unsigned int b_width = width * JPEG_PIX_SZ;
    int height = BIT_N(mcu_vscale);
    int x;
    /* The data ended a row or more ago, as a damaged or hostile file's does,
       which may claim 32767 x 32767 pixels in a few bytes: the rest of the
       picture is grey, as blocks of no coefficients decode, with nothing more
       read or decoded, so that its time follows its data. A whole file is
       read at most a few bytes past its end, in its last row. A progressive
       one is grey only once every scan is spent (prog_decode_row()). */
    if (!p_jpeg->mcu_row
        && UNLIKELY(p_jpeg->progressive ? p_jpeg->prog.spent
                    : p_jpeg->past_end > JPEG_PAST_END_SLACK))
    {
        p_jpeg->out_ptr = (unsigned char *)p_jpeg->img_buf;
        memset(p_jpeg->img_buf, 128, b_width * height);
    }
    else if (!p_jpeg->mcu_row) /* Need to decode a new row of MCUs */
    {
        p_jpeg->out_ptr = (unsigned char *)p_jpeg->img_buf;
        int store_offs[4];
        unsigned mcu_width = BIT_N(mcu_hscale);
        int mcu_offset = JPEG_PIX_SZ << mcu_hscale;
        unsigned char *out = p_jpeg->out_ptr;
        store_offs[p_jpeg->store_pos[0]] = 0;
        store_offs[p_jpeg->store_pos[1]] = JPEG_PIX_SZ << p_jpeg->h_scale[0];
        store_offs[p_jpeg->store_pos[2]] = b_width << p_jpeg->v_scale[0];
        store_offs[p_jpeg->store_pos[3]] = store_offs[1] + store_offs[2];
        /* decoded DCT coefficients */
        int16_t block[IDCT_WS_SIZE] __attribute__((aligned(8)));
        struct block_plan plan[10];
        plan_blocks(p_jpeg, plan, block, store_offs);
        if (p_jpeg->progressive)
            prog_decode_row(p_jpeg);
        for (x = 0; x < p_jpeg->x_mbl; x++)
        {
            int blkn;
            for (blkn = 0; blkn < p_jpeg->blocks; blkn++)
            {
                const struct block_plan *bp = &plan[blkn];
                if (p_jpeg->progressive)
                    prog_fill_block(block, bp, x);
                else
                    decode_block(p_jpeg, block, bp);
                if (bp->v_idct)
                    bp->v_idct(block, bp->v_end);
                bp->h_idct(bp->h_ws, out + bp->out_offs, bp->h_end, b_width);
            } /* for blkn */
            /* don't starve other threads while an MCU row decodes */
            if ((x & 15) == 15)
                yield();
            unsigned int xp;
            int yp;
            unsigned char *row = out;
            if (p_jpeg->blocks == 1)
            {
                for (yp = 0; yp < height; yp++, row += b_width)
                {
                    unsigned char *px = row;
                    for (xp = 0; xp < mcu_width; xp++, px += JPEG_PIX_SZ)
                    {
                        px[1] = px[2] = px[0];
                    }
                }
            }
            out += mcu_offset;
            if (!p_jpeg->progressive && p_jpeg->restart_interval
                && --p_jpeg->restart == 0)
            {   /* if a restart marker is due: */
                p_jpeg->restart = p_jpeg->restart_interval; /* count again */
                search_restart(p_jpeg); /* align the bitstream */
                memset(p_jpeg->last_dc_val, 0,
                       sizeof(p_jpeg->last_dc_val)); /* reset decoder */
            }
        }
    } /* if !p_jpeg->mcu_row */
    p_jpeg->mcu_row = (p_jpeg->mcu_row + 1) & (height - 1);
    if (p_jpeg->cmyk)
        cmyk_to_rgb(p_jpeg->out_ptr, width, p_jpeg->cmyk);
    p_jpeg->part.len = width;
    p_jpeg->part.buf = (jpeg_pix_t *)p_jpeg->out_ptr;
    p_jpeg->out_ptr += b_width;
    return &(p_jpeg->part);
}

/******************************************************************************
 * read_jpeg_file()
 *
 * Reads a JPEG file and puts the data in rockbox format in *bitmap.
 *
 *****************************************************************************/
int clip_jpeg_file(const char* filename,
                   int offset,
                   unsigned long jpeg_size,
                   struct bitmap *bm,
                   int maxsize,
                   int format,
                   const struct custom_format *cformat)
{
    int fd, ret;
    fd = open(filename, O_RDONLY);
    JDEBUGF("read_jpeg_file: filename: %s buffer len: %d cformat: %p\n",
        filename, maxsize, cformat);
    /* Exit if file opening failed */
    if (fd < 0) {
        DEBUGF("read_jpeg_file: can't open '%s', rc: %d\n", filename, fd);
        return fd * 10 - 1;
    }
    lseek(fd, offset, SEEK_SET);
    ret = clip_jpeg_fd(fd, 0, jpeg_size, bm, maxsize, format, cformat);
    close(fd);
    return ret;
}

int read_jpeg_file(const char* filename,
                   struct bitmap *bm,
                   int maxsize,
                   int format,
                   const struct custom_format *cformat)
{
    return clip_jpeg_file(filename, 0, 0, bm, maxsize, format, cformat);
}

static int calc_scale(int in_size, int out_size)
{
    int scale = 0;
    out_size <<= 3;
    for (scale = 0; scale < 3; scale++)
    {
        if (out_size <= in_size)
            break;
        else
            in_size <<= 1;
    }
    return scale;
}

/* Derive the chroma scale and the coefficients each needs from the luma
 * scale in h_scale[0] and v_scale[0]. */
static void set_idct_scale(struct jpeg *p_jpeg)
{
    /* chroma blocks are scaled up by the luma:chroma sampling ratio */
    struct frame_component *chroma =
        &p_jpeg->frameheader[p_jpeg->ncomp > 1 ? 1 : 0];
    p_jpeg->h_scale[1] = p_jpeg->h_scale[0] +
        p_jpeg->frameheader[0].horizontal_sampling -
        chroma->horizontal_sampling;
    p_jpeg->v_scale[1] = p_jpeg->v_scale[0] +
        p_jpeg->frameheader[0].vertical_sampling -
        chroma->vertical_sampling;
    int decode_w = BIT_N(p_jpeg->h_scale[0]) - 1;
    int decode_h = BIT_N(p_jpeg->v_scale[0]) - 1;
    if (p_jpeg->v_scale[0] > 2)
        p_jpeg->zero_need[0] = (decode_w << 3) + decode_h;
    else
        p_jpeg->zero_need[0] = (decode_h << 3) + decode_w;
    p_jpeg->k_need[0] = zig[(decode_h << 3) + decode_w] + 1;
    decode_w = BIT_N(MIN(p_jpeg->h_scale[1],3)) - 1;
    decode_h = BIT_N(MIN(p_jpeg->v_scale[1],3)) - 1;
    if (p_jpeg->v_scale[1] > 2)
        p_jpeg->zero_need[1] = (decode_w << 3) + decode_h;
    else
        p_jpeg->zero_need[1] = (decode_h << 3) + decode_w;
    p_jpeg->k_need[1] = zig[(decode_h << 3) + decode_w] + 1;
}

/* One row of MCUs of decoded pixels, at the scale now set. */
static int decode_buf_bytes(struct jpeg *p_jpeg)
{
    return (((p_jpeg->x_mbl << p_jpeg->h_scale[0]) << p_jpeg->v_scale[0])
            << (p_jpeg->frameheader[0].horizontal_sampling +
                p_jpeg->frameheader[0].vertical_sampling - 2))
           * JPEG_PIX_SZ;
}

/* The refill cap of a retry: under a sector, so no read is ever a whole
 * one, and each goes through the file system's sector cache */
#define JPEG_RETRY_READ 256

int jpeg_read_retries;
int jpeg_read_retry_failures;

/* The decode. '*state' is left at its struct jpeg, which outlives it in the
 * caller's buffer, so the caller can ask whether a read failed. */
static int decode_jpeg_fd(int fd, int flags,
                          unsigned long len,
                          struct bitmap *bm,
                          int maxsize,
                          int format,
                          const struct custom_format *cformat,
                          int read_cap, struct jpeg **state)
{
    bool resize = false, dither = false;
    struct rowset rset;
    struct dim src_dim;
    int status;
    int bm_size;
    struct jpeg *p_jpeg = (struct jpeg*)bm->data;
    int tmp_size = maxsize;
    ALIGN_BUFFER(p_jpeg, tmp_size, sizeof(long));
    /* not enough memory for our struct jpeg */
    if ((size_t)tmp_size < sizeof(struct jpeg))
        return -1;
    memset(p_jpeg, 0, sizeof(struct jpeg));
    *state = p_jpeg;
    p_jpeg->read_size = JPEG_READ_BUF_SIZE;
    p_jpeg->read_cap = read_cap;
    p_jpeg->len = len;
    p_jpeg->fd = fd;
    if (p_jpeg->len == 0)
        p_jpeg->len = ffilesize(p_jpeg->fd);

    p_jpeg->read_buf = read_buf;
    p_jpeg->skip_bytes_seek = skip_bytes_seek;

    if (flags & AA_FLAG_ID3_UNSYNC)
    {
        p_jpeg->read_buf = read_buf_id3_unsync;
        p_jpeg->custom_param = false;
    }
    else if (flags & AA_FLAG_VORBIS_BASE64)
    {
        struct ogg_file* ogg = alloca(sizeof(*ogg));
        off_t pic_pos = lseek(fd, 0, SEEK_CUR);

        /* we need 92 bytes for format probing, reuse some available space */
        unsigned char* buf_format = (unsigned char*) p_jpeg->quanttable;
        int type = get_ogg_format_and_move_to_comments(fd, buf_format);

        ogg_file_init(ogg, fd, type, 0);
        bool packet_found;
        do
        {
            int seek_from_cur_pos = pic_pos - lseek(fd, 0, SEEK_CUR);
            packet_found = seek_from_cur_pos <= ogg->packet_remaining;
            if (ogg_file_read(ogg, NULL, packet_found ? seek_from_cur_pos : ogg->packet_remaining) < 0)
                return -1;
        }
        while (!packet_found);

        p_jpeg->read_buf = read_buf_vorbis_base64;
        p_jpeg->skip_bytes_seek = skip_bytes_read_buf;
        p_jpeg->custom_param = ogg;
    }

    status = process_markers(p_jpeg);
    JDEBUGF("position in file: %d buffer fill: %d\n",
        (int)lseek(p_jpeg->fd, 0, SEEK_CUR), p_jpeg->buf_left);
    if (status < 0)
        return status;
    if ((status & (DQT | SOF0)) != (DQT | SOF0))
        return -(status * 16);
    if (!(status & DHT)) /* if no Huffman table present: */
        default_huff_tbl(p_jpeg); /* use default */
    fix_headers(p_jpeg); /* derive Huffman and other lookup-tables */
    if (p_jpeg->progressive && !prog_supported(p_jpeg))
        return -4;

    /*the dim array in rockbox is limited to 2^15-1 pixels, so we cannot resize
      images larger than this without overflowing */
    /* The low bound matters as much as the high one: recalc_dimension()
     * divides by both source dimensions, so a declared height of zero
     * divides by zero -- silently on the player, where ARM integer
     * division yields zero, and fatally in the simulator. A negative one
     * survives that and reaches the scalers, whose loop bound is cast to
     * unsigned. */
    if(p_jpeg->x_size > 32767 || p_jpeg->y_size > 32767
       || p_jpeg->x_size < 1 || p_jpeg->y_size < 1)
    {
        JDEBUGF("Aborting resize of image > 32767 pixels\n");
        return -1;
    }

    /* Each block's coded data is at least a DC code and an AC one, a bit or
       more each. A file whose data can't hold half of that for its blocks,
       as one claiming 27848 x 8392 pixels in a kilobyte, is refused before
       any row is made: its decode and scaling would walk every row it
       claims. Half: a whole file cut short still shows what it holds. */
    if (jpeg_data_left(p_jpeg) * 8 < jpeg_coded_blocks(p_jpeg))
    {
        JDEBUGF("data too short for %dx%d\n", p_jpeg->x_size, p_jpeg->y_size);
        return -17;
    }

    src_dim.width = p_jpeg->x_size;
    src_dim.height = p_jpeg->y_size;
    if (format & FORMAT_RESIZE)
        resize = true;
    if (format & FORMAT_DITHER)
        dither = true;
    bm->alpha_offset = 0; /* no alpha channel */
    if (resize) {
        struct dim resize_dim = {
            .width = bm->width,
            .height = bm->height,
        };
        if (format & FORMAT_KEEP_ASPECT)
            recalc_dimension(&resize_dim, &src_dim);
        bm->width = resize_dim.width;
        bm->height = resize_dim.height;
    } else {
        bm->width = p_jpeg->x_size;
        bm->height = p_jpeg->y_size;
    }
    p_jpeg->h_scale[0] = calc_scale(p_jpeg->x_size, bm->width);
    p_jpeg->v_scale[0] = calc_scale(p_jpeg->y_size, bm->height);
    set_idct_scale(p_jpeg);
    if (cformat)
        bm_size = cformat->get_size(bm);
    else
        bm_size = BM_SIZE(bm->width,bm->height,FORMAT_NATIVE,false);

    char *buf_end = (char *)bm->data + maxsize;
    bool return_size = format & FORMAT_RETURN_SIZE;
    if (p_jpeg->progressive && !return_size)
    {
        char *floor = (char *)bm->data + bm_size + sizeof(struct jpeg);
        int used = prog_index(p_jpeg, buf_end, floor);
        if (used < 0)
            return -1;
        buf_end -= used;
        /* A stripe too wide for the room left is decoded at a smaller
         * scale, and the resize makes up the difference. */
        while (resize && (p_jpeg->h_scale[0] || p_jpeg->v_scale[0])
               && (size_t)(buf_end - floor) < sizeof(long)
                  + decode_buf_bytes(p_jpeg) + prog_setup(p_jpeg, NULL)
                  + sizeof(struct uint32_argb) * 3 * bm->width)
        {
            if (p_jpeg->h_scale[0])
                p_jpeg->h_scale[0]--;
            if (p_jpeg->v_scale[0])
                p_jpeg->v_scale[0]--;
            set_idct_scale(p_jpeg);
        }
    }
    JDEBUGF("luma IDCT size: %dx%d\n", BIT_N(p_jpeg->h_scale[0]),
        BIT_N(p_jpeg->v_scale[0]));
    if ((p_jpeg->x_size << p_jpeg->h_scale[0]) >> 3 == bm->width &&
        (p_jpeg->y_size << p_jpeg->v_scale[0]) >> 3 == bm->height)
        resize = false;
    JDEBUGF("chroma IDCT size: %dx%d\n", BIT_N(p_jpeg->h_scale[1]),
        BIT_N(p_jpeg->v_scale[1]));
    JDEBUGF("scaling from %dx%d -> %dx%d\n",
        (p_jpeg->x_size << p_jpeg->h_scale[0]) >> 3,
        (p_jpeg->y_size << p_jpeg->v_scale[0]) >> 3,
        bm->width, bm->height);
    fix_quant_tables(p_jpeg);
    src_dim.width = (p_jpeg->x_size << p_jpeg->h_scale[0]) >> 3;
    src_dim.height = (p_jpeg->y_size << p_jpeg->v_scale[0]) >> 3;
    JDEBUGF("need luma components to %d\n", p_jpeg->k_need[0]);
    JDEBUGF("need chroma components to %d\n", p_jpeg->k_need[1]);

    char *buf_start = (char *)bm->data + bm_size;
    ALIGN_BUFFER(buf_start, maxsize, sizeof(long));
    if (!return_size)
    {
        if (maxsize < (int)sizeof(struct jpeg))
            return -1;
        memmove(buf_start, p_jpeg, sizeof(struct jpeg));
        p_jpeg = (struct jpeg *)buf_start;
        *state = p_jpeg;
    }
    buf_start += sizeof(struct jpeg);
    maxsize = buf_end - buf_start;
    int decode_buf_size = decode_buf_bytes(p_jpeg);
    JDEBUGF("decode buffer size: %d\n", decode_buf_size);
    if (return_size)
    {
        int prog_size = 0;
        if (p_jpeg->progressive)
        {
            /* the scans are not indexed yet: assume every component
             * refines, and the most scans and tables there can be */
            memset(p_jpeg->prog.refines, true, sizeof(p_jpeg->prog.refines));
            prog_size = prog_setup(p_jpeg, NULL)
                        + PROG_MAX_SCANS * (sizeof(struct prog_scan) + AC_LEN);
        }
        return (buf_start - (char *) bm->data) + decode_buf_size + prog_size
               + (resize
                      ?
                      /* buffer for 1 line + 2 spare lines */
                      sizeof(struct uint32_argb)
                      * 3 * bm->width
                      : 0);
    }

    if (buf_end - buf_start < decode_buf_size)
        return -1;

    /* A progressive scan derives its own tables when it is resumed, from
     * copies indexed before any table that failed its checks. */
    if (!p_jpeg->progressive)
        fix_huff_tables(p_jpeg);

    p_jpeg->img_buf = (jpeg_pix_t *)buf_start;
    buf_start += decode_buf_size;
    if (p_jpeg->progressive)
    {
        size_t stripe_size = prog_setup(p_jpeg, NULL);
        if ((size_t)(buf_end - buf_start) < stripe_size)
            return -1;
        prog_setup(p_jpeg, buf_start);
        buf_start += stripe_size;
        prog_plan(p_jpeg);
    }
    maxsize = buf_end - buf_start;
    memset(p_jpeg->img_buf, 0, decode_buf_size);
    p_jpeg->mcu_row = 0;
    p_jpeg->restart = p_jpeg->restart_interval;
    rset.rowstart = 0;
    rset.rowstop = bm->height;
    rset.rowstep = 1;
    p_jpeg->resize = resize;
    if (resize)
    {
        if (resize_on_load(bm, dither, &src_dim, &rset, buf_start, maxsize,
            cformat, IF_PIX_FMT(p_jpeg->blocks == 1 || p_jpeg->rgb
                                || p_jpeg->cmyk ? 0 : 1,)
            store_row_jpeg,
            p_jpeg))
            return bm_size;
    } else {
        int row;
        struct scaler_context ctx = {
            .bm = bm,
            .dither = dither,
        };
        void (*output_row_8)(uint32_t, void*, struct scaler_context*) =
            output_row_8_native;
        if (cformat)
            output_row_8 = cformat->output_row_8;
        struct img_part *part;
        for (row = 0; row < bm->height; row++)
        {
            if (!image_progress(cformat, row, bm->height))
                return 0;
            part = store_row_jpeg(p_jpeg);
            if (p_jpeg->blocks > 1 && !p_jpeg->rgb && !p_jpeg->cmyk)
            {
                struct uint8_rgb *qp = part->buf;
                struct uint8_rgb *end = qp + bm->width;
                uint8_t y, u, v;
                unsigned r, g, b;
                for (; qp < end; qp++)
                {
                    y = qp->blue;
                    u = qp->green;
                    v = qp->red;
                    yuv_to_rgb(y, u, v, &r, &g, &b);
                    qp->red = r;
                    qp->blue = b;
                    qp->green = g;
                }
            }
            output_row_8(row, part->buf, &ctx);
        }
        return bm_size;
    }
    return 0;
}

/* Whether the decode that left 'state' had a read fail before the image's
 * end. Such a decode carries on to the end on zero bits and looks finished,
 * so it is never a result: a cache would keep it. A file that is merely
 * truncated ends with nothing left to read, and decodes as far as it goes. */
static bool decode_read_failed(const struct jpeg *state)
{
    return state && state->read_failed;
}

/* Reads after the first are whole sectors where they can be, straight from
 * the disk into the buffer. A decode one of those fails is made again from
 * the image's start with reads under a sector, through the file system's
 * cache. */
int clip_jpeg_fd(int fd, int flags,
                 unsigned long len,
                 struct bitmap *bm,
                 int maxsize,
                 int format,
                 const struct custom_format *cformat)
{
    off_t start = lseek(fd, 0, SEEK_CUR);
    int width = bm->width, height = bm->height;
    struct jpeg *state = NULL;
    int rc = decode_jpeg_fd(fd, flags, len, bm, maxsize, format, cformat,
                            JPEG_READ_BUF_SIZE, &state);

    if (!decode_read_failed(state))
        return rc;
    jpeg_read_retries++;
    bm->width = width;
    bm->height = height;
    state = NULL;
    if (start >= 0 && lseek(fd, start, SEEK_SET) == start)
    {
        rc = decode_jpeg_fd(fd, flags, len, bm, maxsize, format, cformat,
                            JPEG_RETRY_READ, &state);
        if (!decode_read_failed(state))
            return rc;
    }
    jpeg_read_retry_failures++;
    return -1;
}

int read_jpeg_fd(int fd,
                 struct bitmap *bm,
                 int maxsize,
                 int format,
                 const struct custom_format *cformat)
{
    return clip_jpeg_fd(fd, 0, 0, bm, maxsize, format, cformat);
}

const size_t JPEG_DECODE_OVERHEAD =
    /* Reserve an arbitrary amount for the decode buffer
     * FIXME: Somebody who knows what they're doing should look at this */
    (38 * 1024)
    /* A progressive image's coefficient stripe and scan index: enough for
     * any source width to decode at full quality into a target up to 320
     * pixels wide. With less, it decodes at a smaller scale and resizes up. */
    + (40 * 1024)
    /* Unless the struct jpeg is defined statically, we need to allocate
     * it in the bitmap buffer as well */
    + sizeof(struct jpeg)
    ;

/**************** end JPEG code ********************/
