/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "conversation.h"
#include "conversation_ports.h"
#include <string.h>

OUIJA_STATIC_ASSERT(conv_state_size, sizeof(ConversationState) == 126u);

ConversationState conversation_states[MAX_CONTACTS];
uint8_t draft_cursor[MAX_CONTACTS];
static char row[64];
static uint16_t next_id, pending_id, pending_ticks;
static uint8_t pending_contact, pending_row;
/* Retransmission copy: the input line empties as soon as a send starts. */
static char pending_text[TEXT_MAX + 1];
static struct { uint16_t seq; uint8_t offset, length; } receiving[MAX_CONTACTS];

ConversationState *conversation_state(uint8_t slot) __z88dk_fastcall
{
    return conversation_states + slot;
}

static void delivery(char marker) __z88dk_fastcall
{
    uint16_t key;
    const char *saved;
    if (!pending_id || pending_row >= HISTORY_ROWS) return;
    key = pending_contact * HISTORY_ROWS + pending_row;
    saved = conversation_history_read(key);
    if (saved) {
        strcpy(row, saved);
        row[0] = marker;
        if (conversation_history_write(key, row)) {
            conversation_marked(pending_contact, pending_row, marker);
            return;
        }
    }
    conversation_notice(CONVERSATION_MARK_FAILED);
}

/* A send ending without ACK returns its text unless a newer draft was started. */
static void restore_pending(void)
{
    ConversationState *c = conversation_state(pending_contact);
    if (!pending_id || c->draft_len) return;
    strcpy(c->draft, pending_text);
    c->draft_len = draft_cursor[pending_contact] = (uint8_t)strlen(pending_text);
    conversation_input(pending_contact);
}

void conversation_init(void)
{
    uint8_t slot;
    memset(receiving, 0, sizeof receiving);
    memset(draft_cursor, 0, sizeof draft_cursor);
    for (slot = 0; slot < MAX_CONTACTS; ++slot)
        memset(conversation_state(slot), 0, sizeof(ConversationState));
    next_id = pending_id = 0;
}

void conversation_new_session(void) { next_id = 0; }

void conversation_disconnect(void)
{
    if (pending_id) { delivery('?'); restore_pending(); }
    pending_id = 0;
    memset(receiving, 0, sizeof receiving);
}

static uint8_t append(uint8_t slot, const char *text) __z88dk_callee
{
    ConversationState *c = conversation_state(slot);
    uint8_t at = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    if (!conversation_history_write(slot * HISTORY_ROWS + at, text)) {
        conversation_notice(CONVERSATION_SAVE_FAILED);
        return HISTORY_ROWS;
    }
    if (c->history_count == HISTORY_ROWS) {
        c->history_head = (c->history_head + 1) & (HISTORY_ROWS - 1);
        if (pending_id && slot == pending_contact && at == pending_row) pending_row = HISTORY_ROWS;
    } else c->history_count++;
    if (c->scroll) {
        if (c->scroll < c->history_count - CHAT_ROWS) c->scroll++;
        else conversation_redraw(slot);
    }
    return at;
}

/* SpecTalkZX rule: break at the last space, hard-cut a long word. */
static const char *wrap_row(const char *text, char kind, uint8_t width)
{
    uint8_t n = 0, space = 0;
    while (text[n] && n < width) { if (text[n] == ' ') space = n; n++; }
    if (text[n] && text[n] != ' ' && space) n = space;
    row[0] = kind; row[1] = ' ';
    memcpy(row + 2, text, n);
    row[n + 2] = 0;
    for (text += n; *text == ' '; ++text) {}
    return text;
}

static uint8_t store_message(uint8_t slot, const char *text, uint8_t *offset, char marker) __z88dk_callee
{
    const char *p = text + *offset, *next;
    uint8_t showing = conversation_visible(slot);
    uint8_t count = 0, screen = 0;
    uint8_t name_len = (uint8_t)strlen(conversation_peer_name(slot));
    uint8_t first_width = marker == '>' ? 38u - (name_len > 12u ? 12u : name_len) : 35u;
    char continuation = marker == '>' ? 'i' : 'o';
    /* Count only the uncommitted tail; make screen room once, without history reads. */
    if (showing) {
        for (next = p; *next; next = wrap_row(next, 0, next == text ? first_width : CHAT_WIDTH)) ++count;
        screen = conversation_room(count);
    }
    while (*p) {
        next = wrap_row(p, *offset ? continuation : marker, *offset ? CHAT_WIDTH : first_width);
        if (append(slot, row) == HISTORY_ROWS) {
            if (showing) conversation_redraw(slot);
            return 0;
        }
        if (showing) conversation_row(screen++, row);
        p = next;
        *offset = (uint8_t)(p - text);
    }
    return 1;
}

