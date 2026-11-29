/* 48K frame timing shared by the display and cartridge send path. GPL-2.0-only. */
#ifndef OUIJA_FRAME_H
#define OUIJA_FRAME_H
#include <stdint.h>

void frame_wait(void);
/* Low byte and word of ROM FRAMES ($5C78). */
extern volatile uint8_t rom_frames;
extern volatile uint16_t rom_frames16;
#endif
