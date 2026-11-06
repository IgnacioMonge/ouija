/* Temporary fixed-row history in cartridge XFS, GPL-2.0-only. */
#ifndef OUIJA_HISTORY_H
#define OUIJA_HISTORY_H

#include "spxn.h"

uint8_t history_init(void);
/* Keys are contact_slot * 32 + physical_row, 0..255. A read result is borrowed
   until the next read; NULL means unavailable. Writes copy before returning. */
const char *history_read(uint16_t key) SPXN_FASTCALL;
uint8_t history_write(uint16_t key, const char *text) SPXN_CALLEE;
#ifdef OUIJA_HOST
void history_close(void);
#endif

#endif
