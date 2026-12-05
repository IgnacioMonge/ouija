/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "app.h"
#include "view.h"
#include "net.h"
#include "ui.h"
#include "frame.h"
#include "history.h"
#include "contacts.h"
#include "conversation.h"
#include "conversation_ports.h"
#include "roster_prefs.h"
#include "saved.h"
#include "session_events.h"
#include "link_events.h"
#include "memory.h"
#include "messages.h"
#include <string.h>

/* Only this module writes the facts. No header declares app_facts: readers get the const
   alias view_facts (resident_ports.asm) on the cartridge and view_app() on the host. */
AppView app_facts;
enum { FOCUS_EDITOR, FOCUS_CONTACTS, FOCUS_AWAITING_CHAT };
static uint8_t last_unread, prev_view;
static uint8_t menu_contact_lost;
static uint8_t clock_ticks, help_page;
#define blocks_unsaved MSG(BLOCKS_UNSAVED)
#define blocked_notice MSG(BLOCKED)
#define chats_full MSG(CHATS_FULL)
OUIJA_STATIC_ASSERT(chats_full_text, MAX_CHATS == 16);
static void close_chat(void);
static void settle(void);
static uint8_t trust_of(uint8_t slot) __z88dk_fastcall { return contacts_profile(slot)->trust; }
const AppView *view_app(void) { return &app_facts; }
#ifdef OUIJA_HOST
AppView *app_test_session(void) { return &app_facts; }
#endif

void app_idle(void) { frame_wait(); ui_tick(); }
uint8_t app_is_ready(void) { return app_facts.connected; }
/* The connection card occupies the empty chat panel until MATCH accepts the session. */
static void render_connection(uint8_t flags) __z88dk_fastcall
{
    if (app_facts.open == VIEW_LOBBY && !app_facts.saved_list) flags |= UI_CHAT;
    ui_render(flags | UI_STATUS);
}
void app_lobby_phase(uint8_t phase) __z88dk_fastcall
{
    if (app_facts.lobby_phase == phase) return;
    app_facts.lobby_phase = phase;
    render_connection(0);
}
/* Lobby news from the network repaints once per frame, however many rows it touched. */
static uint8_t pending;
static void later(uint8_t flags) __z88dk_fastcall { pending |= flags; }
void app_flush(void)
{
    if (pending) { ui_render(pending); pending = 0; }
}
void app_pump(void) { net_poll(); app_tick(); app_flush(); ui_tick(); }

void app_reset_receive(uint8_t slot) __z88dk_fastcall
{
    if (contacts_set_linked(slot, 0)) later(UI_LOBBY);
    conversation_reset_receive(slot);
}

void conversation_marked(uint8_t slot, uint8_t at, char marker) __z88dk_callee
{
    if (app_facts.open == slot) ui_chat_mark(at, marker);
}

void conversation_input(uint8_t slot) __z88dk_fastcall
{
    if (app_facts.open == slot) ui_render(UI_INPUT);
}

void conversation_redraw(uint8_t slot) __z88dk_fastcall
{
    if (app_facts.open == slot) ui_render(UI_CHAT);
}

void app_disconnect(const char *reason) __z88dk_fastcall
{
    if (app_facts.roster_focus == FOCUS_AWAITING_CHAT) app_facts.roster_focus = FOCUS_CONTACTS;
    app_facts.connected = 0;
    app_facts.lobby_phase = LOBBY_OFFLINE;
    ui_menu_hide();
    conversation_disconnect();
    contacts_offline();
    if (reason) ui_notify(reason);
    render_connection(UI_LOBBY);
}

uint8_t conversation_visible(uint8_t slot) __z88dk_fastcall
{
    return !app_facts.saved_list && app_facts.open == slot && !conversation_state(slot)->scroll;
}

