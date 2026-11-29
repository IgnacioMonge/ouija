/* Conversation storage and delivery state; GPL-2.0-only. */
#ifndef OUIJA_CONVERSATION_H
#define OUIJA_CONVERSATION_H
#include "client_types.h"

extern uint8_t draft_cursor[MAX_CONTACTS];
void conversation_init(void);
void conversation_new_session(void);
void conversation_disconnect(void);
uint8_t conversation_append(uint8_t slot, const char *text) __z88dk_callee;
void conversation_send(uint8_t slot) __z88dk_fastcall;
void conversation_tick(void);
void conversation_clear(uint8_t slot) __z88dk_fastcall;
void conversation_forget(uint8_t slot) __z88dk_fastcall;
uint8_t conversation_busy(uint8_t slot) __z88dk_fastcall;

/* Synchronous presentation hooks: app owns wrapping, notices and incremental drawing.
   No extra row buffer is retained by the delivery layer. */
uint8_t app_store_message(uint8_t slot, const char *text, uint8_t *offset, char marker) __z88dk_callee;
void app_mark_delivery(uint8_t slot, uint8_t row, char marker) __z88dk_callee;
void app_conversation_input(uint8_t slot) __z88dk_fastcall;
void app_message_arrived(uint8_t slot) __z88dk_fastcall;
void app_history_scroll(uint8_t slot) __z88dk_fastcall;
#endif
