/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "app.h"
#include "ui.h"
#include "history.h"
#include <string.h>

Contact contacts[MAX_CONTACTS];
/* One call per site: SDCC otherwise expands the 161-byte index multiply at each of them. */
Contact *contact_at(uint8_t slot) __z88dk_fastcall { return contacts + slot; }
char self_name[13];
uint8_t connected, local_state, selected, view;
uint8_t draft_cursor[MAX_CONTACTS], trust[MAX_CONTACTS], dirty_row = 255, favorites_only;
uint8_t saved_list, saved_index;
char dirty_mark;
static uint16_t next_id, pending_id, pending_ticks;
static uint8_t pending_contact, pending_row, last_unread, prev_view;
static char row[64];
/* Retransmission copy: the input line empties as soon as a send starts. */
static char pending_text[TEXT_MAX + 1];
uint8_t clock_valid, clock_hour, clock_minute, clock_second;
static uint8_t clock_ticks, help_page;
static struct { uint16_t seq; uint8_t offset, length; } receiving[MAX_CONTACTS];
static const char default_name[] = "Spectranext";
static const char blocks_unsaved[] = "Blocks not saved";
static const char blocked_notice[] = "Blocked (USER > UNBLCK)";
static void close_chat(void);
static void settle(void);

static void copy_name(char *out, const char *name, const char *fallback)
{
    strncpy(out, name && *name ? name : fallback, 12);
    out[12] = 0;
}

static void delivery(char marker) __z88dk_fastcall
{
    if (pending_id && pending_row < HISTORY_ROWS) {
        uint16_t key = pending_contact * HISTORY_ROWS + pending_row;
        const char *saved = history_read(key);
        if (saved) {
            strcpy(row, saved);
            row[0] = marker;
            if (history_write(key, row)) {
                if (view == pending_contact) {
                    dirty_row = pending_row;
                    dirty_mark = marker;
                    ui_render(UI_CHAT);
                    dirty_row = 255;
                }
                return;
            }
        }
        ui_notify("Could not update history");
    }
}

/* A send ending without ACK returns its text unless a newer draft was started. */
static void restore_pending(void)
{
    Contact *c = contact_at(pending_contact);
    if (!pending_id || c->draft_len) return;
    strcpy(c->draft, pending_text);
    c->draft_len = draft_cursor[pending_contact] = (uint8_t)strlen(pending_text);
    if (view == pending_contact) ui_render(UI_INPUT);
}

void app_disconnect(const char *reason) __z88dk_fastcall
{
    uint8_t i;
    connected = 0;
    if (ui_menu_visible) taboption_hide();
    if (pending_id) { delivery('?'); restore_pending(); }
    pending_id = 0;
    memset(receiving, 0, sizeof receiving);
    for (i = 0; i < MAX_CONTACTS; i++) contact_at(i)->online = 0;
    if (reason) ui_notify(reason);
    ui_render(UI_LOBBY | UI_STATUS);
}

static uint8_t add_row(uint8_t slot, const char *text)
{
    Contact *c = contact_at(slot);
    uint8_t at;
    at = (c->history_head + c->history_count) & (HISTORY_ROWS - 1); /* a full ring: its head */
    if (!history_write(slot * HISTORY_ROWS + at, text)) {
        ui_notify("Could not save history");
        return HISTORY_ROWS;
    }
    if (c->history_count == HISTORY_ROWS) {
        c->history_head = (c->history_head + 1) & (HISTORY_ROWS - 1);
        if (pending_id && slot == pending_contact && at == pending_row) pending_row = HISTORY_ROWS;
    } else {
        c->history_count++;
    }
    if (c->scroll) {
        if (c->scroll < c->history_count - CHAT_ROWS) c->scroll++;
        else if (view == slot) ui_render(UI_CHAT);
    }
    return at;
}

/* SpecTalkZX wrapping rule: break at the last space; hard-cut a long word. Builds the
   next row of text in row; returns where the row after it starts. */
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

