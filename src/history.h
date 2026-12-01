/* Temporary fixed-row history in cartridge XFS, GPL-2.0-only. */
#ifndef OUIJA_HISTORY_H
#define OUIJA_HISTORY_H

#include "storage_read.h"

uint8_t history_init(void);
/* One-shot read direction; consumed by the next history_read, including a cache hit or failure. */
void history_expect_older(void);
uint8_t history_write(uint16_t key, const char *text) __z88dk_callee;
#ifdef OUIJA_HOST
void history_close(void);
#endif

#endif
