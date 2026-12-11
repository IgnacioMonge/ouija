/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "conversation.h"
#include "conversation_ports.h"
#include "history_row.h"
#include "memory.h"
#include <stddef.h>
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
    const uint8_t *at;
    if (slot >= MAX_CONTACTS) return MAX_CHATS;
    at = memchr(owners, (uint8_t)(slot + 1), MAX_CHATS);
    return at ? (uint8_t)(at - owners) : MAX_CHATS;
}
#else
OUIJA_STATIC_ASSERT(owner_scan_size, MAX_CHATS == 12 && MAX_CONTACTS == 128);
static uint8_t chat_of(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld a,l
        cp 128
        ld l,12
        ret nc
        inc a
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
    if (slot >= MAX_CONTACTS) return 0;
    return conversation_has(slot) || memchr(owners, 0, MAX_CHATS) != 0;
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
    uint8_t chat = chat_of(slot), row;
    if (chat == MAX_CHATS) return "";
    row = (conversation_states[chat].history_head + index) & (HISTORY_ROWS - 1);
    return conversation_history_read((uint16_t)chat * HISTORY_ROWS + row);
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

#ifdef OUIJA_HOST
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
#else
OUIJA_STATIC_ASSERT(append_layout, offsetof(ConversationState, history_count) == 3 &&
    offsetof(ConversationState, history_head) == 4 && offsetof(ConversationState, scroll) == 5 &&
    HISTORY_ROWS == 128 && CHAT_ROWS == 12 && CONVERSATION_SAVE_FAILED == 0);
static uint8_t append(uint8_t slot, const char *text) __naked __z88dk_callee
{
    (void)slot; (void)text;
    __asm
        pop hl
        dec sp
        pop af                      ; A = slot
        pop de                      ; DE = text
        push hl
        ld c,a
        push de
        push bc
        ld l,c
        call _state_at
        pop bc                      ; C = slot
        inc hl
        inc hl
        inc hl                      ; HL = history_count
        ld a,(hl)
        inc hl
        add a,(hl)
        and 127
        ld b,a                      ; B = the row written
        dec hl
        pop de
        push hl
        push bc
        push de
        push bc                     ; row_key(slot, row)
        call _row_key
        push hl
        call _conversation_history_write
        ld a,l
        pop bc
        pop hl
        or a
        jr nz,ap_stored
        ld l,a                      ; CONVERSATION_SAVE_FAILED
        call _conversation_notice
        ld l,128
        ret
    ap_stored:
        ld a,(hl)
        cp 128
        jr z,ap_full
        inc (hl)
        jr ap_scroll
    ap_full:                        ; the oldest row gives its place
        inc hl
        ld a,(hl)
        inc a
        and 127
        ld (hl),a
        dec hl
        ld de,(_pending_id)
        ld a,d
        or e
        jr z,ap_scroll
        ld a,(_pending_contact)
        cp c
        jr nz,ap_scroll
        ld a,(_pending_row)
        cp b
        jr nz,ap_scroll
        ld a,128                    ; the pending row itself was overwritten
        ld (_pending_row),a
    ap_scroll:
        ld a,(hl)
        inc hl
        inc hl                      ; HL = scroll
        ld e,(hl)
        inc e
        dec e
        jr z,ap_done
        sub 12
        jr c,ap_redraw
        ld d,a
        ld a,e
        cp d
        jr nc,ap_redraw
        inc (hl)                    ; the window keeps its rows
        jr ap_done
    ap_redraw:
        push bc
        ld l,c
        call _conversation_redraw
        pop bc
    ap_done:
        ld l,b
        ret
    __endasm;
}
#endif

/* SpecTalkZX rule: break at the last space, hard-cut a long word. History keeps 6 bits a
   character, so the row takes each one as it will be read back: 0x60 and above drop 0x20. */
#ifdef OUIJA_HOST
static const char *wrap_row(const char *text, char kind, uint8_t width)
{
    uint8_t n = 0, space = 0, i;
    while (text[n] && n < width) { if (text[n] == ' ') space = n; n++; }
    if (text[n] && text[n] != ' ' && space) n = space;
    row[0] = kind; row[1] = ' ';
    for (i = 0; i < n; ++i) row[i + 2] = (char)((uint8_t)text[i] < 0x60 ? text[i] : text[i] - 0x20);
    row[n + 2] = 0;
    for (text += n; *text == ' '; ++text) {}
    return text;
}
#else
static const char *wrap_row(const char *text, char kind, uint8_t width) __naked
{
    (void)text; (void)kind; (void)width;
    __asm
        ld hl,2
        add hl,sp
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = text
        inc hl
        ld a,(hl)                   ; kind
        inc hl
        ld c,(hl)                   ; C = width
        ex de,hl
        push hl
        ld e,a                      ; E = kind
        ld b,0                      ; B = characters taken, D = the last space among them
        ld d,b
    wr_cell:
        ld a,b
        cp c
        jr nc,wr_cut
        ld a,(hl)
        or a
        jr z,wr_cut
        cp 0x20
        jr nz,wr_step
        ld d,b
    wr_step:
        inc hl
        inc b
        jr wr_cell
    wr_cut:
        ld a,(hl)
        or a
        jr z,wr_copy
        cp 0x20
        jr z,wr_copy
        ld a,d
        or a
        jr z,wr_copy                ; a long word is cut
        ld b,d
    wr_copy:
        ld hl,_row
        ld (hl),e
        inc hl
        ld (hl),0x20
        inc hl
        ex de,hl                    ; DE = the text of the row
        pop hl
        inc b
        jr wr_more
    wr_char:
        ld a,(hl)
        cp 0x60
        jr c,wr_put
        sub 0x20
    wr_put:
        ld (de),a
        inc hl
        inc de
    wr_more:
        djnz wr_char
        xor a
        ld (de),a
    wr_spaces:
        ld a,(hl)
        cp 0x20
        ret nz
        inc hl
        jr wr_spaces
    __endasm;
}
#endif

#ifdef OUIJA_HOST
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
#else
OUIJA_STATIC_ASSERT(store_rows, ROW_IN_FIRST == 62 && ROW_IN_NEXT == 105 && ROW_OUT_NEXT == 111 && ROW_FIRST_CELLS == 38u &&
    ROW_LABEL_MAX == 12u && ROW_SELF_CELLS == 35u && CHAT_WIDTH == 40 && HISTORY_ROWS == 128);
/* The message a call is storing: it never runs inside itself. */
static const char *sm_text, *sm_p;
static uint8_t *sm_offset;
static uint8_t sm_slot, sm_marker, sm_next, sm_first, sm_showing, sm_screen;
/* Rows from *offset on; *offset advances with each row kept, so a failed save resumes there. */
static uint8_t store_message(uint8_t slot, const char *text, uint8_t *offset, char marker) __naked __z88dk_callee
{
    (void)slot; (void)text; (void)offset; (void)marker;
    __asm
        pop hl
        dec sp
        pop af
        ld (_sm_slot),a
        pop de
        ld (_sm_text),de
        pop bc
        ld (_sm_offset),bc
        dec sp
        pop af
        push hl
        ld (_sm_marker),a
        ld a,(bc)
        ld l,a
        ld h,0
        add hl,de
        ld (_sm_p),hl
        ld a,(_sm_slot)
        ld l,a
        call _conversation_visible
        ld a,l
        ld (_sm_showing),a
        ld a,(_sm_slot)
        ld l,a
        call _conversation_peer_name
        ld b,0
    sm_name:
        ld a,(hl)
        or a
        jr z,sm_named
        inc hl
        inc b
        jr sm_name
    sm_named:
        ld a,(_sm_marker)
        cp 62
        ld hl,0x236f                ; own message: 35 cells, then o rows
        jr nz,sm_widths
        ld a,b
        cp 13
        jr c,sm_label
        ld a,12
    sm_label:
        neg
        add a,38
        ld h,a
        ld l,105                    ; received: what the name leaves of 38 cells, then i rows
    sm_widths:
        ld a,h
        ld (_sm_first),a
        ld a,l
        ld (_sm_next),a
        ld a,(_sm_showing)
        or a
        jr z,sm_store
        ld hl,(_sm_p)               ; count only the uncommitted tail: screen room once
        ld c,0
    sm_count:
        ld a,(hl)
        or a
        jr z,sm_room
        push bc
        ld de,(_sm_text)
        ld b,40
        ld a,l
        cp e
        jr nz,sm_wide
        ld a,h
        cp d
        jr nz,sm_wide
        ld a,(_sm_first)
        ld b,a
    sm_wide:
        ld c,0
        push bc
        push hl
        call _wrap_row
        pop bc
        pop bc
        pop bc
        inc c
        jr sm_count
    sm_room:
        ld l,c
        call _conversation_room
        ld a,l
        ld (_sm_screen),a
    sm_store:
        ld hl,(_sm_p)
        ld a,(hl)
        or a
        jr z,sm_done
        ld de,(_sm_offset)
        ld a,(de)
        or a
        ld a,(_sm_marker)
        ld c,a
        ld a,(_sm_first)
        ld b,a
        jr z,sm_row
        ld a,(_sm_next)
        ld c,a
        ld b,40
    sm_row:
        push bc
        push hl
        call _wrap_row
        pop bc
        pop bc
        push hl                     ; the rest of the message
        ld hl,_row
        push hl
        ld a,(_sm_slot)
        push af
        inc sp
        call _append
        ld a,l
        cp 128
        jr nz,sm_kept
        pop hl
        ld a,(_sm_showing)
        or a
        ld a,(_sm_slot)
        ld l,a
        call nz,_conversation_redraw
        ld l,0
        ret
    sm_kept:
        ld a,(_sm_showing)
        or a
        jr z,sm_next_row
        ld hl,_row
        push hl
        ld hl,_sm_screen
        ld a,(hl)
        inc (hl)
        push af
        inc sp
        call _conversation_row
    sm_next_row:
        pop hl
        ld (_sm_p),hl
        ld de,(_sm_text)
        or a
        sbc hl,de
        ld a,l
        ld hl,(_sm_offset)
        ld (hl),a
        jr sm_store
    sm_done:
        ld l,1
        ret
    __endasm;
}
#endif

void conversation_reset_receive(uint8_t slot) __z88dk_fastcall
{
    receive_at(slot)->seq = 0;
}

#ifdef OUIJA_HOST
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
#else
OUIJA_STATIC_ASSERT(receiving_layout, sizeof(Receiving) == 4 && offsetof(Receiving, offset) == 2 &&
    offsetof(Receiving, length) == 3 && ROW_IN_FIRST == 62);
/* Frame: the slot, seq and text under the return address. */
uint8_t conversation_receive(uint8_t slot, uint16_t seq, const char *text) __naked __z88dk_callee
{
    (void)slot; (void)seq; (void)text;
    __asm
        pop hl
        dec sp
        pop af                      ; A = slot
        pop de                      ; seq
        pop bc                      ; text
        push hl
        push bc                     ; +4 text
        push de                     ; +2 seq
        push af                     ; +1 slot
        ld l,a
        call _chat_of
        ld a,l
        cp 12
        jp nc,cr_fail               ; messages arrive over a link, and a link needs a chat
        add a,a
        add a,a
        ld e,a
        ld d,0
        ld hl,_receiving
        add hl,de
        push hl                     ; r
        ld hl,6
        add hl,sp
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a
        ld b,0                      ; B = its length, as uint8_t
    cr_length:
        ld a,(hl)
        or a
        jr z,cr_counted
        inc hl
        inc b
        jr cr_length
    cr_counted:
        pop hl
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = r->seq, HL = r + 1
        push hl
        ld hl,4
        add hl,sp
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a                      ; HL = seq
        ld a,d
        or e
        jr z,cr_same
        ld a,l
        sub e
        ld a,h
        sbc a,d
        jr c,cr_fail_r              ; older than the message under way
    cr_same:
        ld a,l
        cp e
        jr nz,cr_new
        ld a,h
        cp d
        jr nz,cr_new
        pop hl
        inc hl
        inc hl
        ld a,(hl)                   ; the same message must keep its length
        cp b
        jr nz,cr_fail
        dec hl
        jr cr_store
    cr_new:
        ex de,hl
        pop hl
        ld (hl),d
        dec hl
        ld (hl),e
        inc hl
        inc hl
        ld (hl),0                   ; offset
        inc hl
        ld (hl),b                   ; length
        dec hl
    cr_store:                       ; HL = &r->offset: resume after the last stored row
        push hl
        ld a,62                     ; ROW_IN_FIRST
        push af
        inc sp
        push hl
        ld hl,9
        add hl,sp
        ld e,(hl)
        inc hl
        ld d,(hl)
        push de
        ld hl,8
        add hl,sp
        ld a,(hl)
        push af
        inc sp
        call _store_message
        pop de                      ; &r->offset
        ld a,l
        or a
        jr nz,cr_stored
        ld a,(de)
        or a
        jr nz,cr_fail
        dec de
        ld (de),a
        dec de
        ld (de),a                   ; seq = 0
        jr cr_fail
    cr_stored:
        xor a
        dec de
        ld (de),a
        dec de
        ld (de),a                   ; seq = 0
        pop af                      ; A = slot
        pop hl
        pop hl
        ld c,a
        push bc
        ld l,a
        call _conversation_visible
        pop bc
        ld a,l
        or a
        jr nz,cr_one
        push bc
        ld l,c
        call _state_at
        ld a,(hl)                   ; unread
        cp 99
        jr nc,cr_arrived
        inc (hl)
    cr_arrived:
        pop bc
        ld l,c
        call _conversation_arrived
    cr_one:
        ld l,1
        ret
    cr_fail_r:
        pop hl
    cr_fail:
        pop af
        pop hl
        pop hl
        ld l,0
        ret
    __endasm;
}
#endif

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

#ifdef OUIJA_HOST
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
    conversation_sent(slot);
}
#else
OUIJA_STATIC_ASSERT(send_values, ROW_OUT_PENDING == 63 && ROW_OUT_FAILED == 33 && CONVERSATION_WAIT_ACK == 2 &&
    CONVERSATION_PARTIAL == 3 && CONVERSATION_SEND_FAILED == 4 && LOW_RAM_PENDING == 0x5B79u &&
    offsetof(ConversationState, history_count) == 3 && offsetof(ConversationState, history_head) == 4);