static uint8_t message(uint8_t slot, const char *text, uint8_t *offset, char marker)
{
    const char *p = text + *offset, *next;
    uint8_t showing = !saved_list && view == slot && !contact_at(slot)->scroll;
    uint8_t count = 0, screen = 0;
    uint8_t first_width = marker == '>' ? 38 - (uint8_t)strlen(contact_at(slot)->name) : 35;
    char continuation = marker == '>' ? 'i' : 'o';
    /* Prefixes consume the first row; every continuation has 40 columns. Make room once,
       including a resumed receive whose first rows were already committed. */
    if (showing) {
        for (next = p; *next; next = wrap_row(next, 0, next == text ? first_width : CHAT_WIDTH)) ++count;
        screen = ui_chat_room(count);
    }
    while (*p) {
        next = wrap_row(p, *offset ? continuation : marker, *offset ? CHAT_WIDTH : first_width);
        if (add_row(slot, row) == HISTORY_ROWS) {
            if (showing) ui_render(UI_CHAT); /* the room was made for rows not saved */
            return 0;
        }
        if (showing) ui_chat_row(screen++, row);
        p = next;
        *offset = (uint8_t)(p - text);
    }
    return 1;
}

void app_init(void)
{
    memset(contacts, 0, sizeof contacts);
    memset(receiving, 0, sizeof receiving);
    memset(draft_cursor, 0, sizeof draft_cursor);
    memset(trust, 0, sizeof trust);
    strcpy(self_name, default_name);
    connected = local_state = favorites_only = 0;
    saved_list = help_page = 0; saved_index = VIEW_LOBBY;
    view = selected = last_unread = prev_view = dirty_row = VIEW_LOBBY;
    next_id = pending_id = 0;
    clock_valid = clock_ticks = clock_hour = clock_minute = clock_second = 0;
    ui_init();
    (void)history_init();
    ui_render(UI_ALL);
}

void app_connect(void)
{
    uint8_t i;
    Contact *c;
    net_close();
    app_disconnect(0);
    next_id = 0;
    net_connect();
    if (net_saved_ready(0) && net_saved_ready(1)) {
        for (i = 0; i < MAX_CONTACTS; ++i) {
            c = contact_at(i);
            if (!c->id) continue;
            c->favorite = net_is_favorite(c->serial);
            if (net_is_blocked(c->serial)) trust[i] = TRUST_BLOCKED;
            else if (trust[i] == TRUST_BLOCKED) trust[i] = c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
            else if (c->favorite) trust[i] = TRUST_ACCEPTED;
        }
        if (view < MAX_CONTACTS && trust[view] == TRUST_BLOCKED) close_chat();
        settle();
    }
}

void app_ready(const char *name) __z88dk_fastcall
{
    copy_name(self_name, name, default_name);
    connected = 1;
    if (ui_menu_visible) taboption_hide();
    ui_render(UI_LOBBY | UI_STATUS);
}

uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee
{
    uint8_t i, slot = MAX_CONTACTS;
    Contact *c;
    /* match_api accepts only 16 lowercase hex digits; this guards Contact.serial. */
    if (!serial || online > 1 || strlen(serial) != 16) return MAX_CONTACTS;
    for (i = 0; i < MAX_CONTACTS; i++) {
        if (!contact_at(i)->id) { if (slot == MAX_CONTACTS) slot = i; }
        else if (!strcmp(contact_at(i)->serial, serial)) { slot = i; break; }
    }
    if (slot == MAX_CONTACTS) return slot;
    c = contact_at(slot);
    copy_name(row, name, serial);
    if (!c->id) {
        c->id = slot + 1;
        strcpy(c->serial, serial);
        c->favorite = net_is_favorite(serial) != 0;
        trust[slot] = net_is_blocked(serial) ? TRUST_BLOCKED : c->favorite ? TRUST_ACCEPTED : TRUST_NONE;
        /* The cursor waits on the first contact; an open menu keeps its target. */
        if (selected >= MAX_CONTACTS && !ui_menu_visible && contact_listed(slot)) selected = slot;
    } else if (!strcmp(c->name, row) && c->online == online) return slot;
    strcpy(c->name, row);
    c->online = online;
    ui_render(UI_LOBBY | UI_STATUS);
    return slot;
}

void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    Contact *c = contact_at(slot);
    if (slot >= MAX_CONTACTS || !c->id || state > 2 || online > 1) return;
    if (!online) app_reset_receive(slot);
    if (c->state != state || c->online != online) {
        c->state = state;
        c->online = online;
        ui_render(UI_LOBBY | UI_STATUS);
    }
}