#ifdef OUIJA_HOST
/* The cartridge binds these identical ABIs directly in resident_ports.asm. */
void app_notice(const char *message) __z88dk_fastcall { ui_notify(message); }
uint8_t conversation_room(uint8_t count) __z88dk_fastcall { return ui_chat_room(count); }
void conversation_row(uint8_t screen, const char *text) __z88dk_callee { ui_chat_row(screen, text); }
uint8_t conversation_transmit(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{
    return net_send_message(slot, id, text);
}
void conversation_cancel(void) { net_cancel_send(); }
void app_receipt(uint8_t slot, uint16_t seq) __z88dk_callee { conversation_receipt(slot, seq); }
#endif
void conversation_renew(void) { net_close(); app_disconnect(MSG(RENEW)); }
void conversation_notice(uint8_t notice) __z88dk_fastcall
{
    static const char *const text[] = {
        MSG(HISTORY_SAVE), MSG(HISTORY_UPDATE), MSG(WAIT_ACK), MSG(PARTIAL), MSG(SEND_FAILED), MSG(NO_ACK)
    };
    ui_notify(text[notice]);
}
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee
{ return app_facts.connected && trust_of(slot) != TRUST_BLOCKED ? conversation_receive(slot, seq, text) : 0; }
void app_send_failed(const char *reason) __z88dk_fastcall
{ conversation_failed(); if (reason) ui_notify(reason); }

void app_init(void)
{
    contacts_init();
    conversation_init();
    app_facts.connected = 0;
    app_facts.lobby_phase = LOBBY_OFFLINE;
    app_facts.saved_list = app_facts.roster_focus = help_page = 0; app_facts.saved_index = VIEW_LOBBY;
    app_facts.open = app_facts.selected = last_unread = prev_view = VIEW_LOBBY;
    app_facts.clock_valid = clock_ticks = app_facts.clock_hour = app_facts.clock_minute = app_facts.clock_second = 0;
    ui_init();
    ui_render(UI_ALL);
}

void app_connect(void)
{
    uint8_t list, index, prepared;
    const char *id;
    net_close();
    app_disconnect(0);
    conversation_new_session();
    app_lobby_phase(LOBBY_CHECKING);
    prepared = net_identify() && app_prepare_storage();
    if (saved_ready(0) && saved_ready(1)) {
        roster_refresh_saved();
        /* Saved people are visible even before their first lobby announcement. A
           known nickname survives reconnect. MATCH will replace the serial on discovery. */
        for (list = 0; list < 2; ++list)
            for (index = 0; index < SAVED_LIMIT; ++index) {
                id = saved_entry(list, index);
                if (id && contacts_find(id) == MAX_CONTACTS) app_peer(id, 0, 0);
            }
        if (app_facts.open < MAX_CONTACTS && trust_of(app_facts.open) == TRUST_BLOCKED) close_chat();
        settle();
    }
    if (prepared) net_connect();
}

uint8_t app_prepare_storage(void)
{
    /* Boot has already reserved the four SRAM pages, which persist across connections. */
    if (!saved_load_all()) {
        app_disconnect(MSG(LISTS_UNREADABLE)); return 0;
    }
    if (!history_init()) { app_disconnect(MSG(NO_HISTORY)); return 0; }
    return 1;
}

/* name is the identity MATCH registered; the v40 screen does not show it. */
void app_ready(const char *name) __z88dk_fastcall
{
    (void)name;
    if (app_facts.connected) {
        app_lobby_phase(LOBBY_READY);
        return;
    }
    app_facts.connected = 1;
    app_facts.lobby_phase = LOBBY_READY;
    ui_menu_hide();
    render_connection(UI_LOBBY);
}

uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee
{
    uint8_t changed, slot = contacts_peer(serial, name, online, &changed);
    if (slot == MAX_CONTACTS || !changed) return slot;
    if (changed == CONTACT_ADDED) roster_restore_slot(slot);
    /* The cursor waits on the first contact; an open menu keeps its target. */
    if (changed == CONTACT_ADDED && app_facts.selected >= MAX_CONTACTS && !ui_menu_shown() && contact_listed(slot)) app_facts.selected = slot;
    later(UI_LOBBY | UI_STATUS |
          (changed == CONTACT_RENAMED && slot == app_facts.open && !app_facts.saved_list ? UI_CHAT : 0));
    return slot;
}

void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    if (slot >= MAX_CONTACTS || !contacts_profile(slot)->id || state > 2 || online > 1) return;
    if (!online) app_reset_receive(slot);
    if (contacts_state(slot, state, online)) later(UI_LOBBY | UI_STATUS);
}

