/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "app.h"
#include "view.h"
#include "net.h"
#include "ui.h"
#include "history.h"
#include "contacts.h"
#include "conversation.h"
#include "conversation_ports.h"
#include "roster_prefs.h"
#include "saved.h"
#include "session_events.h"
#include "link_events.h"
#include <string.h>

uint8_t connected, selected, view;
uint8_t dirty_row = 255;
uint8_t saved_list, saved_index;
char dirty_mark;
static uint8_t last_unread, prev_view;
#define row conversation_scratch
uint8_t clock_valid, clock_hour, clock_minute, clock_second;
static uint8_t clock_ticks, help_page;
static const char blocks_unsaved[] = "Blocks not saved";
static const char blocked_notice[] = "Blocked (USER > UNBLCK)";
static void close_chat(void);
static void settle(void);

void app_idle(void) { frame_wait(); ui_tick(); }
uint8_t app_is_ready(void) { return connected; }
void app_pump(void) { net_poll(); app_tick(); ui_tick(); }

void conversation_marked(uint8_t slot, uint8_t at, char marker) __z88dk_callee
{
    if (view == slot) {
        dirty_row = at;
        dirty_mark = marker;
        ui_render(UI_CHAT);
        dirty_row = 255;
    }
}

void conversation_input(uint8_t slot) __z88dk_fastcall
{
    if (view == slot) ui_render(UI_INPUT);
}

void conversation_redraw(uint8_t slot) __z88dk_fastcall
{
    if (view == slot) ui_render(UI_CHAT);
}

void app_disconnect(const char *reason) __z88dk_fastcall
{
    connected = 0;
    if (ui_menu_visible) taboption_hide();
    conversation_disconnect();
    contacts_offline();
    if (reason) ui_notify(reason);
    ui_render(UI_LOBBY | UI_STATUS);
}

uint8_t conversation_visible(uint8_t slot) __z88dk_fastcall
{
    return !saved_list && view == slot && !conversation_state(slot)->scroll;
}

#ifdef OUIJA_HOST
/* The cartridge binds these identical ABIs directly in resident_ports.asm. */
void app_notice(const char *message) __z88dk_fastcall { ui_notify(message); }
uint8_t conversation_room(uint8_t count) __z88dk_fastcall { return ui_chat_room(count); }
void conversation_row(uint8_t screen, const char *text) { ui_chat_row(screen, text); }
uint8_t conversation_transmit(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{
    return net_send_message(slot, id, text);
}
void conversation_cancel(void) { net_cancel_send(); }
void app_reset_receive(uint8_t slot) __z88dk_fastcall { conversation_reset_receive(slot); }
void app_receipt(uint8_t slot, uint16_t seq) __z88dk_callee { conversation_receipt(slot, seq); }
#endif
void conversation_renew(void) { net_close(); app_disconnect("Reconnect to renew the session"); }
void conversation_notice(uint8_t notice) __z88dk_fastcall
{
    static const char *const text[] = {
        "Could not save history", "Could not update history", "Wait for the previous ACK",
        "Partial receive; wait or reconnect", "Send failed; draft kept", "No ACK; check before resending"
    };
    ui_notify(text[notice]);
}
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee
{ return connected ? conversation_receive(slot, seq, text) : 0; }
void app_send_failed(const char *reason) __z88dk_fastcall
{ conversation_failed(); if (reason) ui_notify(reason); }

void app_init(void)
{
    contacts_init();
    conversation_init();
    connected = 0;
    saved_list = help_page = 0; saved_index = VIEW_LOBBY;
    view = selected = last_unread = prev_view = dirty_row = VIEW_LOBBY;
    clock_valid = clock_ticks = clock_hour = clock_minute = clock_second = 0;
    ui_init();
    (void)history_init();
    ui_render(UI_ALL);
}

void app_connect(void)
{
    char *scratch;
    net_close();
    app_disconnect(0);
    conversation_new_session();
    scratch = net_identify();
    if (scratch && app_prepare_storage(scratch)) net_connect();
    if (saved_ready(0) && saved_ready(1)) {
        roster_refresh_saved();
        if (view < MAX_CONTACTS && trust[view] == TRUST_BLOCKED) close_chat();
        settle();
    }
}

uint8_t app_prepare_storage(char *scratch) __z88dk_fastcall
{
    if (!saved_load_all(scratch)) {
        app_disconnect("Saved lists unreadable; retry ONLINE"); return 0;
    }
    if (!history_init()) { app_disconnect("Cannot open the XFS history"); return 0; }
    return 1;
}

void app_ready(const char *name) __z88dk_fastcall
{
    contacts_name(name);
    connected = 1;
    if (ui_menu_visible) taboption_hide();
    ui_render(UI_LOBBY | UI_STATUS);
}

uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee
{
    uint8_t changed, slot = contacts_peer(serial, name, online, &changed);
    if (slot == MAX_CONTACTS || !changed) return slot;
    if (changed == 2) roster_restore_slot(slot);
    /* The cursor waits on the first contact; an open menu keeps its target. */
    if (changed == 2 && selected >= MAX_CONTACTS && !ui_menu_visible && contact_listed(slot)) selected = slot;
    ui_render(UI_LOBBY | UI_STATUS);
    return slot;
}

void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    if (slot >= MAX_CONTACTS || !contact_at(slot)->peer.id || state > 2 || online > 1) return;
    if (!online) app_reset_receive(slot);
    if (contacts_state(slot, state, online)) ui_render(UI_LOBBY | UI_STATUS);
}

/* A pairing this client did not start, from a contact not yet accepted. */
/* A requester's chat never opens: its row is selected and Y/N answer on the notice line. */
static uint8_t asking(void) { return selected < MAX_CONTACTS && trust[selected] == TRUST_REQUEST; }