/* A pairing this client did not start, from a contact not yet accepted. */
/* A requester's chat never opens: its row is selected and Y/N answer on the notice line. */
static uint8_t asking(void) { return selected < MAX_CONTACTS && trust[selected] == TRUST_REQUEST; }

/* At the newest row with nothing unread: the envelope goes. */
static void mark_read(uint8_t slot) __z88dk_fastcall
{
    Contact *c = contact_at(slot);
    c->scroll = c->unread = 0;
    if (last_unread == slot) last_unread = VIEW_LOBBY;
}

static void close_chat(void)
{
    view = VIEW_LOBBY;
    ui_render(UI_STATUS | UI_CHAT | UI_INPUT);
}

static void notify_join(const char *a, const char *b) __z88dk_callee
{
    strcpy(row, a);
    strcpy(row + strlen(a), b);
    ui_notify(row);
}

void app_request(uint8_t slot) __z88dk_fastcall
{
    trust[slot] = TRUST_REQUEST;
    if (view == slot) close_chat();
    notify_join("Chat request from ", contact_at(slot)->name);
    ui_ask(asking());
    ui_render(UI_LOBBY);
}

void app_request_gone(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS || trust[slot] != TRUST_REQUEST) return;
    trust[slot] = TRUST_NONE;
    app_answer(slot, "'s request expired");
    ui_ask(asking());
    ui_render(UI_LOBBY);
}

void app_reset_receive(uint8_t slot) __z88dk_fastcall
{
    if (slot < MAX_CONTACTS) receiving[slot].seq = 0;
}

uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee
{
    Contact *c = contact_at(slot);
    uint8_t n;
    if (!connected) return 0;
    n = strlen(text);
    if (receiving[slot].seq && seq < receiving[slot].seq) return 0;
    if (receiving[slot].seq != seq) {
        receiving[slot].seq = seq;
        receiving[slot].offset = 0;
        receiving[slot].length = n;
    } else if (receiving[slot].length != n) return 0;
    /* Resume after the last stored row; the transport ACKs only full messages. */
    if (!message(slot, text, &receiving[slot].offset, '>')) {
        if (!receiving[slot].offset) receiving[slot].seq = 0;
        return 0;
    }
    receiving[slot].seq = 0;
    if (saved_list || view != slot || c->scroll) {
        if (c->unread < 99) c->unread++;
        last_unread = slot;
        notify_join("New message from ", c->name);
        ui_render(UI_LOBBY | UI_STATUS);
    }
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
    if (reason) ui_notify(reason);
}

void app_time(uint8_t hour, uint8_t minute, uint8_t second) __z88dk_callee
{
    if (hour > 23 || minute > 59 || second > 59) return;
    clock_hour = hour; clock_minute = minute; clock_second = second;
    clock_ticks = 0; clock_valid = 1;
    ui_render(UI_STATUS);
}

static void send_draft(void)
{
    Contact *c = contact_at(view);
    uint8_t offset = 0;
    if (!c->draft_len) return;
    if (!connected || !c->online) { ui_notify("Contact offline; draft kept"); return; }
    if (pending_id) { ui_notify("Wait for the previous ACK"); return; }
    if (receiving[view].seq) { ui_notify("Partial receive; wait or reconnect"); return; }
    if (++next_id == 0) { net_close(); app_disconnect("Reconnect to renew the session"); return; }
    pending_contact = view;
    pending_row = (c->history_head + c->history_count) & (HISTORY_ROWS - 1);
    if (!message(view, c->draft, &offset, '?')) {
        if (offset) { pending_id = next_id; delivery('!'); pending_id = 0; }
        return;
    }
    pending_id = next_id;
    pending_ticks = 1500;
    strcpy(pending_text, c->draft);
    if (!net_send_message(view, next_id, pending_text)) {
        app_send_failed("Send failed; draft kept");
        return;
    }
    c->draft[0] = 0;
    c->draft_len = draft_cursor[view] = 0;
    ui_render(UI_INPUT);
}

/* The cursor only points; a requester's row asks on the notice line. */
static void point(uint8_t slot) __z88dk_fastcall
{
    selected = slot;
    ui_render(UI_LOBBY);
    ui_ask(asking());
}

