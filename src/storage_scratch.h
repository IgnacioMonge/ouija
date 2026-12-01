/* Persistencia's one shared buffer: the history read window, lent whole to the saved lists.
   Borrowing it drops the rows it held. GPL-2.0-only. */
#ifndef OUIJA_STORAGE_SCRATCH_H
#define OUIJA_STORAGE_SCRATCH_H
#include "client_limits.h"
#define STORAGE_SCRATCH_ROWS 6u
#define STORAGE_SCRATCH_BYTES (STORAGE_SCRATCH_ROWS * HISTORY_ROW_BYTES)
uint8_t *storage_scratch(void);
#endif
