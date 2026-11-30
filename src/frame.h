/* 48K frame timing shared by the display and cartridge send path. GPL-2.0-only. */
#ifndef OUIJA_FRAME_H
#define OUIJA_FRAME_H
#include <stdint.h>

void frame_wait(void);
/* Low byte and word of ROM FRAMES ($5C78): only the ROM interrupt writes them. A host
   fixture plays that interrupt, so only there are they writable. */
#ifdef OUIJA_HOST
#define OUIJA_ROM_SYSVAR volatile
#else
#define OUIJA_ROM_SYSVAR const volatile
#endif
extern OUIJA_ROM_SYSVAR uint8_t rom_frames;
extern OUIJA_ROM_SYSVAR uint16_t rom_frames16;
#endif