static void select_contact(uint8_t slot) __z88dk_fastcall
{
    Contact *c = contact_at(slot);
    prev_view = view;
    view = selected = slot;
    if (!c->scroll) c->unread = 0;
    if (last_unread == slot && !c->unread) last_unread = VIEW_LOBBY;
    ui_render(UI_LOBBY | UI_STATUS | UI_CHAT | UI_INPUT); ui_ask(0);
}

/* ENTER on a row. A request carries no message: an accepted contact's chat opens at once and
   its link comes up behind it; anyone else's chat opens when they accept. */
static void activate(uint8_t slot) __z88dk_fastcall
{
    uint8_t t = trust[slot];
    point(slot);
    if (t == TRUST_BLOCKED) ui_notify(blocked_notice);
    else if (t == TRUST_ACCEPTED) { select_contact(slot); net_request(slot); }
    else if (t == TRUST_NONE) ui_notify(net_request(slot) ? "Chat request sent" : "Chat request not sent");
}

void app_answer(uint8_t slot, const char *text) __z88dk_callee
{
    notify_join(contact_at(slot)->name, text);
}

void app_linked(uint8_t slot) __z88dk_fastcall
{
    if (trust[slot] != TRUST_NONE) return;
    trust[slot] = TRUST_ACCEPTED;
    app_answer(slot, " accepted your request");
    if (selected == slot) select_contact(slot);
}

uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{
    Contact *c = contact_at(slot);
    return c->id && (!favorites_only || c->favorite);
}

/* The lobby rows follow slot order, so moving by slot skips hidden contacts. */
static void move_contact(uint8_t down) __z88dk_fastcall
{
    uint8_t slot = selected < MAX_CONTACTS ? selected : down ? 255 : MAX_CONTACTS;
    for (;;) {
        slot += down ? 1 : 255;
        if (slot >= MAX_CONTACTS) return;
        if (contact_listed(slot)) { point(slot); return; }
    }
}

/* After the list changes: a chat no longer listed closes, and a cursor whose row left returns
   to the open chat or the first listed row. */
static void settle(void)
{
    uint8_t i;
    if (view < MAX_CONTACTS && !contact_listed(view)) close_chat();
    i = selected;
    if (i >= MAX_CONTACTS || !contact_listed(i)) {
        i = view;
        if (i >= MAX_CONTACTS) for (i = 0; i < MAX_CONTACTS && !contact_listed(i); ++i);
        if (i >= MAX_CONTACTS) i = VIEW_LOBBY;
    }
    point(i);
    ui_render(UI_STATUS);
}

static void fast_reply(void)
{
    uint8_t i, slot = last_unread < MAX_CONTACTS ? last_unread : 0;
    for (i = 0; i < MAX_CONTACTS; ++i, slot = (slot + 1) & (MAX_CONTACTS - 1)) {
        if (contact_listed(slot) && contact_at(slot)->unread && slot != view) {
            activate(slot);
            return;
        }
    }
    if (prev_view < MAX_CONTACTS && contact_listed(prev_view)) activate(prev_view);
}

static void scroll_chat(uint8_t down) __z88dk_fastcall
{
    Contact *c;
    uint8_t limit;
    if (view >= MAX_CONTACTS) return;
    c = contact_at(view);
    limit = c->history_count > CHAT_ROWS ? c->history_count - CHAT_ROWS : 0;
    if (down) { if (!c->scroll) return; --c->scroll; }
    else { if (c->scroll >= limit) return; ++c->scroll; }
    ui_chat_scroll(!down);
    if (!c->scroll) { mark_read(view); ui_render(UI_LOBBY); }
}

static void saved_first(void)
{
    for (saved_index = 0; saved_index < SAVED_LIMIT; ++saved_index)
        if (net_saved_entry(saved_list - 1, saved_index)) return;
    saved_index = VIEW_LOBBY;
}

static void saved_close(void)
{
    saved_list = 0;
    if (view < MAX_CONTACTS && !contact_at(view)->scroll) mark_read(view);
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS | UI_LOBBY);
}

