/* Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only. */
#include "app.h"
#include "view.h"
#include "net.h"
#include "ui.h"
#include "frame.h"
#include "contacts.h"
#include "conversation.h"
#include "conversation_ports.h"
#include "roster_prefs.h"
#include "saved.h"
#include "session_events.h"
#include "link_events.h"
#include "memory.h"
#include "messages.h"
#include "sound.h"
#include <string.h>

/* Only this module writes the facts. No header declares app_facts: readers get the const
   alias view_facts (resident_ports.asm) on the cartridge and view_app() on the host. */
AppView app_facts;
enum { FOCUS_EDITOR, FOCUS_CONTACTS, FOCUS_AWAITING_CHAT };
static uint8_t last_unread, prev_view, lobby_synced, boot_connect;
static uint8_t menu_contact_lost, confirm_disconnect;
static uint8_t clock_ticks;
#define blocks_unsaved MSG(BLOCKS_UNSAVED)
#define blocked_notice MSG(BLOCKED)
#define chats_full MSG(CHATS_FULL)
OUIJA_STATIC_ASSERT(chats_full_text, MAX_CHATS == 12);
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
    if (!app_facts.saved_list && app_facts.open == slot) ui_chat_mark(at, marker);
}

void conversation_input(uint8_t slot) __z88dk_fastcall
{
    if (app_facts.open == slot) ui_render(UI_INPUT);
}

void conversation_redraw(uint8_t slot) __z88dk_fastcall
{
    if (!app_facts.saved_list && app_facts.open == slot) ui_render(UI_CHAT);
}