uint8_t app_link_allowed(uint8_t slot) __z88dk_fastcall { return trust_of(slot) != TRUST_BLOCKED && conversation_open(slot); }

/* MATCH lists everyone in each reply, so a row it left out has gone. A row that something
   still needs stays, offline: a link, a request or pairing, a chat, a favourite, a block. */
void app_lobby_complete(void)
{
    uint8_t i, hold, gone = 0;
    const ContactProfile *c;
    for (i = contacts_next_missed(0); i < MAX_CONTACTS; i = contacts_next_missed(i + 1)) {
        /* Only a row the reply left out reads its profile. */
        c = contacts_profile(i);
        if (!c->id) continue;
        hold = net_hold(i);
        if (hold == NET_LINKED) continue;
        if (hold || c->favorite || c->trust == TRUST_BLOCKED || c->trust == TRUST_REQUEST || conversation_has(i)) {
            if (c->online) app_peer_state(i, c->state, 0);
        } else {
            contacts_forget(i);
            if (prev_view == i) prev_view = VIEW_LOBBY;
            gone = 1;
        }
    }
    if (gone) { settle(); later(UI_LOBBY | UI_STATUS); }
}

/* A pairing this client did not start, from a contact not yet accepted. */
/* A requester's chat never opens: its row is selected and Y/N answer on the notice line. */
static uint8_t asking(void) { return contacts_asking(app_facts.selected); }

/* At the newest row with nothing unread: the envelope goes. */
static void mark_read(uint8_t slot) __z88dk_fastcall
{
    conversation_read(slot);
    if (last_unread == slot) last_unread = VIEW_LOBBY;
}

static void close_chat(void)
{
    app_facts.open = VIEW_LOBBY;
    app_facts.roster_focus = 0;
    ui_render(UI_STATUS | UI_CHAT | UI_INPUT);
}

static void notify_join(const char *a, const char *b) __z88dk_callee
{
    char buf[40];   /* either part may be a catalogue reference; each is copied before the next */
    strcpy(buf, memory_text(a));
    strcpy(buf + strlen(buf), memory_text(b));
    ui_notify(buf);
}

void app_request(uint8_t slot) __z88dk_fastcall
{
    if (trust_of(slot) == TRUST_BLOCKED) return;
    contacts_request(slot);
    if (app_facts.open == slot) close_chat();
    ui_request(contacts_profile(slot)->name);
    ui_ask(asking());
    ui_render(UI_LOBBY);
}

void app_request_gone(uint8_t slot) __z88dk_fastcall
{
    if (!contacts_expire(slot)) return;
    app_answer(slot, MSG(REQUEST_EXPIRED));
    ui_ask(asking());
    ui_render(UI_LOBBY);
}

void conversation_arrived(uint8_t slot) __z88dk_fastcall
{
    last_unread = slot;
    notify_join(MSG(MESSAGE_FROM), conversation_peer_name(slot));
    ui_render(UI_LOBBY | UI_STATUS);
}

void app_time(uint8_t hour, uint8_t minute, uint8_t second) __z88dk_callee
{
    if (hour > 23 || minute > 59 || second > 59) return;
    app_facts.clock_hour = hour; app_facts.clock_minute = minute; app_facts.clock_second = second;
    clock_ticks = 0; app_facts.clock_valid = 1;
    ui_render(UI_STATUS);
}

/* The cursor only points; a requester's row asks on the notice line. */
static void point(uint8_t slot, uint8_t redraw) __z88dk_callee
{
    if (app_facts.roster_focus == FOCUS_AWAITING_CHAT && app_facts.selected != slot)
        app_facts.roster_focus = FOCUS_CONTACTS;
    app_facts.selected = slot;
    ui_render(redraw);
    ui_ask(asking());
}

static void select_contact(uint8_t slot) __z88dk_fastcall
{
    const ConversationState *c = conversation_state(slot);
    if (app_facts.open != slot) prev_view = app_facts.open;
    app_facts.open = app_facts.selected = slot;
    app_facts.roster_focus = 0;
    if (!c->scroll) mark_read(slot);
    else if (last_unread == slot && !c->unread) last_unread = VIEW_LOBBY;
    ui_render(UI_LOBBY | UI_STATUS | UI_CHAT | UI_INPUT); ui_ask(0);
}

