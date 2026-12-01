/* Per-peer conversation state, independent of the directory that supplies a slot. */
#ifndef OUIJA_CONVERSATION_STATE_H
#define OUIJA_CONVERSATION_STATE_H
#include "client_limits.h"
/* Read on every frame, so kept in main RAM; the draft text itself is in cartridge SRAM. */
typedef struct {
    uint8_t unread, draft_len, cursor;
    uint8_t history_count, history_head, scroll;
} ConversationState;
#endif