static void saved_key(uint8_t key) __z88dk_fastcall
{
    uint8_t i, slot = MAX_CONTACTS;
    const char *id;
    if (key == 3 || key == 27) { saved_close(); return; }
    if (key == 6 || key == 8 || key == 9) {
        saved_list = 3 - saved_list; saved_first();
    } else if (key == 10 || key == 11) {
        i = saved_index;
        if (i >= SAVED_LIMIT) return;
        for (;;) {
            i += key == 10 ? 1 : 255;
            if (i >= SAVED_LIMIT) return;
            if (net_saved_entry(saved_list - 1, i)) { saved_index = i; break; }
        }
    } else if (key == 13) {
        id = net_saved_entry(saved_list - 1, saved_index);
        if (!id) return;
        for (i = 0; i < MAX_CONTACTS; ++i)
            if (contact_at(i)->id && !strcmp(contact_at(i)->serial, id)) { slot = i; break; }
        if (!net_saved_remove(saved_list - 1, saved_index)) { ui_notify("Saved list not changed"); return; }
        if (slot < MAX_CONTACTS) {
            if (saved_list == 1) contact_at(slot)->favorite = 0;
            else trust[slot] = contact_at(slot)->favorite ? TRUST_ACCEPTED : TRUST_NONE;
            settle();
        }
        saved_first();
        ui_notify(saved_list == 1 ? "Friend removed" : "Contact unblocked");
    } else return;
    ui_render(UI_CHAT | UI_STATUS | UI_LOBBY);
}

void app_key(uint8_t key) __z88dk_fastcall
{
    Contact *c;
    uint8_t cur, len, old;
    if (asking()) { /* only Y, N and BREAK answer a selected request */
        /* Y also asks for the link: if the PAIR went before the next reply, our SELECT takes over. */
        if ((key | 32) == 'y') {
            if (saved_list) saved_close();
            trust[selected] = TRUST_ACCEPTED; select_contact(selected); net_request(selected); ui_notify("Accepted");
        }
        else if ((key | 32) == 'n') {
            trust[selected] = TRUST_NONE;
            net_reject(selected);
            ui_ask(0); ui_notify("Request rejected");
            ui_render(UI_LOBBY);
        } else if (key == 3) point(view);
        return;
    }
    if (saved_list) {
        if (key != 7) { saved_key(key); return; }
        saved_close();
    }
    if (ui_menu_key(key)) return;
    if (key == 11 || key == 10) { move_contact(key == 10); return; }
    if (key == 6) { fast_reply(); return; }
    if (key == 128 || key == 131) { scroll_chat(0); return; }
    if (key == 129 || key == 132) { scroll_chat(1); return; }
    if (key == 130 || key == 133) { app_menu_open(); return; }
    if (key == 13 && selected != view) { activate(selected); return; }
    if (view >= MAX_CONTACTS) return;
    if (selected != view) point(view); /* typing goes to the open chat: so does the cursor */
    c = contact_at(view);
    len = c->draft_len;
    cur = draft_cursor[view];
    if (cur > len) cur = len;
    old = cur;
    if (key == 13) { send_draft(); return; }
    if (key == 8) {
        if (!cur) return;
        --cur;
    } else if (key == 9) {
        if (cur >= len) return;
        ++cur;
    } else if (key == 12) {
        if (!cur) return;
        --cur;
        c->draft_len = --len;
        memmove(c->draft + cur, c->draft + cur + 1, len - cur + 1);
    } else if (key >= 32 && key <= 126 && len < TEXT_MAX) {
        memmove(c->draft + cur + 1, c->draft + cur, len - cur + 1);
        c->draft[cur++] = key;
        c->draft_len = ++len;
    } else return;
    draft_cursor[view] = cur;
    /* Nothing before the edit or the cursor changes; a cursor move leaves the text in place. */
    input_from = old < cur ? old : cur;
    if (key == 8 || key == 9) input_to = (old > cur ? old : cur) + 1;
    ui_render(UI_INPUT);
}