/* ENTER on a row. A request carries no message: an accepted contact's chat opens at once and
   its link comes up behind it; anyone else's chat opens when they accept. */
static void activate(uint8_t slot) __z88dk_fastcall
{
    uint8_t t = trust_of(slot);
    point(slot, UI_LOBBY);
    if (t == TRUST_BLOCKED) ui_notify(blocked_notice);
    /* A chat is taken when its link comes up; a request needs one free now. */
    else if (t != TRUST_REQUEST && !conversation_available(slot)) ui_notify(chats_full);
    else if (t == TRUST_ACCEPTED) { (void)conversation_open(slot); select_contact(slot); net_request(slot); }
    else if (t == TRUST_NONE) {
        uint8_t requested = net_request(slot);
        if (requested && app_facts.roster_focus) app_facts.roster_focus = FOCUS_AWAITING_CHAT;
        ui_notify(MSG_IF(requested, REQUEST_SENT, REQUEST_NOT_SENT));
    }
}

void app_answer(uint8_t slot, const char *text) __z88dk_callee
{
    if (app_facts.roster_focus == FOCUS_AWAITING_CHAT && app_facts.selected == slot)
        app_facts.roster_focus = FOCUS_CONTACTS;
    notify_join(contacts_profile(slot)->name, text);
}

void app_linked(uint8_t slot) __z88dk_fastcall
{
    if (contacts_set_linked(slot, 1)) later(UI_LOBBY);
    if (!contacts_linked(slot)) return;
    if (app_facts.roster_focus != FOCUS_CONTACTS && app_facts.selected == slot && app_facts.open != slot) select_contact(slot);
    app_answer(slot, MSG(ACCEPTED_YOURS));
}

/* Walk contacts in display order, skipping the visual section headings. */
/* CS+6/7 (10, 11) move one row; CS+8/5 (9, 8) a page of LOBBY_ROWS, stopping at the ends. */
static void move_contact(uint8_t key) __z88dk_fastcall
{
    uint8_t slot = app_facts.selected, next, steps = key < 10 ? LOBBY_ROWS : 1, down = key == 10 || key == 9;
    if (slot < MAX_CONTACTS && !contact_listed(slot)) slot = 255;
    for (; steps; --steps) {
        next = down ? contact_next(slot) : contact_prev(slot);
        if (next >= MAX_CONTACTS) break;
        slot = next;
    }
    if (slot < MAX_CONTACTS && slot != app_facts.selected) point(slot, UI_CURSOR);
}

/* After the list changes: a chat no longer listed closes, and a cursor whose row left returns
   to the open chat or the first listed row. */
static void settle(void)
{
    uint8_t i;
    if (app_facts.open < MAX_CONTACTS && !contact_listed(app_facts.open)) close_chat();
    i = app_facts.selected;
    if (i >= MAX_CONTACTS || !contact_listed(i)) {
        menu_contact_lost = 1; /* MATCH may reuse the departed slot before ENTER. */
        i = app_facts.open;
        if (i >= MAX_CONTACTS) i = contact_next(255);
        if (i >= MAX_CONTACTS) i = VIEW_LOBBY;
    }
    point(i, UI_LOBBY);
    ui_render(UI_STATUS);
}

static void fast_reply(void)
{
    uint8_t i, slot = last_unread < MAX_CONTACTS ? last_unread : 0;
    for (i = 0; i < MAX_CONTACTS; ++i, slot = (slot + 1) & (MAX_CONTACTS - 1)) {
        /* Unread rows mean the chat exists: show it, whatever the contact's trust is now. */
        if (contact_listed(slot) && conversation_state(slot)->unread && slot != app_facts.open) {
            select_contact(slot);
            return;
        }
    }
    if (prev_view < MAX_CONTACTS && contact_listed(prev_view)) activate(prev_view);
}

