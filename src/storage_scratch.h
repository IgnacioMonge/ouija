/* Persistencia's scratch buffer, lent to the saved lists: a list in its first half and the XFS
   replace verifier's read-back in the second. GPL-2.0-only. */
#ifndef OUIJA_STORAGE_SCRATCH_H
#define OUIJA_STORAGE_SCRATCH_H
#include "client_limits.h"
#define STORAGE_SCRATCH_BYTES (2u * SAVED_LIST_BYTES)
uint8_t *storage_scratch(void);
uint8_t *storage_verify_buffer(void);
#endif