void conversation_reset_receive(uint8_t slot) __z88dk_fastcall
{
    if (slot < MAX_CONTACTS) receiving[slot].seq = 0;
}

uint8_t conversation_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee
{
    uint8_t n;
    if (slot >= MAX_CONTACTS) return 0;
    n = strlen(text);
    if (receiving[slot].seq && seq < receiving[slot].seq) return 0;
    if (receiving[slot].seq != seq) {
        receiving[slot].seq = seq;
        receiving[slot].offset = 0;
        receiving[slot].length = n;
    } else if (receiving[slot].length != n) return 0;
    /* Resume after the last stored row; the transport ACKs only full messages. */
    if (!store_message(slot, text, &receiving[slot].offset, '>')) {
        if (!receiving[slot].offset) receiving[slot].seq = 0;
        return 0;
    }
    receiving[slot].seq = 0;
    if (!conversation_visible(slot)) {
        ConversationState *c = conversation_state(slot);
        if (c->unread < 99) ++c->unread;
        conversation_arrived(slot);
    }
    return 1;
}

void conversation_receipt(uint8_t slot, uint16_t seq) __z88dk_callee
{
    if (pending_id && slot == pending_contact && seq == pending_id) {
        delivery('+');
        pending_id = 0;
    }
}

void conversation_failed(void)
{
    if (pending_id) { delivery('!'); restore_pending(); }
    pending_id = 0;
}

void conversation_send(uint8_t slot) __z88dk_fastcall
{
    ConversationState *c = conversation_state(slot);
    uint8_t offset = 0;
    if (pending_id) { conversation_notice(CONVERSATION_WAIT_ACK); return; }
    if (receiving[slot].seq) { conversation_notice(CONVERSATION_PARTIAL); return; }
    if (++next_id == 0) { conversation_renew(); return; }
    pending_contact = slot;
    pending_row = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    if (!store_message(slot, c->draft, &offset, '?')) {
        if (offset) { pending_id = next_id; delivery('!'); pending_id = 0; }
        return;
    }
    pending_id = next_id;
    pending_ticks = 1500;
    strcpy(pending_text, c->draft);
    if (!conversation_transmit(slot, next_id, pending_text)) {
        conversation_failed();
        conversation_notice(CONVERSATION_SEND_FAILED);
        return;
    }
    c->draft[0] = 0;
    c->draft_len = draft_cursor[slot] = 0;
    conversation_input(slot);
}

void conversation_tick(void)
{
    if (pending_id && pending_ticks && !--pending_ticks) {
        delivery('?');
        restore_pending();
        pending_id = 0;
        conversation_cancel();
        conversation_notice(CONVERSATION_TIMEOUT);
    }
}

void conversation_clear(uint8_t slot) __z88dk_fastcall
{
    ConversationState *c = conversation_state(slot);
    if (pending_id && pending_contact == slot) pending_row = HISTORY_ROWS;
    c->history_count = c->history_head = 0;
    conversation_reset_receive(slot);
}

void conversation_read(uint8_t slot) __z88dk_fastcall
{
    ConversationState *c = conversation_state(slot);
    c->scroll = c->unread = 0;
}

uint8_t conversation_scroll(uint8_t slot, uint8_t down) __z88dk_callee
{
    ConversationState *c = conversation_state(slot);
    if (down) {
        if (!c->scroll) return 0;
        --c->scroll;
    } else {
        if (c->history_count <= CHAT_ROWS + c->scroll) return 0;
        ++c->scroll;
    }
    return 1;
}

void conversation_forget(uint8_t slot) __z88dk_fastcall
{
    memset(conversation_state(slot), 0, sizeof(ConversationState));
    memset(&receiving[slot], 0, sizeof receiving[slot]);
    draft_cursor[slot] = 0;
}

uint8_t conversation_busy(uint8_t slot) __z88dk_fastcall
{
    return pending_id && pending_contact == slot;
}

uint8_t conversation_edit(uint8_t slot, uint8_t key) __z88dk_callee
{
    ConversationState *c = conversation_state(slot);
    uint8_t len = c->draft_len, cur = draft_cursor[slot];
    if (cur > len) cur = len;
    if (key == 8) {
        if (!cur) return 0;
        --cur;
    } else if (key == 9) {
        if (cur >= len) return 0;
        ++cur;
    } else if (key == 12) {
        if (!cur) return 0;
        --cur;
        c->draft_len = --len;
        memmove(c->draft + cur, c->draft + cur + 1, len - cur + 1);
    } else if (key >= 32 && key <= 126 && len < TEXT_MAX) {
        memmove(c->draft + cur + 1, c->draft + cur, len - cur + 1);
        c->draft[cur++] = key;
        c->draft_len = ++len;
    } else return 0;
    draft_cursor[slot] = cur;
    return 1;
}