static void scroll_chat(uint8_t down) __z88dk_fastcall
{
    const ConversationState *chat;
    if (app_facts.open >= MAX_CONTACTS || !conversation_scroll(app_facts.open, down)) return;
    if (!down) history_expect_older();
    ui_chat_scroll(!down);
    chat = conversation_state(app_facts.open);
    if (!chat->scroll) {
        uint8_t unread = chat->unread;
        mark_read(app_facts.open);
        if (unread) ui_render(UI_LOBBY);
    }
}

static void saved_first(void)
{
    for (app_facts.saved_index = 0; app_facts.saved_index < SAVED_LIMIT; ++app_facts.saved_index)
        if (saved_entry(app_facts.saved_list - 1, app_facts.saved_index)) return;
    app_facts.saved_index = VIEW_LOBBY;
}

static void saved_close(void)
{
    app_facts.saved_list = 0;
    if (app_facts.open < MAX_CONTACTS && !conversation_state(app_facts.open)->scroll) mark_read(app_facts.open);
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS | UI_LOBBY);
}

static void saved_key(uint8_t key) __z88dk_fastcall
{
    uint8_t i;
    if (key == 3 || key == 27) { saved_close(); return; }
    if (key == 6 || key == 8 || key == 9) {
        app_facts.saved_list = 3 - app_facts.saved_list; saved_first();
    } else if (key == 10 || key == 11) {
        i = app_facts.saved_index;
        if (i >= SAVED_LIMIT) return;
        for (;;) {
            i += key == 10 ? 1 : 255;
            if (i >= SAVED_LIMIT) return;
            if (saved_entry(app_facts.saved_list - 1, i)) { app_facts.saved_index = i; break; }
        }
    } else if (key == 13) {
        uint8_t r;
        if (app_facts.saved_index >= SAVED_LIMIT) return;
        if (app_facts.saved_list == 2) ui_notify_now(MSG(SAVING_BLOCKS));
        r = roster_remove_saved(app_facts.saved_list, app_facts.saved_index);
        if (r < 3) { ui_notify_now(MSG_IF(r == ROSTER_UNVERIFIED, LIST_UNVERIFIED, LIST_UNCHANGED)); return; }
        if (r == 4) settle();
        saved_first();
        ui_notify_now(MSG_IF(app_facts.saved_list == 1, FRIEND_REMOVED, UNBLOCKED));
    } else return;
    ui_render(UI_CHAT | UI_STATUS | UI_LOBBY);
}

static uint8_t menu_toggle_flags(void)
{
    uint8_t s = app_facts.selected, on = (app_facts.connected && !contacts_local()) | (contacts_filtered() ? 8u : 0u);
    if (s < MAX_CONTACTS) {
        if (contacts_profile(s)->favorite) on |= 2;
        if (trust_of(s) == TRUST_BLOCKED) on |= 4;
    }
    return on;
}

static void app_menu_favorite(void), app_menu_block(void), app_menu_forget(void), app_menu_close(void);
static void app_menu_filter(void), app_menu_state_online(void), app_menu_state_away(void);
static void app_menu_state_busy(void), app_menu_config(void), app_menu_about(void), app_menu_help(void);
static void app_menu_open(void);
static void (*const menu_actions[])(void) = {
    app_menu_state_online, app_menu_state_away, app_menu_state_busy,
    app_menu_favorite, app_menu_block, app_menu_forget, app_menu_close, app_menu_filter,
    app_menu_config, app_menu_help, app_menu_about
};

void app_action(uint8_t action) __z88dk_fastcall
{
    if (action && action <= UI_ACTION_ABOUT) menu_actions[action - 1]();
}

