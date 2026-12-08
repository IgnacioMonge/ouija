/* Fixed conversation bindings; GPL-2.0-only. */
#ifndef OUIJA_CONVERSATION_PORTS_H
#define OUIJA_CONVERSATION_PORTS_H
#include "conversation_state.h"
const char *conversation_peer_name(uint8_t slot) __z88dk_fastcall;
const char *conversation_history_read(uint16_t key) __z88dk_fastcall;
uint8_t conversation_history_write(uint16_t key, const char *text) __z88dk_callee;
uint8_t conversation_transmit(uint8_t slot, uint16_t id, const char *text) __z88dk_callee;
void conversation_cancel(void);
void conversation_renew(void);
enum {
    CONVERSATION_SAVE_FAILED, CONVERSATION_MARK_FAILED, CONVERSATION_WAIT_ACK,
    CONVERSATION_PARTIAL, CONVERSATION_SEND_FAILED, CONVERSATION_TIMEOUT
};
void conversation_notice(uint8_t notice) __z88dk_fastcall;
/* Visibility tells whether a new message is seen. Rows are borrowed synchronously
   after storage succeeds. A headless binding may report hidden and ignore drawing. */
uint8_t conversation_visible(uint8_t slot) __z88dk_fastcall;
/* Called only right after conversation_visible(slot) was true, for that slot's chat. */
uint8_t conversation_room(uint8_t count) __z88dk_fastcall;
void conversation_row(uint8_t screen, const char *text) __z88dk_callee;
void conversation_redraw(uint8_t slot) __z88dk_fastcall;
/* row is the display index of the re-marked row, as conversation_line counts it. */
void conversation_marked(uint8_t slot, uint8_t row, char marker) __z88dk_callee;
void conversation_input(uint8_t slot) __z88dk_fastcall;
/* The transport accepted the local send and the draft is now empty. */
void conversation_sent(uint8_t slot) __z88dk_fastcall;
/* An unseen message was committed and counted as unread. */
void conversation_arrived(uint8_t slot) __z88dk_fastcall;
#endif
