/* Read-only history and saved contact queries. GPL-2.0-only. */
#ifndef OUIJA_STORAGE_READ_H
#define OUIJA_STORAGE_READ_H
#include "client_limits.h"

uint8_t saved_ready(uint8_t list) __z88dk_fastcall;
/* Lowercase hex, borrowed until the next call. */
const char *saved_entry(uint8_t list, uint8_t index) __z88dk_callee;
/* Chat * HISTORY_ROWS + physical row, below HISTORY_KEYS. Borrowed until the next history read;
   0 without the chat's page. A row never written reads as anything: read only what was written. */
const char *history_read(uint16_t key) __z88dk_fastcall;
#endif
