/***************************************************************************
 * GNU General Public License (version 2+)
 *
 * Interface to text_pinyin.c: each Chinese character's pinyin, for
 * text_match.c.
 ****************************************************************************/

#ifndef _TEXT_PINYIN_H_
#define _TEXT_PINYIN_H_

#include <stdint.h>

#define PINYIN_FIRST 0x4e00
#define PINYIN_LAST  0x9fff

/* The readings, without tones and with u-umlaut as v; the first is empty */
extern const char pinyin_syllables[][7];

/* Each character's reading, as an index into pinyin_syllables; 0 for one
 * with none */
extern const uint16_t pinyin_of[PINYIN_LAST - PINYIN_FIRST + 1];

/* The characters with a second reading, in order: each its offset from
 * PINYIN_FIRST and that reading's index into pinyin_syllables */
extern const uint16_t pinyin_second[][2];
extern const int pinyin_second_count;

#endif /* _TEXT_PINYIN_H_ */
