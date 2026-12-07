/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "conversation.h"
#include "conversation_ports.h"
#include "history_row.h"
#include "memory.h"
#include <string.h>

OUIJA_STATIC_ASSERT(conv_state_size, sizeof(ConversationState) == 6u);
OUIJA_STATIC_ASSERT(row_is_history_line, ROW_TEXT + CHAT_WIDTH + 1u == HISTORY_LINE_BYTES);

/* MAX_CHATS chats, each owned by one directory slot (owner = slot + 1, 0 when free). A slot
   without a chat reads as no_chat: empty, nothing unread. Writers check conversation_has. */
static ConversationState conversation_states[MAX_CHATS], no_chat;
static uint8_t owners[MAX_CHATS];
/* One chat's draft in main RAM, the rest in the drafts region (Memoria). draft_len, in the
   resident state, says how much of a record is text. */
#ifdef OUIJA_HOST
static char draft[TEXT_MAX + 1], pending_text[TEXT_MAX + 1];
#else
/* Both live in the printer buffer, outside the TAP and the BSS. Neither is read before it is
   written: a draft is loaded from its region first, and pending_text only matters while pending_id is set. */
#define draft ((char *)LOW_RAM_DRAFT)
#define pending_text ((char *)LOW_RAM_PENDING)
#endif
OUIJA_STATIC_ASSERT(printer_buffer_layout, LOW_RAM_DRAFT + TEXT_MAX + 1u <= LOW_RAM_PENDING &&
                                            LOW_RAM_PENDING + TEXT_MAX + 1u <= LOW_RAM_PRINTER_END);
static char no_draft[1];
static uint8_t draft_chat = MAX_CHATS;
static char row[HISTORY_LINE_BYTES];
static uint16_t next_id, pending_id, pending_ticks;
static uint8_t pending_contact, pending_row;
/* Retransmission copy: the input line empties as soon as a send starts. */
typedef struct { uint16_t seq; uint8_t offset, length; } Receiving;
static Receiving receiving[MAX_CHATS], no_receive;

/* The chat index of a directory slot, MAX_CHATS when it has none. */
#ifdef OUIJA_HOST
static uint8_t chat_of(uint8_t slot) __z88dk_fastcall
{
    const uint8_t *at = memchr(owners, (uint8_t)(slot + 1), MAX_CHATS);
    return at ? (uint8_t)(at - owners) : MAX_CHATS;
}
#else
OUIJA_STATIC_ASSERT(owner_scan_size, MAX_CHATS == 12);
static uint8_t chat_of(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld a,l
        inc a                       ; owner 0 finds a free chat
        ld hl,_owners
        ld bc,12
        cpir
        ld l,12
        ret nz
        ld a,11
        sub c                       ; index from the remaining count
        ld l,a
        ret
    __endasm;
}
#endif
uint8_t conversation_has(uint8_t slot) __z88dk_fastcall { return chat_of(slot) != MAX_CHATS; }

uint8_t conversation_available(uint8_t slot) __z88dk_fastcall
{
    /* chat_of(255) looks for owner 0: a free chat. */
    return conversation_has(slot) || chat_of(255) != MAX_CHATS;
}

#define DRAFT_AT(chat) (MEMORY_DRAFTS_AT + (uint16_t)(chat) * MEMORY_DRAFT_BYTES)
static char *draft_of(uint8_t chat) __z88dk_fastcall
{
    if (chat == MAX_CHATS) { no_draft[0] = 0; return no_draft; }
    if (chat != draft_chat) {
        if (draft_chat != MAX_CHATS)
            memory_write(MEMORY_DRAFTS, DRAFT_AT(draft_chat), draft, conversation_states[draft_chat].draft_len);
        memory_read(MEMORY_DRAFTS, DRAFT_AT(chat), draft, conversation_states[chat].draft_len);
        draft_chat = chat;
    }
    draft[conversation_states[chat].draft_len] = 0;
    return draft;
}
const char *conversation_draft(uint8_t slot) __z88dk_fastcall { return draft_of(chat_of(slot)); }

/* A chat that ends takes its cached draft with it. */
static void free_chat(uint8_t i) __z88dk_fastcall
{
    memset(conversation_states + i, 0, sizeof(ConversationState));
    memset(receiving + i, 0, sizeof(Receiving));
    if (draft_chat == i) draft_chat = MAX_CHATS;
}

uint8_t conversation_open(uint8_t slot) __z88dk_fastcall
{
    uint8_t i;
    if (slot >= MAX_CONTACTS) return 0;
    if (conversation_has(slot)) return 1;
    for (i = 0; i < MAX_CHATS; ++i)
        if (!owners[i]) {
            free_chat(i);
            owners[i] = slot + 1;
            return 1;
        }
    return 0;
}

static ConversationState *state_at(uint8_t slot) __z88dk_fastcall
{
    uint8_t i = chat_of(slot);
    return i == MAX_CHATS ? &no_chat : conversation_states + i;
}
static Receiving *receive_at(uint8_t slot) __z88dk_fastcall
{
    uint8_t i = chat_of(slot);
    return i == MAX_CHATS ? &no_receive : receiving + i;
}
const ConversationState *conversation_state(uint8_t slot) __z88dk_fastcall { return state_at(slot); }