void app_key(uint8_t key) __z88dk_fastcall
{
    const ContactProfile *p;
    const ConversationState *c;
    uint8_t cur, old;
    if (asking()) { /* only Y, N and BREAK answer the selected contact's request */
        /* Y also asks for the link: if the PAIR went before the next reply, our SELECT takes over. */
        if ((key | 32) == 'y') {
            ui_consume_confirmation(key);
            if (!conversation_open(app_facts.selected)) { ui_notify(chats_full); return; }
            if (app_facts.saved_list) saved_close();
            contacts_answer(app_facts.selected, 1); select_contact(app_facts.selected); net_request(app_facts.selected); ui_notify(MSG(ACCEPTED));
        }
        else if ((key | 32) == 'n') {
            ui_consume_confirmation(key);
            contacts_answer(app_facts.selected, 0);
            net_reject(app_facts.selected);
            ui_ask(0); ui_notify(MSG(REJECTED));
            ui_render(UI_LOBBY);
        } else if (key == 3 || key == 27) point(app_facts.open, UI_LOBBY);
        return;
    }
    if (app_facts.saved_list) {
        if (key != 7) { saved_key(key); return; }
        saved_close();
    }
    {
        uint8_t action;
        if (key == 7) {
            menu_contact_lost = 0;
            ui_menu_toggle(menu_toggle_flags());
        }
        action = ui_menu_key(key);
        if (action) {
            if (menu_contact_lost && action >= UI_ACTION_FAVORITE && action <= UI_ACTION_CLOSE)
                ui_notify_now(MSG(MENU_CONTACT_GONE));
            else app_action(action);
            return;
        }
    }
    if (key == 3 || key == 27) {
        if (app_facts.open < MAX_CONTACTS && app_facts.roster_focus != FOCUS_CONTACTS) {
            app_facts.roster_focus = FOCUS_CONTACTS;
            ui_render(UI_LOBBY | UI_STATUS | UI_INPUT);
        }
        return;
    }
    if (key == 11 || key == 10) { move_contact(key); return; }
    /* Left/right page the list while the cursor is off the open chat; on it they edit the draft. */
    if ((key == 8 || key == 9) && (app_facts.roster_focus || app_facts.selected != app_facts.open)) { move_contact(key); return; }
    if (key == 6) { fast_reply(); return; }
    if (key == 128 || key == 131) { scroll_chat(0); return; }
    if (key == 129 || key == 132) { scroll_chat(1); return; }
    if (key == 130 || key == 133) { app_menu_open(); return; }
    if (key == 13 && (app_facts.roster_focus || app_facts.selected != app_facts.open)) {
        if (app_facts.selected == app_facts.open) select_contact(app_facts.open);
        else activate(app_facts.selected);
        return;
    }
    if (app_facts.roster_focus) return;
    if (app_facts.open >= MAX_CONTACTS) return;
    if (app_facts.selected != app_facts.open) point(app_facts.open, UI_LOBBY); /* typing goes to the open chat: so does the cursor */
    p = contacts_profile(app_facts.open);
    if (p->trust == TRUST_BLOCKED) return;
    c = conversation_state(app_facts.open);
    cur = c->cursor;
    if (cur > c->draft_len) cur = c->draft_len;
    old = cur;
    if (key == 13) {
        if (!c->draft_len) return;
        if (!app_facts.connected || !p->online) ui_notify(MSG(OFFLINE_DRAFT));
        else conversation_send(app_facts.open);
        return;
    }
    if (!conversation_edit(app_facts.open, key)) return;
    cur = c->cursor;
    /* Nothing before the edit or the cursor changes; a cursor move leaves the text in place. */
    ui_input_dirty((old < cur ? old : cur) | ((key == 8 || key == 9) ? 0x80u : 0u));
    ui_render(UI_INPUT);
}

