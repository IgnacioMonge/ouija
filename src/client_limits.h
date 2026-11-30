/* Wire and resident client limits. GPL-2.0-only. */
#ifndef OUIJA_CLIENT_LIMITS_H
#define OUIJA_CLIENT_LIMITS_H
#include "abi.h"
#define MAX_CONTACTS 16
#define SAVED_LIMIT 8 /* Entries in each persistent OZF1/OZB1 list. */
#define SAVED_LIST_BYTES 141u
#define HISTORY_ROWS 32
#define HISTORY_KEYS (MAX_CONTACTS * HISTORY_ROWS) /* slot * HISTORY_ROWS + physical row */
#define HISTORY_ROW_BYTES 64u /* fixed XFS record: printable text and its NUL */
#define TEXT_MAX 120
#if (MAX_CONTACTS & (MAX_CONTACTS - 1)) || (HISTORY_ROWS & (HISTORY_ROWS - 1))
#error "ring indexes wrap with a mask"
#endif
#define CHAT_ROWS 12
#define CHAT_WIDTH 40
#endif