void app_menu_open(void)
{
    if (view < MAX_CONTACTS) { mark_read(view); ui_render(UI_CHAT | UI_LOBBY); }
}
void app_menu_clear(void)
{
    uint8_t slot = selected;
    Contact *c;
    if (slot >= MAX_CONTACTS) return;
    c = contact_at(slot);
    if (pending_id && pending_contact == slot) pending_row = HISTORY_ROWS;
    c->history_count = c->history_head = 0;
    app_reset_receive(slot);
    mark_read(slot);
    ui_render(UI_CHAT | UI_LOBBY);
}
/* Forget one contact's slot, conversation, draft, reception and link. */
static void drop(uint8_t slot) __z88dk_fastcall
{
    net_forget(slot);
    memset(contact_at(slot), 0, sizeof(Contact));
    memset(&receiving[slot], 0, sizeof receiving[slot]);
    draft_cursor[slot] = trust[slot] = 0;
    mark_read(slot);
    if (prev_view == slot) prev_view = VIEW_LOBBY;
}
/* FORGET and BLOCK wait until the target's send settles; MAX_CONTACTS when they cannot act. */
static uint8_t settled_target(void)
{
    if (pending_id && pending_contact == selected) { ui_notify("Wait for the ACK first"); return MAX_CONTACTS; }
    return selected;
}
void app_menu_forget(void)
{
    uint8_t slot = settled_target();
    if (slot >= MAX_CONTACTS) return;
    drop(slot);
    settle();
}
/* BLOCK keeps the row and its history but drops the link and closes its chat. */
void app_menu_block(void)
{
    uint8_t slot = settled_target(), on;
    if (slot >= MAX_CONTACTS) return;
    on = trust[slot] != TRUST_BLOCKED;
    if (!net_set_blocked(slot, on)) { ui_notify(blocks_unsaved); return; }
    trust[slot] = on ? TRUST_BLOCKED : contact_at(slot)->favorite ? TRUST_ACCEPTED : TRUST_NONE;
    if (on) {
        net_forget(slot); app_reset_receive(slot);
        mark_read(slot);
        if (view == slot) close_chat();
        ui_notify(blocked_notice);
    }
    ui_render(UI_LOBBY);
}
void app_menu_theme1(void) { ui_key('1'); }
void app_menu_theme2(void) { ui_key('2'); }
void app_menu_theme3(void) { ui_key('3'); }
void app_menu_theme4(void) { ui_key('4'); }

/* Offline, any state connects and is announced with it (net.c sends local_state). */
static void set_local_state(uint8_t state) __z88dk_fastcall
{
    if (!connected) { local_state = state; app_connect(); return; }
    if (net_set_state(state)) {
        local_state = state;
        ui_render(UI_STATUS | UI_LOBBY);
    }
}

/* ONLINE | DISCNT: DISCNT only when already connected and online. */
void app_menu_state_online(void)
{
    if (connected && !local_state) { net_close(); app_disconnect("Session closed"); return; }
    set_local_state(0);
}
void app_menu_state_away(void) { set_local_state(1); }
void app_menu_state_busy(void) { set_local_state(2); }

/* Favorites are a local file: they persist while offline too. */
void app_menu_favorite(void)
{
    uint8_t slot = selected, on;
    Contact *c;
    if (slot >= MAX_CONTACTS) return;
    c = contact_at(slot);
    on = !c->favorite;
    if (!net_set_favorite(slot, on)) { ui_notify("Favourites not saved"); return; }
    c->favorite = on;
    if (on && trust[slot] != TRUST_BLOCKED) trust[slot] = TRUST_ACCEPTED;
    settle(); /* it may leave the list while only favourites show */
}
void app_menu_filter(void)
{
    favorites_only ^= 1;
    ui_notify(favorites_only ? "Favourites only" : "All contacts");
    settle();
}
void app_menu_config(void)
{
    saved_list = 1; saved_first();
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS);
}
void app_menu_about(void) { ui_notify("OUI-JA!  M. Ignacio Monge  GPL-2.0"); }
void app_menu_help(void)
{
    if (!help_page) ui_notify("HELP 1/3: EDIT menu; ENTER chat/send");
    else if (help_page == 1) ui_notify("HELP 2/3: CS+6/7 peers; CS+5/8 edit");
    else ui_notify("HELP 3/3: CS+3/4 scroll; SS+E live");
    if (++help_page == 3) help_page = 0;
}

void app_tick(void)
{
    if (pending_id && pending_ticks && !--pending_ticks) {
        delivery('?');
        restore_pending();
        pending_id = 0;
        net_cancel_send();
        ui_notify("No ACK; check before resending");
    }
    /* SpecTalkZX advances between time samples at the nominal 50 Hz frame rate. */
    if (clock_valid && ++clock_ticks == 50) {
        clock_ticks = 0;
        if (++clock_second == 60) {
            clock_second = 0;
            if (++clock_minute == 60) { clock_minute = 0; if (++clock_hour == 24) clock_hour = 0; }
        }
        ui_render(UI_STATUS);
    }
}
