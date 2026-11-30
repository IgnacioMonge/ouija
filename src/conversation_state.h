/* Per-peer conversation state, independent of the directory that supplies a slot. */
#ifndef OUIJA_CONVERSATION_STATE_H
#define OUIJA_CONVERSATION_STATE_H
#include "client_limits.h"
typedef struct {
    uint8_t unread;
    char draft[TEXT_MAX + 1];
    uint8_t draft_len, cursor;
    uint8_t history_count, history_head, scroll;
} ConversationState;
#endif