/* History keys belong to the chat, so a slot's rows go with its chat. */
static uint16_t row_key(uint8_t slot, uint8_t at) __z88dk_callee
{
    return (uint16_t)chat_of(slot) * HISTORY_ROWS + at;
}

const char *conversation_line(uint8_t slot, uint8_t index) __z88dk_callee
{
    const ConversationState *c = state_at(slot);
    if (!conversation_has(slot)) return "";
    return conversation_history_read(row_key(slot, (c->history_head + index) & (HISTORY_ROWS - 1)));
}

static void delivery(char marker) __z88dk_fastcall
{
    uint16_t key;
    const char *saved;
    if (!pending_id || pending_row >= HISTORY_ROWS || !conversation_has(pending_contact)) return;
    key = row_key(pending_contact, pending_row);
    saved = conversation_history_read(key);
    if (saved) {
        strcpy(row, saved);
        row[0] = marker;
        if (conversation_history_write(key, row)) {
            conversation_marked(pending_contact,
                                (pending_row - state_at(pending_contact)->history_head) & (HISTORY_ROWS - 1), marker);
            return;
        }
    }
    conversation_notice(CONVERSATION_MARK_FAILED);
}

/* A send ending without ACK returns its text unless a newer draft was started. */
static void restore_pending(void)
{
    ConversationState *c = state_at(pending_contact);
    if (!pending_id || c->draft_len || !conversation_has(pending_contact)) return;
    strcpy(draft_of(chat_of(pending_contact)), pending_text);
    c->draft_len = c->cursor = (uint8_t)strlen(pending_text);
    conversation_input(pending_contact);
}

void conversation_init(void)
{
    memset(receiving, 0, sizeof receiving);
    memset(conversation_states, 0, sizeof conversation_states);
    memset(owners, 0, sizeof owners);
    draft_chat = MAX_CHATS;
    next_id = pending_id = 0;
}

void conversation_new_session(void) { next_id = 0; }

void conversation_disconnect(void)
{
    if (pending_id) { delivery(ROW_OUT_PENDING); restore_pending(); }
    pending_id = 0;
    memset(receiving, 0, sizeof receiving);
}

static uint8_t append(uint8_t slot, const char *text) __z88dk_callee
{
    ConversationState *c = state_at(slot);
    uint8_t at = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    if (!conversation_history_write(row_key(slot, at), text)) {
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
    uint8_t first_width = marker == ROW_IN_FIRST ?
        ROW_FIRST_CELLS - (name_len > ROW_LABEL_MAX ? ROW_LABEL_MAX : name_len) : ROW_SELF_CELLS;
    char continuation = marker == ROW_IN_FIRST ? ROW_IN_NEXT : ROW_OUT_NEXT;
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
    receive_at(slot)->seq = 0;
}

uint8_t conversation_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee
{
    uint8_t n;
    Receiving *r;
    /* Messages arrive over a link, and a link needs a chat. */
    if (!conversation_has(slot)) return 0;
    r = receive_at(slot);
    n = strlen(text);
    if (r->seq && seq < r->seq) return 0;
    if (r->seq != seq) {
        r->seq = seq;
        r->offset = 0;
        r->length = n;
    } else if (r->length != n) return 0;
    /* Resume after the last stored row; the transport ACKs only full messages. */
    if (!store_message(slot, text, &r->offset, ROW_IN_FIRST)) {
        if (!r->offset) r->seq = 0;
        return 0;
    }
    r->seq = 0;
    if (!conversation_visible(slot)) {
        ConversationState *c = state_at(slot);
        if (c->unread < 99) ++c->unread;
        conversation_arrived(slot);
    }
    return 1;
}

void conversation_receipt(uint8_t slot, uint16_t seq) __z88dk_callee
{
    if (pending_id && slot == pending_contact && seq == pending_id) {
        delivery(ROW_OUT_ACKED);
        pending_id = 0;
    }
}

void conversation_failed(void)
{
    if (pending_id) { delivery(ROW_OUT_FAILED); restore_pending(); }
    pending_id = 0;
}

void conversation_send(uint8_t slot) __z88dk_fastcall
{
    ConversationState *c = state_at(slot);
    uint8_t offset = 0;
    if (!conversation_has(slot)) return;
    if (pending_id) { conversation_notice(CONVERSATION_WAIT_ACK); return; }
    if (receive_at(slot)->seq) { conversation_notice(CONVERSATION_PARTIAL); return; }
    if (++next_id == 0) { conversation_renew(); return; }
    pending_contact = slot;
    pending_row = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    /* The retransmission copy is free (no send pending) and survives any draft read below. */
    strcpy(pending_text, conversation_draft(slot));
    if (!store_message(slot, pending_text, &offset, ROW_OUT_PENDING)) {
        if (offset) { pending_id = next_id; delivery(ROW_OUT_FAILED); pending_id = 0; }
        return;
    }
    pending_id = next_id;
    pending_ticks = 1500;
    if (!conversation_transmit(slot, next_id, pending_text)) {
        conversation_failed();
        conversation_notice(CONVERSATION_SEND_FAILED);
        return;
    }
    c->draft_len = c->cursor = 0;
    conversation_input(slot);
}

void conversation_tick(void)
{
    if (pending_id && pending_ticks && !--pending_ticks) {
        delivery(ROW_OUT_PENDING);
        restore_pending();
        pending_id = 0;
        conversation_cancel();
        conversation_notice(CONVERSATION_TIMEOUT);
    }
}

#ifdef OUIJA_HOST
void conversation_clear(uint8_t slot) __z88dk_fastcall
{
    ConversationState *c = state_at(slot);
    if (pending_id && pending_contact == slot) pending_row = HISTORY_ROWS;
    c->history_count = c->history_head = 0;
    conversation_reset_receive(slot);
}
#endif

void conversation_read(uint8_t slot) __z88dk_fastcall
{
    ConversationState *c = state_at(slot);
    c->scroll = c->unread = 0;
}

uint8_t conversation_scroll(uint8_t slot, uint8_t down) __z88dk_callee
{
    ConversationState *c = state_at(slot);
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
    uint8_t i = chat_of(slot);
    if (i == MAX_CHATS) return;
    if (pending_id && pending_contact == slot) pending_row = HISTORY_ROWS;
    free_chat(i);
    owners[i] = 0;
}

uint8_t conversation_busy(uint8_t slot) __z88dk_fastcall
{
    return pending_id && pending_contact == slot;
}

#ifdef OUIJA_HOST
uint8_t conversation_edit(uint8_t slot, uint8_t key) __z88dk_callee
{
    uint8_t chat = chat_of(slot);
    ConversationState *c;
    char *text;
    uint8_t len, cur;
    if (slot >= MAX_CONTACTS || chat == MAX_CHATS) return 0;
    c = conversation_states + chat;
    len = c->draft_len; cur = c->cursor;
    text = draft_of(chat);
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
        memmove(text + cur, text + cur + 1, len - cur + 1);
    } else if (key >= 32 && key <= 126 && len < TEXT_MAX) {
        memmove(text + cur + 1, text + cur, len - cur + 1);
        text[cur++] = key;
        c->draft_len = ++len;
    } else return 0;
    c->cursor = cur;
    return 1;
}
#else
OUIJA_STATIC_ASSERT(editor_layout, sizeof(ConversationState) == 6 && TEXT_MAX == 120 && MAX_CHATS == 12 && MAX_CONTACTS == 128);
/* Draft editing is on every keystroke. Keep its state in IX and shift the suffix,
   including its terminator, directly in the current draft. */
