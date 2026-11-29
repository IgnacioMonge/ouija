/* Read-only history and saved contact queries. GPL-2.0-only. */
#ifndef OUIJA_STORAGE_READ_H
#define OUIJA_STORAGE_READ_H
#include "abi.h"

#define SAVED_LIMIT 8 /* Each OZF1/OZB1 file has eight serials. */
uint8_t saved_ready(uint8_t list) __z88dk_fastcall;
/* Borrowed until the corresponding list changes or reloads. */
const char *saved_entry(uint8_t list, uint8_t index) __z88dk_callee;
/* Slot * 32 + physical row, 0..511. Borrowed until the next history read. */
const char *history_read(uint16_t key) __z88dk_fastcall;
#endif