/* B = the chat, C = the slot; the state offset waits on the stack. */
void conversation_send(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld c,l
        push bc
        call _chat_of
        pop bc
        ld a,l
        cp 12
        ret nc
        ld b,a
        ld hl,(_pending_id)
        ld a,h
        or l
        ld l,2                      ; CONVERSATION_WAIT_ACK
        jp nz,_conversation_notice
        ld a,b
        add a,a
        add a,a
        ld e,a
        ld d,0
        ld hl,_receiving
        add hl,de
        ld a,(hl)
        inc hl
        or (hl)
        ld l,3                      ; CONVERSATION_PARTIAL
        jp nz,_conversation_notice
        ld hl,(_next_id)
        inc hl
        ld (_next_id),hl
        ld a,h
        or l
        jp z,_conversation_renew
        ld a,c
        ld (_pending_contact),a
        ld a,b
        add a,a
        add a,b
        add a,a
        ld e,a                      ; DE = chat * 6
        ld hl,_conversation_states+3
        add hl,de
        ld a,(hl)                   ; history_count
        inc hl
        add a,(hl)                  ; history_head
        and 127
        ld (_pending_row),a
        push de
        push bc
        ld l,c
        call _conversation_draft
        ld de,0x5B79                ; pending_text: free, as no send is pending
    cv_copy:
        ld a,(hl)
        ld (de),a
        inc hl
        inc de
        or a
        jr nz,cv_copy
        pop bc
        push bc
        ld hl,0
        push hl                     ; offset
        add hl,sp
        ld a,63                     ; ROW_OUT_PENDING
        push af
        inc sp
        push hl
        ld hl,0x5B79
        push hl
        ld a,c
        push af
        inc sp
        call _store_message
        pop de                      ; E = offset
        pop bc
        ld a,l
        or a
        jr nz,cv_stored
        pop hl
        ld a,e
        or a
        ret z
        ld hl,(_next_id)
        ld (_pending_id),hl
        ld l,33                     ; ROW_OUT_FAILED
        call _delivery
        ld hl,0
        ld (_pending_id),hl
        ret
    cv_stored:
        ld hl,(_next_id)
        ld (_pending_id),hl
        ld hl,1500
        ld (_pending_ticks),hl
        push bc
        ld hl,0x5B79
        push hl
        ld hl,(_next_id)
        push hl
        ld a,c
        push af
        inc sp
        call _conversation_transmit
        pop bc
        pop de
        ld a,l
        or a
        jr nz,cv_sent
        call _conversation_failed
        ld l,4                      ; CONVERSATION_SEND_FAILED
        jp _conversation_notice
    cv_sent:
        ld hl,_conversation_states+1
        add hl,de
        xor a
        ld (hl),a                   ; draft_len
        inc hl
        ld (hl),a                   ; cursor
        ld l,c
        jp _conversation_sent
    __endasm;
}
#endif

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
    } else if (key >= 32 && key <= 126 && len < DRAFT_MAX) {
        memmove(text + cur + 1, text + cur, len - cur + 1);
        text[cur++] = key;
        c->draft_len = ++len;
    } else return 0;
    c->cursor = cur;
    return 1;
}
#else
OUIJA_STATIC_ASSERT(editor_layout, sizeof(ConversationState) == 6 && DRAFT_MAX == 118 && DRAFT_MAX <= TEXT_MAX && MAX_CHATS == 12 && MAX_CONTACTS == 128);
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
        cp DRAFT_MAX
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
