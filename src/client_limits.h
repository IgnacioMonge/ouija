/* Wire and resident client limits. GPL-2.0-only. */
#ifndef OUIJA_CLIENT_LIMITS_H
#define OUIJA_CLIENT_LIMITS_H
#include "abi.h"
/* Progress of lobby discovery. A confirmed direct chat can outlive a MATCH outage. */
enum { LOBBY_OFFLINE, LOBBY_CHECKING, LOBBY_STUN, LOBBY_JOINING, LOBBY_RETRYING, LOBBY_READY };
/* Lobby directory rows (Contactos) and simultaneous chats (Conversaciones). A chat holds its
   history, draft, scroll and link; a directory row only the contact. Names, serials and drafts
   live in cartridge SRAM (Memoria, memory_map.h); main RAM keeps what is read every frame.
   Slots are uint8_t with 255 as the walk start, so 128 is the directory's ceiling. */
#define MAX_CONTACTS 128
#define MAX_CHATS 12
#define SAVED_LIMIT 32 /* Entries in each persistent OZF2/OZB2 list: 8-byte binary serials. */
#define SAVED_LIST_BYTES (4u + SAVED_LIMIT * 8u + 1u)
#define CHAT_ROWS 12
#define CHAT_WIDTH 40
#define HISTORY_ROWS 128
#define HISTORY_KEYS (MAX_CHATS * HISTORY_ROWS) /* chat * HISTORY_ROWS + physical row */
#define HISTORY_ROW_BYTES 32u /* SRAM record: kind, text length, CHAT_WIDTH characters of six bits */
#define HISTORY_LINE_BYTES (2u + CHAT_WIDTH + 1u) /* the same row as a string: kind, space, text, NUL */
#define TEXT_MAX 120 /* Wire format, including messages from older clients. */
#define DRAFT_MAX 118 /* 58 text cells after the prompt and 60 on the second row. */
#if (MAX_CONTACTS & (MAX_CONTACTS - 1)) || (HISTORY_ROWS & (HISTORY_ROWS - 1))
#error "ring indexes wrap with a mask"
#endif
#endif
