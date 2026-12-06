/* Conversation storage and delivery state; GPL-2.0-only. */
#ifndef OUIJA_CONVERSATION_H
#define OUIJA_CONVERSATION_H
#include "conversation_state.h"

/* A slot without a chat reads as an empty state. Opening takes one of MAX_CHATS chats: 0 when
   all are taken. Forgetting frees it with its history, draft and reception. */
const ConversationState *conversation_state(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_open(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_has(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_available(uint8_t slot) __z88dk_fastcall;   /* has one, or one is free */
/* The chat's draft, draft_len characters. Borrowed until another chat's draft is read. */
const char *conversation_draft(uint8_t slot) __z88dk_fastcall;
/* Row index of the chat in display order, 0 the oldest kept. Borrowed until the next read. */
const char *conversation_line(uint8_t slot, uint8_t index) __z88dk_callee;
void conversation_init(void);
void conversation_new_session(void);
void conversation_disconnect(void);
void conversation_send(uint8_t slot) __z88dk_fastcall;
void conversation_tick(void);
#ifdef OUIJA_HOST
void conversation_clear(uint8_t slot) __z88dk_fastcall;
#endif
void conversation_read(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_scroll(uint8_t slot, uint8_t down) __z88dk_callee;
void conversation_forget(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_busy(uint8_t slot) __z88dk_fastcall;

uint8_t conversation_edit(uint8_t slot, uint8_t key) __z88dk_callee;
void conversation_reset_receive(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void conversation_receipt(uint8_t slot, uint16_t seq) __z88dk_callee;
void conversation_failed(void);
#endif