void app_disconnect(const char *reason) __z88dk_fastcall
{
    uint8_t was_connected = app_facts.connected;
    confirm_disconnect = 0;
    if (app_facts.roster_focus == FOCUS_AWAITING_CHAT) app_facts.roster_focus = FOCUS_CONTACTS;
    app_facts.connected = 0;
    app_facts.lobby_phase = LOBBY_OFFLINE;
    lobby_synced = 0;
    ui_menu_hide();
    conversation_disconnect();
    contacts_offline();
    if (reason) ui_notify(reason);
    render_connection(UI_LOBBY);
    if (was_connected) sound_play(SOUND_DISCONNECT);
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
{
    uint8_t ok = app_facts.connected && trust_of(slot) != TRUST_BLOCKED ? conversation_receive(slot, seq, text) : 0;
    if (ok) sound_play(SOUND_MESSAGE);
    return ok;
}
void app_send_failed(const char *reason) __z88dk_fastcall
{ conversation_failed(); if (reason) ui_notify(reason); }

static void reset_session(void)
{
    contacts_init();
    conversation_init();
    net_forget_all();
    app_facts.connected = lobby_synced = 0;
    app_facts.lobby_phase = LOBBY_OFFLINE;
    app_facts.saved_list = app_facts.roster_focus = confirm_disconnect = 0;
    app_facts.saved_index = app_facts.open = app_facts.selected = last_unread = prev_view = VIEW_LOBBY;
}

void app_init(void)
{
    boot_connect = 1;
    reset_session();
    app_facts.clock_valid = clock_ticks = app_facts.clock_hour = app_facts.clock_minute = app_facts.clock_second = 0;
    ui_init();
    ui_render(UI_ALL);
}

void app_connect(void)
{
    uint8_t list, index, prepared, offline_boot = 0;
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
    if (boot_connect) {
        boot_connect = 0;
        if (prepared) {
            uint8_t st = saved_config()->startup;
            if (st == 3u) offline_boot = 1;
            else contacts_local_state(st);
        }
    }
    if (offline_boot) app_lobby_phase(LOBBY_OFFLINE);
    else if (prepared) net_connect();
}

uint8_t app_prepare_storage(void)
{
    /* Boot has already reserved the four SRAM pages, which persist across connections. */
    if (!saved_load_all()) {
        app_disconnect(MSG(LISTS_UNREADABLE)); return 0;
    }
    if (saved_load_config() && !app_facts.cfg_dirty) { /* a reconnection keeps unsaved settings */
        const SavedConfig *cfg = saved_config();
        sound_set_mask(cfg->sound_mask);
        net_set_utc_hours(cfg->utc_hours);
        if (boot_connect) {
            ui_key((uint8_t)('0' + cfg->theme));
            if (contacts_filtered() != cfg->filter) contacts_toggle_favorites();
        }
    }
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
    sound_play(SOUND_CONNECT);
}

uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee
{
    uint8_t prev = contacts_find(serial);
    uint8_t was_online = prev < MAX_CONTACTS && contacts_profile(prev)->online;
    uint8_t changed, slot = contacts_peer(serial, name, online, &changed);
    if (slot == MAX_CONTACTS || !changed) return slot;
    if (changed == CONTACT_ADDED) roster_restore_slot(slot);
    if (lobby_synced && online && !was_online && contacts_profile(slot)->favorite && trust_of(slot) != TRUST_BLOCKED)
        sound_play(SOUND_FAVORITE);
    /* The cursor waits on the first contact; an open menu keeps its target. */
    if (changed == CONTACT_ADDED && app_facts.selected >= MAX_CONTACTS && !ui_menu_shown() && contact_listed(slot)) app_facts.selected = slot;
    later(UI_LOBBY | UI_STATUS |
          (changed == CONTACT_RENAMED && slot == app_facts.open && !app_facts.saved_list ? UI_CHAT : 0));
    return slot;
}

void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee
{
    const ContactProfile *c;
    uint8_t came_online;
    if (slot >= MAX_CONTACTS || !contacts_profile(slot)->id || state > 2 || online > 1) return;
    c = contacts_profile(slot);
    came_online = lobby_synced && online && !c->online && c->favorite && c->trust != TRUST_BLOCKED;
    if (!online) app_reset_receive(slot);
    if (contacts_state(slot, state, online)) {
        if (came_online) sound_play(SOUND_FAVORITE);
        later(UI_LOBBY | UI_STATUS);
    }
}

uint8_t app_link_allowed(uint8_t slot) __z88dk_fastcall { return trust_of(slot) != TRUST_BLOCKED && conversation_open(slot); }

/* MATCH lists everyone in each reply, so a row it left out has gone. A row that something
   still needs stays, offline: a link, a request or pairing, a chat, a favourite, a block. */
void app_lobby_complete(void)
{
    uint8_t i, hold, gone = 0;
    const ContactProfile *c;
    lobby_synced = 1;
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
    /* Under a panel there is no chat to draw, and drawing the panel would call its overlay from
       wherever the chat closed: from inside a MATCH request, over the overlay that is running. */
    ui_render(app_facts.saved_list ? UI_STATUS | UI_INPUT : UI_STATUS | UI_CHAT | UI_INPUT);
}

static void notify_join_as(const char *a, const char *b, uint8_t req) __z88dk_callee
{
    char buf[40];   /* either part may be a catalogue reference; each is copied before the next */
    strcpy(buf, memory_text(a));
    strcpy(buf + strlen(buf), memory_text(b));
    if (req) ui_request(buf);
    else ui_notify(buf);
}

static void notify_join(const char *a, const char *b) __z88dk_callee { notify_join_as(a, b, 0); }

void app_request(uint8_t slot) __z88dk_fastcall
{
    uint8_t was_req;
    if (trust_of(slot) == TRUST_BLOCKED) return;
    was_req = contacts_asking(slot);
    contacts_request(slot);
    if (!confirm_disconnect) {
        notify_join_as(contacts_profile(slot)->name, " wants to chat", 1);
        if (!ui_menu_shown()) ui_ask(asking());
    }
    ui_render(UI_LOBBY);
    if (!was_req) sound_play(SOUND_REQUEST);
}

/* Under FAVS a non-favourite is listed only while it asks: when that ends, its row leaves. */
static void relist(uint8_t slot) __z88dk_fastcall
{
    if (contact_listed(slot)) ui_render(UI_LOBBY);
    else settle();
}

void app_request_gone(uint8_t slot) __z88dk_fastcall
{
    if (!contacts_expire(slot)) return;
    if (!confirm_disconnect) {
        app_answer(slot, MSG(REQUEST_EXPIRED));
        if (!ui_menu_shown()) ui_ask(asking());
    }
    relist(slot);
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
    /* An offline contact opens nothing new; the chat it already has stays readable. */
    else if (!contacts_status(slot)->online && !conversation_has(slot)) app_answer(slot, MSG(OFFLINE));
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
    if (!app_facts.saved_list && app_facts.roster_focus != FOCUS_CONTACTS &&
        app_facts.selected == slot && app_facts.open != slot) select_contact(slot);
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

static void cfg_apply_tz(int8_t from_tz, int8_t to_tz) __z88dk_callee
{
    net_set_utc_hours(to_tz);
    if (app_facts.clock_valid && from_tz != to_tz) {
        int16_t h = (int16_t)app_facts.clock_hour + (int16_t)to_tz - (int16_t)from_tz;
        while (h < 0) h += 24;
        while (h >= 24) h -= 24;
        app_facts.clock_hour = (uint8_t)h;
    }
}

static void cfg_apply_filter(uint8_t target) __z88dk_fastcall
{
    if (contacts_filtered() != target) {
        contacts_toggle_favorites();
        settle();
    }
}

static void cfg_sync_dirty(void)
{
    const SavedConfig *saved = saved_config();
    app_facts.cfg_dirty =
        sound_mask() != saved->sound_mask ||
        app_facts.cfg_tz != saved->utc_hours ||
        app_facts.cfg_theme != saved->theme ||
        app_facts.cfg_startup != saved->startup ||
        app_facts.cfg_filter != saved->filter;
}

static void cfg_save(void)
{
    SavedConfig next;
    next.sound_mask = sound_mask();
    next.utc_hours = app_facts.cfg_tz;
    next.theme = app_facts.cfg_theme;
    next.startup = app_facts.cfg_startup;
    next.filter = app_facts.cfg_filter;
    ui_notify_now(MSG(SAVING_SETTINGS));
    if (saved_save_config(&next)) {
        app_facts.cfg_dirty = 0;
        if (app_facts.saved_list == PANEL_SETTINGS && app_facts.saved_index > 3) app_facts.saved_index = 3;
        else if (app_facts.saved_list == PANEL_SOUNDS && app_facts.saved_index > 4) app_facts.saved_index = 4;
        ui_notify_now(MSG(SETTINGS_SAVED));
    } else ui_notify_now(MSG(SETTINGS_UNSAVED));
}

/* CONFIG changes stay active for the session; only SAVE writes them (user decision 2026-12-07). */
static void saved_close(void)
{
    app_facts.saved_list = 0;
    if (app_facts.open < MAX_CONTACTS && !conversation_state(app_facts.open)->scroll) mark_read(app_facts.open);
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS | UI_LOBBY);
}

static void saved_key(uint8_t key) __z88dk_fastcall
{
    static const uint8_t cfg_tabs[4] = {PANEL_SETTINGS, PANEL_SOUNDS, PANEL_FRIENDS, PANEL_BLOCKED};
    uint8_t i;
    if (key == 3 || key == 27) { saved_close(); return; }
    if (app_facts.saved_list == PANEL_HELP || app_facts.saved_list == PANEL_ABOUT) {
        if (key == 6 || key == 8 || key == 9) {
            app_facts.saved_list = (PANEL_HELP + PANEL_ABOUT) - app_facts.saved_list;
            ui_render(UI_CHAT | UI_STATUS);
        }
        return;
    }
    if (key == 6 || key == 8 || key == 9) {
        for (i = 0; i < 4 && cfg_tabs[i] != app_facts.saved_list; ++i) {}
        app_facts.saved_list = cfg_tabs[(i + (key == 8 ? 3u : 1u)) & 3u];
        if (app_facts.saved_list >= PANEL_SETTINGS) app_facts.saved_index = 0;
        else saved_first();
    } else if (app_facts.saved_list == PANEL_SETTINGS) {
        uint8_t limit = app_facts.cfg_dirty ? 4u : 3u;
        if (key == 10 && app_facts.saved_index < limit) ++app_facts.saved_index;
        else if (key == 11 && app_facts.saved_index) --app_facts.saved_index;
        else if (key == 13) {
            if (app_facts.saved_index == 0) {
                int8_t prev_tz = app_facts.cfg_tz;
                app_facts.cfg_tz = prev_tz >= 14 ? -12 : prev_tz + 1;
                cfg_apply_tz(prev_tz, app_facts.cfg_tz);
            } else if (app_facts.saved_index == 1) {
                app_facts.cfg_theme = (app_facts.cfg_theme & 3u) + 1u;
                ui_key((uint8_t)('0' + app_facts.cfg_theme));
            } else if (app_facts.saved_index == 2) {
                app_facts.cfg_startup = (app_facts.cfg_startup + 1u) & 3u;
            } else if (app_facts.saved_index == 3) {
                app_facts.cfg_filter ^= 1u;
                cfg_apply_filter(app_facts.cfg_filter);
            } else {
                cfg_save();
                ui_render(UI_CHAT | UI_STATUS | UI_LOBBY);
                return;
            }
            cfg_sync_dirty();
        } else return;
    } else if (app_facts.saved_list == PANEL_SOUNDS) {
        uint8_t limit = app_facts.cfg_dirty ? 5u : 4u;
        if (key == 10 && app_facts.saved_index < limit) ++app_facts.saved_index;
        else if (key == 11 && app_facts.saved_index) --app_facts.saved_index;
        else if (key == 13) {
            if (app_facts.saved_index < 5u) {
                static const uint8_t preview[5] = {
                    SOUND_CONNECT, SOUND_CONNECT, SOUND_REQUEST, SOUND_FAVORITE, SOUND_MESSAGE
                };
                uint8_t bit = (uint8_t)(1u << app_facts.saved_index);
                /* SOUNDS switches every category; a category switches SOUNDS on, and sound_set_mask
                   turns it off with the last one (user decision 2026-12-07). */
                sound_set_mask(bit == SOUND_BIT_MASTER ? (sound_mask() ? 0 : SOUND_MASK_ALL)
                                                       : (sound_mask() ^ bit) | SOUND_BIT_MASTER);
                if (sound_mask() & bit) sound_play(preview[app_facts.saved_index]);
                cfg_sync_dirty();
            } else {
                cfg_save();
                ui_render(UI_CHAT | UI_STATUS | UI_LOBBY);
                return;
            }
        } else return;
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
    uint8_t s = app_facts.selected, on = app_facts.connected && !contacts_local();
    if (s < MAX_CONTACTS) {
        if (contacts_profile(s)->favorite) on |= 2;
        if (trust_of(s) == TRUST_BLOCKED) on |= 4;
    }
    return on;
}

static void app_menu_favorite(void), app_menu_block(void), app_menu_forget(void), app_menu_close(void);
static void app_menu_view_all(void), app_menu_view_favs(void), app_menu_state_online(void), app_menu_state_away(void);
static void app_menu_state_busy(void), app_menu_config(void), app_menu_about(void), app_menu_help(void);
static void app_menu_open(void);
static void (*const menu_actions[])(void) = {
    app_menu_state_online, app_menu_state_away, app_menu_state_busy,
    app_menu_favorite, app_menu_block, app_menu_forget, app_menu_close, app_menu_view_all, app_menu_view_favs,
    app_menu_config, app_menu_help, app_menu_about
};

void app_action(uint8_t action) __z88dk_fastcall
{
    if (action && action <= UI_ACTION_ABOUT) menu_actions[action - 1]();
}

static void disconnect_answer(uint8_t key) __z88dk_fastcall
{
    if ((key | 32) == 'y') {
        uint8_t was_connected = app_facts.connected;
        ui_consume_confirmation(key);
        net_close();
        reset_session();
        ui_menu_hide(); ui_ask(0); ui_notify(MSG(SESSION_CLOSED));
        ui_render(UI_LOBBY | UI_STATUS | UI_CHAT | UI_INPUT);
        if (was_connected) sound_play(SOUND_DISCONNECT);
    } else if ((key | 32) == 'n' || key == 3 || key == 27) {
        ui_consume_confirmation(key);
        confirm_disconnect = 0;
        ui_notify(MSG(DISCONNECT_CANCELLED));
    }
}

/* The open chat's editor has the keys: no menu, panel or Y/N question over it. */
static uint8_t in_editor(void)
{
    return app_facts.open < MAX_CONTACTS && app_facts.roster_focus == FOCUS_EDITOR && app_facts.selected == app_facts.open &&
           !ui_menu_shown() && !app_facts.saved_list && !confirm_disconnect;
}

void app_key(uint8_t key) __z88dk_fastcall
{
    const ContactProfile *p;
    const ConversationState *c;
    uint8_t cur, old;
    /* CS+ENTER is LIVE in the editor and ENTER elsewhere, so a Caps Shift held from navigation still selects. */
    if (key == 134) key = in_editor() ? 130 : 13;
    if (confirm_disconnect) { disconnect_answer(key); return; }
    if (asking() && !ui_menu_shown() && !app_facts.saved_list) {
        /* Y also asks for the link: if the PAIR went before the next reply, our SELECT takes over. */
        if ((key | 32) == 'y') {
            ui_consume_confirmation(key);
            if (!conversation_open(app_facts.selected)) { ui_notify(chats_full); return; }
            contacts_answer(app_facts.selected, 1); select_contact(app_facts.selected); net_request(app_facts.selected); ui_notify(MSG(ACCEPTED));
            return;
        }
        if ((key | 32) == 'n') {
            ui_consume_confirmation(key);
            contacts_answer(app_facts.selected, 0);
            net_reject(app_facts.selected);
            ui_ask(0); ui_notify(MSG(REJECTED));
            relist(app_facts.selected);
            return;
        }
        if (key == 3 || key == 27) {
            point(app_facts.open, UI_LOBBY);
            return;
        }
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
    /* In the open chat's editor, up/down read its history; elsewhere they move the selection (user decision 2026-12-07). */
    if (key == 11 || key == 10) {
        if (in_editor()) scroll_chat(key == 10);
        else move_contact(key);
        return;
    }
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
    if (app_facts.connected && !contacts_local()) {
        confirm_disconnect = 1;
        ui_ask(0);
        ui_notify_now(MSG(CONFIRM_DISCONNECT));
        return;
    }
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
/* VIEW > ALL / FAVS. */
static void view_mode(uint8_t favs) __z88dk_fastcall
{
    if (contacts_filtered() != favs) contacts_toggle_favorites();
    ui_notify(MSG_IF(favs, FAVOURITES_ONLY, ALL_CONTACTS));
    settle();
}
static void app_menu_view_all(void) { view_mode(0); }
static void app_menu_view_favs(void) { view_mode(1); }
static void open_panel(uint8_t mode) __z88dk_fastcall
{
    app_facts.saved_list = mode;
    if (mode <= PANEL_BLOCKED) saved_first();
    else if (mode == PANEL_SETTINGS) {
        if (!app_facts.cfg_dirty) { /* unsaved session values stay as they are */
            const SavedConfig *cfg = saved_config();
            app_facts.cfg_tz = cfg->utc_hours;
            app_facts.cfg_startup = cfg->startup;
        }
        /* The theme and the filter in use, which the THEME and VIEW menus change too. */
        app_facts.cfg_theme = ui_theme();
        app_facts.cfg_filter = contacts_filtered();
        cfg_sync_dirty();
        app_facts.saved_index = 0;
    }
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS);
}
static void app_menu_config(void) { open_panel(PANEL_SETTINGS); }
static void app_menu_about(void) { open_panel(PANEL_ABOUT); }
static void app_menu_help(void) { open_panel(PANEL_HELP); }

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
