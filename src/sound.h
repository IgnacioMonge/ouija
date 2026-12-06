/* Non-intrusive 1-bit beeper cues and configuration mask; GPL-2.0-only. */
#ifndef OUIJA_SOUND_H
#define OUIJA_SOUND_H
#include "abi.h"

enum { SOUND_CONNECT = 0, SOUND_DISCONNECT = 1, SOUND_REQUEST = 2, SOUND_FAVORITE = 3, SOUND_MESSAGE = 4 };

#define SOUND_BIT_MASTER   0x01u
#define SOUND_BIT_LINK     0x02u
#define SOUND_BIT_REQUEST  0x04u
#define SOUND_BIT_FAVORITE 0x08u
#define SOUND_BIT_MESSAGE  0x10u
#define SOUND_MASK_ALL     0x1Fu

uint8_t sound_mask(void);
void sound_set_mask(uint8_t mask) __z88dk_fastcall;
void sound_play(uint8_t event) __z88dk_fastcall;

#ifdef OUIJA_HOST
uint8_t sound_test_last(void);
uint8_t sound_test_count(void);
void sound_test_reset(void);
#endif
#endif
