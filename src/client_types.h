/* Shared slot layout and client limits. GPL-2.0-only. */
#ifndef OUIJA_CLIENT_TYPES_H
#define OUIJA_CLIENT_TYPES_H
#include "abi.h"

#define MAX_CONTACTS 16
#define HISTORY_ROWS 32
#if (MAX_CONTACTS & (MAX_CONTACTS - 1)) || (HISTORY_ROWS & (HISTORY_ROWS - 1))
#error "ring indexes wrap with a mask"
#endif
#define CHAT_ROWS 12
#define CHAT_WIDTH 40
#define LOBBY_ROWS 12
#define TEXT_MAX 120
#define VIEW_LOBBY 255

typedef struct {
    uint16_t id;
    char name[13];
    uint8_t online, state, favorite, unread;
    char draft[TEXT_MAX + 1];
    uint8_t draft_len;
    uint8_t history_count, history_head, scroll;
    char serial[17];
} Contact;

#define TRUST_NONE 0
#define TRUST_REQUEST 1
#define TRUST_ACCEPTED 2
/* Listed and selectable, never paired: its chat stays closed until USERS > UNBLCK. */
#define TRUST_BLOCKED 3
#endif