static void app_menu_open(void)
{
    if (app_facts.open < MAX_CONTACTS) { mark_read(app_facts.open); ui_render(UI_CHAT | UI_LOBBY); }
}
/* Suspend a chat without releasing its history and draft. */
static void suspend_chat(uint8_t slot) __z88dk_fastcall
{
    mark_read(slot);
    app_reset_receive(slot);
    if (app_facts.open == slot) close_chat();
    if (prev_view == slot) prev_view = VIEW_LOBBY;
}
/* CLOSE additionally releases the chat; its contact and consent stay. */
static void end_chat(uint8_t slot) __z88dk_fastcall
{
    net_forget(slot);
    suspend_chat(slot);
    conversation_forget(slot);
}
/* Forget one contact's row as well. */
static void drop(uint8_t slot) __z88dk_fastcall
{
    end_chat(slot);
    contacts_forget(slot);
}
/* FORGET and BLOCK wait until the target's send settles; MAX_CONTACTS when they cannot act. */
static uint8_t settled_target(void)
{
    if (conversation_busy(app_facts.selected)) { ui_notify(MSG(ACK_FIRST)); return MAX_CONTACTS; }
    return app_facts.selected;
}
static void app_menu_forget(void)
{
    uint8_t slot = settled_target();
    if (slot >= MAX_CONTACTS) return;
    drop(slot);
    settle();
}
static void app_menu_close(void)
{
    uint8_t slot = settled_target();
    if (slot >= MAX_CONTACTS || !conversation_has(slot)) return;
    end_chat(slot);
    ui_render(UI_CHAT | UI_LOBBY);
}
/* A list edit's result: anything but stored names its failure on the notice line. */
static uint8_t saved_ok(uint8_t result, const char *failed) __z88dk_callee
{
    if (result == 1) return 1;
    if (result == ROSTER_UNVERIFIED) failed = MSG(LIST_UNVERIFIED);
    ui_notify_now(failed);
    return 0;
}

/* BLOCK keeps the row and its history but drops the link and closes its chat. */
static void app_menu_block(void)
{
    uint8_t slot = settled_target(), on;
    if (slot >= MAX_CONTACTS) return;
    on = trust_of(slot) != TRUST_BLOCKED;
    ui_notify_now(MSG(SAVING_BLOCKS));
    if (!saved_ok(roster_save_block(slot, on), blocks_unsaved)) return;
    if (on) {
        net_block(slot);
        suspend_chat(slot);
    }
    ui_notify_now(MSG_IF(on, BLOCKED, UNBLOCKED));
    ui_render(UI_LOBBY);
}

/* Offline, any state connects and is announced with it (net.c sends local_state). */
static void set_local_state(uint8_t state) __z88dk_fastcall
{
    if (!app_facts.connected) { contacts_local_state(state); app_connect(); return; }
    if (net_set_state(state)) {
        contacts_local_state(state);
        ui_render(UI_STATUS | UI_LOBBY);
    }
}

/* ONLINE | DISCNT: DISCNT only when already connected and online. */
static void app_menu_state_online(void)
{
    if (app_facts.connected && !contacts_local()) { net_close(); app_disconnect(MSG(SESSION_CLOSED)); return; }
    set_local_state(0);
}
static void app_menu_state_away(void) { set_local_state(1); }
static void app_menu_state_busy(void) { set_local_state(2); }

/* Favorites are a local file: they persist while offline too. */
static void app_menu_favorite(void)
{
    uint8_t slot = app_facts.selected, on;
    const ContactProfile *c;
    if (slot >= MAX_CONTACTS) return;
    c = contacts_profile(slot);
    on = !c->favorite;
    if (!saved_ok(roster_save_favorite(slot, on), MSG(FAVOURITES_UNSAVED))) return;
    settle(); /* it may leave the list while only favourites show */
}
static void app_menu_filter(void)
{
    contacts_toggle_favorites();
    ui_notify(MSG_IF(contacts_filtered(), FAVOURITES_ONLY, ALL_CONTACTS));
    settle();
}
static void app_menu_config(void)
{
    app_facts.saved_list = 1; saved_first();
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS);
}
static void app_menu_about(void) { ui_notify(MSG(ABOUT)); }
static void app_menu_help(void)
{
    if (!help_page) ui_notify(MSG(HELP_1));
    else if (help_page == 1) ui_notify(MSG(HELP_2));
    else ui_notify(MSG(HELP_3));
    if (++help_page == 3) help_page = 0;
}

void app_tick(void)
{
    conversation_tick();
    /* SpecTalkZX advances between time samples at the nominal 50 Hz frame rate. */
    if (app_facts.clock_valid && ++clock_ticks == 50) {
        clock_ticks = 0;
        if (++app_facts.clock_second == 60) {
            app_facts.clock_second = 0;
            if (++app_facts.clock_minute == 60) { app_facts.clock_minute = 0; if (++app_facts.clock_hour == 24) app_facts.clock_hour = 0; }
        }
        ui_render(UI_STATUS);
    }
}
