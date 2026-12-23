/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 *
 * Room's per-frame loop: the state it runs on, laid out for room_arm.S as
 * well as room_frames.c.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/
#ifndef ROOM_FRAMES_H
#define ROOM_FRAMES_H

/* Taps per ear, at most; a run uses 8, 6 or 4 (its width), in this order:
   (width - 2) / 2 from the ear's own speaker on its own side of the head
   (ipsi), 1 from its own speaker on the far side (contra), 1 from the other
   speaker ipsi, (width - 2) / 2 from the other speaker contra. The right ear
   uses the same taps with the channels swapped. */
#define ROOM_TAPS   8

/* Each channel's line, in samples: ROOM_HIST of history behind the frame
   being written, then room for ROOM_LINE - ROOM_HIST more frames before the
   history slides back to the start. The right line follows the left, so
   one pointer reaches both: ROOM_GAP bytes apart. */
#define ROOM_LINE   2048
#define ROOM_HIST   1024
#define ROOM_GAP    (ROOM_LINE * 2)

/* struct room_run's byte offsets, for room_arm.S */
#define RR_P        0
#define RR_TAPS     4
#define RR_COEFS    (RR_TAPS + ROOM_TAPS * 12)
#define RR_Y        (RR_COEFS + 12)
#define RR_WIDTH    (RR_Y + 16)
#define RR_HALF     (RR_WIDTH + 4)
#define RR_PHASE    (RR_HALF + 4)
#define RR_PREV     (RR_PHASE + 4)
#define RR_SHIFT    (RR_PREV + 8)
#define RR_WET      (RR_SHIFT + 4)

#ifndef __ASSEMBLER__
#include <stdint.h>

struct room_run
{
    int16_t *p;                     /* the left line, at this frame */
    struct
    {
        int32_t dl;                 /* delay in bytes, left line */
        int32_t dr;                 /* the same, less ROOM_GAP */
        int32_t gain;               /* s0.15, the level already applied */
    } tap[ROOM_TAPS];
    int32_t a_head;                 /* contra's head shadow, s0.31 */
    int32_t a_wall;                 /* the walls' lowpass, s0.31 */
    int32_t dry;                    /* direct sound's gain, s0.31 */
    int32_t y[4];                   /* head L, wall L, head R, wall R */
    int32_t width;                  /* taps in use: 8, 6 or 4 */
    int32_t half;                   /* the reflections at half rate */
    int32_t phase;                  /* half: 1 on a frame between two */
    int32_t prev[2];                /* half: each channel's last input */
    int32_t shift;                  /* the buffer's frac_bits less 15: a
                                       sample to the lines' 16 bits */
    int32_t wet_shift;              /* 30 less frac_bits, at least 1 (so
                                       30 plays the room 6 dB low and 31
                                       12 dB): the taps' s0.30 sums to
                                       the buffer's */
};

/* n frames of l and r in place: each frame is written to the lines at p,
   and leaves as dry * x plus its ear's reflections. p advances n samples
   and must stay within the left line.

   At half rate the reflections and their filters run on every other frame,
   with coefficients for half the rate, and the frame between takes the
   midpoint of the two it lies between; each line sample is the mean of two
   inputs, so what is read at half rate is lowpassed first. Half rate runs
   at width 8 only. */
void room_frames(struct room_run *s, int32_t *l, int32_t *r, int n);
#endif

/* The tail: four delay lines of TAIL_LINE samples each, mixed back into one
   another through a 4x4 Hadamard matrix, each through a one-pole damping
   lowpass, so the room's echo decays and dulls as a real one does. */
#define TAIL_LINES  4
#define TAIL_LINE   2048
#define TAIL_MASK   (TAIL_LINE - 1)
#define TAIL_STRIDE (TAIL_LINE + 32)    /* line to line, in samples: the gap
                                           keeps the four frames written
                                           together out of one cache set */
#define TAIL_SEND   2               /* the sound goes in at 1 >> this of
                                       s4.27, a quarter, so the lines
                                       rarely clip */

/* struct room_tail's byte offsets, for room_arm.S */
#define RT_LINES    0
#define RT_W        4
#define RT_LEN      8
#define RT_FB       (RT_LEN + TAIL_LINES * 4)
#define RT_DAMP     (RT_FB + TAIL_LINES * 4)
#define RT_D        (RT_DAMP + 4)
#define RT_OUT      (RT_D + TAIL_LINES * 4)
#define RT_SHIFT    (RT_OUT + 4)

#ifndef __ASSEMBLER__
struct room_tail
{
    int16_t *lines;                 /* TAIL_LINES lines, TAIL_STRIDE apart */
    int32_t w;                      /* the frame being written */
    int32_t len[TAIL_LINES];        /* each line's delay, in samples */
    int32_t fb[TAIL_LINES];         /* feedback gain, the mix's 1/2 in it */
    int32_t a_damp;                 /* the damping lowpass, s0.31 */
    int32_t d[TAIL_LINES];          /* the damped line outputs, s4.27 */
    int32_t out;                    /* what of the tail comes out, s2.29 */
    int32_t shift;                  /* frac_bits - 27 + TAIL_SEND, at
                                       least 0: the sound in is shifted
                                       down by it and the tail out of s2.29
                                       up by it, as TAIL_SEND is 2 */
};

/* n frames of l and r in place: each is fed to the tail, and leaves with
   the tail added at out, lines 0 and 2 to the left, 1 and 3 to the right.
   room_arm.S stands in for it on ARM, with the same output. */
void room_tail(struct room_tail *t, int32_t *l, int32_t *r, int n);
#endif

#endif /* ROOM_FRAMES_H */
