/* Event sound gating and host test inspection; Z80 playback lives in sound.asm. GPL-2.0-only. */
#include "sound.h"

static uint8_t mask = SOUND_MASK_ALL;
static const uint8_t event_bits[5] = {
    SOUND_BIT_LINK, SOUND_BIT_LINK, SOUND_BIT_REQUEST, SOUND_BIT_FAVORITE, SOUND_BIT_MESSAGE
};

#ifdef OUIJA_HOST
static uint8_t last_event, play_count;
uint8_t sound_test_last(void) { return last_event; }
uint8_t sound_test_count(void) { return play_count; }
void sound_test_reset(void) { last_event = 0; play_count = 0; }
#else
void sound_beep(uint8_t event) __z88dk_fastcall;
#endif

uint8_t sound_mask(void) { return mask; }
/* The master bit is on exactly when a category is; either one off silences all. */
void sound_set_mask(uint8_t value) __z88dk_fastcall
{
    mask = (value & SOUND_BIT_MASTER) && (value & (SOUND_MASK_ALL & ~SOUND_BIT_MASTER)) ? value & SOUND_MASK_ALL : 0;
}

void sound_play(uint8_t event) __z88dk_fastcall
{
    if (event > SOUND_MESSAGE || !(mask & SOUND_BIT_MASTER) || !(mask & event_bits[event])) return;
#ifdef OUIJA_HOST
    last_event = event;
    ++play_count;
#else
    sound_beep(event);
#endif
}