/* At the newest row with nothing unread: the envelope goes. */
static void mark_read(uint8_t slot) __z88dk_fastcall
{
    conversation_read(slot);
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
    contacts_consent(slot, TRUST_REQUEST);
    if (view == slot) close_chat();
    notify_join("Chat request from ", contact_at(slot)->peer.name);
    ui_ask(asking());
    ui_render(UI_LOBBY);
}

void app_request_gone(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS || trust[slot] != TRUST_REQUEST) return;
    contacts_consent(slot, TRUST_NONE);
    app_answer(slot, "'s request expired");
    ui_ask(asking());
    ui_render(UI_LOBBY);
}

void conversation_arrived(uint8_t slot) __z88dk_fastcall
{
    last_unread = slot;
    notify_join("New message from ", conversation_peer_name(slot));
    ui_render(UI_LOBBY | UI_STATUS);
}

void app_time(uint8_t hour, uint8_t minute, uint8_t second) __z88dk_callee
{
    if (hour > 23 || minute > 59 || second > 59) return;
    clock_hour = hour; clock_minute = minute; clock_second = second;
    clock_ticks = 0; clock_valid = 1;
    ui_render(UI_STATUS);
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
    const ConversationState *c = view_chat(slot);
    prev_view = view;
    view = selected = slot;
    if (!c->scroll) mark_read(slot);
    else if (last_unread == slot && !c->unread) last_unread = VIEW_LOBBY;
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
    notify_join(contact_at(slot)->peer.name, text);
}

void app_linked(uint8_t slot) __z88dk_fastcall
{
    if (trust[slot] != TRUST_NONE) return;
    contacts_consent(slot, TRUST_ACCEPTED);
    app_answer(slot, " accepted your request");
    if (selected == slot) select_contact(slot);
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
        if (contact_listed(slot) && contact_at(slot)->chat.unread && slot != view) {
            activate(slot);
            return;
        }
    }
    if (prev_view < MAX_CONTACTS && contact_listed(prev_view)) activate(prev_view);
}

static void scroll_chat(uint8_t down) __z88dk_fastcall
{
    if (view >= MAX_CONTACTS || !conversation_scroll(view, down)) return;
    ui_chat_scroll(!down);
    if (!view_chat(view)->scroll) { mark_read(view); ui_render(UI_LOBBY); }
}

static void saved_first(void)
{
    for (saved_index = 0; saved_index < SAVED_LIMIT; ++saved_index)
        if (saved_entry(saved_list - 1, saved_index)) return;
    saved_index = VIEW_LOBBY;
}

static void saved_close(void)
{
    saved_list = 0;
    if (view < MAX_CONTACTS && !contact_at(view)->chat.scroll) mark_read(view);
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS | UI_LOBBY);
}

static void saved_key(uint8_t key) __z88dk_fastcall
{
    uint8_t i, slot;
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
            if (saved_entry(saved_list - 1, i)) { saved_index = i; break; }
        }
    } else if (key == 13) {
        id = saved_entry(saved_list - 1, saved_index);
        if (!id) return;
        slot = contacts_find(id);
        if (!saved_remove(saved_list - 1, saved_index)) { ui_notify("Saved list not changed"); return; }
        if (slot < MAX_CONTACTS) {
            contacts_saved_removed(slot, saved_list);
            settle();
        }
        saved_first();
        ui_notify(saved_list == 1 ? "Friend removed" : "Contact unblocked");
    } else return;
    ui_render(UI_CHAT | UI_STATUS | UI_LOBBY);
}

void app_key(uint8_t key) __z88dk_fastcall
{
    const Contact *c;
    uint8_t cur, old;
    if (asking()) { /* only Y, N and BREAK answer a selected request */
        /* Y also asks for the link: if the PAIR went before the next reply, our SELECT takes over. */
        if ((key | 32) == 'y') {
            if (saved_list) saved_close();
            contacts_consent(selected, TRUST_ACCEPTED); select_contact(selected); net_request(selected); ui_notify("Accepted");
        }
        else if ((key | 32) == 'n') {
            contacts_consent(selected, TRUST_NONE);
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
    cur = draft_cursor[view];
    if (cur > c->chat.draft_len) cur = c->chat.draft_len;
    old = cur;
    if (key == 13) {
        if (!c->chat.draft_len) return;
        if (!connected || !c->peer.online) ui_notify("Contact offline; draft kept");
        else conversation_send(view);
        return;
    }
    if (!conversation_edit(view, key)) return;
    cur = draft_cursor[view];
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
    if (slot >= MAX_CONTACTS) return;
    conversation_clear(slot);
    mark_read(slot);
    ui_render(UI_CHAT | UI_LOBBY);
}
/* Forget one contact's slot, conversation, draft, reception and link. */
static void drop(uint8_t slot) __z88dk_fastcall
{
    net_forget(slot);
    contacts_forget(slot);
    conversation_forget(slot);
    mark_read(slot);
    if (prev_view == slot) prev_view = VIEW_LOBBY;
}
/* FORGET and BLOCK wait until the target's send settles; MAX_CONTACTS when they cannot act. */
static uint8_t settled_target(void)
{
    if (conversation_busy(selected)) { ui_notify("Wait for the ACK first"); return MAX_CONTACTS; }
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
    if (!roster_save_block(slot, on)) { ui_notify(blocks_unsaved); return; }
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
    if (!connected) { contacts_local_state(state); app_connect(); return; }
    if (net_set_state(state)) {
        contacts_local_state(state);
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
    const Contact *c;
    if (slot >= MAX_CONTACTS) return;
    c = contact_at(slot);
    on = !c->peer.favorite;
    if (!roster_save_favorite(slot, on)) { ui_notify("Favourites not saved"); return; }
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
    conversation_tick();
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
