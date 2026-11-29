/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "conversation.h"
#include "contacts.h"
#include "history.h"
#include "net.h"
#include "session_events.h"
#include <string.h>

uint8_t draft_cursor[MAX_CONTACTS];
static uint16_t next_id, pending_id, pending_ticks;
static uint8_t pending_contact, pending_row;
/* Retransmission copy: the input line empties as soon as a send starts. */
static char pending_text[TEXT_MAX + 1];
static struct { uint16_t seq; uint8_t offset, length; } receiving[MAX_CONTACTS];

static void delivery(char marker) __z88dk_fastcall
{
    if (pending_id && pending_row < HISTORY_ROWS)
        app_mark_delivery(pending_contact, pending_row, marker);
}

/* A send ending without ACK returns its text unless a newer draft was started. */
static void restore_pending(void)
{
    Contact *c = contact_at(pending_contact);
    if (!pending_id || c->draft_len) return;
    strcpy(c->draft, pending_text);
    c->draft_len = draft_cursor[pending_contact] = (uint8_t)strlen(pending_text);
    app_conversation_input(pending_contact);
}

void conversation_init(void)
{
    memset(receiving, 0, sizeof receiving);
    memset(draft_cursor, 0, sizeof draft_cursor);
    next_id = pending_id = 0;
}

void conversation_new_session(void) { next_id = 0; }

void conversation_disconnect(void)
{
    if (pending_id) { delivery('?'); restore_pending(); }
    pending_id = 0;
    memset(receiving, 0, sizeof receiving);
}

uint8_t conversation_append(uint8_t slot, const char *text) __z88dk_callee
{
    Contact *c = contact_at(slot);
    uint8_t at = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    if (!history_write(slot * HISTORY_ROWS + at, text)) {
        app_notice("Could not save history");
        return HISTORY_ROWS;
    }
    if (c->history_count == HISTORY_ROWS) {
        c->history_head = (c->history_head + 1) & (HISTORY_ROWS - 1);
        if (pending_id && slot == pending_contact && at == pending_row) pending_row = HISTORY_ROWS;
    } else c->history_count++;
    if (c->scroll) {
        if (c->scroll < c->history_count - CHAT_ROWS) c->scroll++;
        else app_history_scroll(slot);
    }
    return at;
}

void app_reset_receive(uint8_t slot) __z88dk_fastcall
{
    if (slot < MAX_CONTACTS) receiving[slot].seq = 0;
}

uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee
{
    uint8_t n;
    if (!connected || slot >= MAX_CONTACTS) return 0;
    n = strlen(text);
    if (receiving[slot].seq && seq < receiving[slot].seq) return 0;
    if (receiving[slot].seq != seq) {
        receiving[slot].seq = seq;
        receiving[slot].offset = 0;
        receiving[slot].length = n;
    } else if (receiving[slot].length != n) return 0;
    /* Resume after the last stored row; the transport ACKs only full messages. */
    if (!app_store_message(slot, text, &receiving[slot].offset, '>')) {
        if (!receiving[slot].offset) receiving[slot].seq = 0;
        return 0;
    }
    receiving[slot].seq = 0;
    app_message_arrived(slot);
    return 1;
}

void app_receipt(uint8_t slot, uint16_t seq) __z88dk_callee
{
    if (pending_id && slot == pending_contact && seq == pending_id) {
        delivery('+');
        pending_id = 0;
    }
}

void app_send_failed(const char *reason) __z88dk_fastcall
{
    if (pending_id) { delivery('!'); restore_pending(); }
    pending_id = 0;
    if (reason) app_notice(reason);
}

void conversation_send(uint8_t slot) __z88dk_fastcall
{
    Contact *c = contact_at(slot);
    uint8_t offset = 0;
    if (pending_id) { app_notice("Wait for the previous ACK"); return; }
    if (receiving[slot].seq) { app_notice("Partial receive; wait or reconnect"); return; }
    if (++next_id == 0) { net_close(); app_disconnect("Reconnect to renew the session"); return; }
    pending_contact = slot;
    pending_row = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    if (!app_store_message(slot, c->draft, &offset, '?')) {
        if (offset) { pending_id = next_id; delivery('!'); pending_id = 0; }
        return;
    }
    pending_id = next_id;
    pending_ticks = 1500;
    strcpy(pending_text, c->draft);
    if (!net_send_message(slot, next_id, pending_text)) {
        app_send_failed("Send failed; draft kept");
        return;
    }
    c->draft[0] = 0;
    c->draft_len = draft_cursor[slot] = 0;
    app_conversation_input(slot);
}

void conversation_tick(void)
{
    if (pending_id && pending_ticks && !--pending_ticks) {
        delivery('?');
        restore_pending();
        pending_id = 0;
        net_cancel_send();
        app_notice("No ACK; check before resending");
    }
}

void conversation_clear(uint8_t slot) __z88dk_fastcall
{
    Contact *c = contact_at(slot);
    if (pending_id && pending_contact == slot) pending_row = HISTORY_ROWS;
    c->history_count = c->history_head = 0;
    app_reset_receive(slot);
}

void conversation_forget(uint8_t slot) __z88dk_fastcall
{
    memset(&receiving[slot], 0, sizeof receiving[slot]);
    draft_cursor[slot] = 0;
}

uint8_t conversation_busy(uint8_t slot) __z88dk_fastcall
{
    return pending_id && pending_contact == slot;
}