uint8_t conversation_edit(uint8_t slot, uint8_t key) __naked __z88dk_callee
{
    (void)slot; (void)key;
    __asm
        pop de
        pop hl                      ; L = slot, H = key
        push de
        bit 7,l
        jp nz,edit_absent
        push hl
        call _chat_of
        pop de                      ; D = key
        ld a,l
        cp 12
        jp nc,edit_absent
        push ix
        push hl
        push de
        call _draft_of
        pop de
        pop bc                      ; C = chat
        push hl                     ; draft base
        ld a,d
        ld b,0
        ld h,b
        ld l,c
        add hl,hl
        add hl,bc
        add hl,hl
        ld de,_conversation_states
        add hl,de
        push hl
        pop ix
        pop hl
        ld e,(ix+1)                 ; length
        ld d,(ix+2)                 ; cursor
        ld c,a
        ld a,e
        cp d
        jr nc,edit_bounded
        ld d,e
    edit_bounded:
        ld a,c
        cp 8
        jr z,edit_left
        cp 9
        jr z,edit_right
        cp 12
        jr z,edit_delete
        cp 32
        jr c,edit_none
        cp 127
        jr nc,edit_none
        ld a,e
        cp 120
        jr nc,edit_none
        push bc                     ; C = printable character
        ld c,e
        ld b,0
        add hl,bc                   ; source ends at NUL
        sub d
        inc a
        ld c,a                      ; length - cursor + 1
        inc d
        ld (ix+2),d
        inc (ix+1)
        ld d,h
        ld e,l
        inc de
        lddr
        pop bc
        ld a,c
        ld (de),a
        jr edit_ok
    edit_delete:
        ld a,d
        or a
        jr z,edit_none
        dec d
        ld (ix+2),d
        dec (ix+1)
        ld c,d
        ld b,0
        add hl,bc                   ; destination is the preceding character
        ld a,e
        sub d
        ld c,a
        ld d,h
        ld e,l
        inc hl
        ldir
        jr edit_ok
    edit_left:
        ld a,d
        or a
        jr z,edit_none
        dec d
        jr edit_cursor
    edit_right:
        ld a,d
        cp e
        jr nc,edit_none
        inc d
    edit_cursor:
        ld (ix+2),d
    edit_ok:
        pop ix
        ld l,1
        ret
    edit_none:
        pop ix
    edit_absent:
        ld l,0
        ret
    __endasm;
}
#endif
