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
#include <stddef.h>
#include <string.h>

/* Only this module writes the facts. No header declares app_facts: readers get the const
   alias view_facts (resident_ports.asm) on the cartridge and view_app() on the host. */
AppView app_facts;
static char name_edit[14]; /* Up to 12 name characters, the visible cursor and NUL. */
const char *view_name_edit(void) { return name_edit; }
enum { FOCUS_EDITOR, FOCUS_CONTACTS, FOCUS_AWAITING_CHAT };
static uint8_t last_unread, prev_view, lobby_synced, boot_connect;
static uint8_t menu_contact_lost, confirm_disconnect;
static uint8_t clock_ticks;
static uint8_t friend_name_dirty[(MAX_CONTACTS + 7) / 8];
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

static void clock_tick(void);
void app_idle(void) { frame_wait(); clock_tick(); ui_tick(); }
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
void app_pump(void)
{
    /* Immediately after frame_wait. Keep slow lobby work in the gap between sweeps. */
    if (ui_question_frame()) net_poll_peers();
    else net_poll();
    app_tick(); app_flush(); ui_tick();
}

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
    ui_ask(0);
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
    uint8_t filter = !boot_connect && contacts_filtered();
    contacts_init();
    if (filter) contacts_toggle_favorites();
    memset(friend_name_dirty, 0, sizeof friend_name_dirty);
    conversation_init();
    net_forget_all();
    app_facts.connected = lobby_synced = 0;
    app_facts.lobby_phase = LOBBY_OFFLINE;
    app_facts.saved_list = app_facts.roster_focus = confirm_disconnect = app_facts.cfg_name_edit = 0;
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
        /* Restore the last known favourite names before MATCH returns its first rows. */
        for (list = 0; list < 2; ++list)
            for (index = 0; index < SAVED_LIMIT; ++index) {
                id = saved_entry(list, index);
                if (id) {
                    const char *name = list ? 0 : saved_friend_name(index);
                    if (contacts_find(id) == MAX_CONTACTS) app_peer(id, name, 0);
                }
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

uint8_t app_store_name(const char *text) __z88dk_fastcall
{
    uint8_t result = saved_store_name(text);
    if (result == 1) { net_set_alias(text); contacts_names_changed(); }
    return result;
}

uint8_t app_prepare_storage(void)
{
    const char *alias = saved_load_name();
    if (alias) net_set_alias(alias);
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

/* MATCH registered this identity. The header reads the effective name through view_name. */
void app_ready(const char *name) __z88dk_fastcall
{
    (void)name;
    if (app_facts.connected) {
        app_lobby_phase(LOBBY_READY);
        return;
    }
    app_facts.connected = 1;
    contacts_names_changed();   /* Identification can restore another cartridge or saved name. */
    app_facts.lobby_phase = LOBBY_READY;
    ui_menu_hide();
    render_connection(UI_LOBBY);
    sound_play(SOUND_CONNECT);
}

uint8_t app_link_allowed(uint8_t slot) __z88dk_fastcall { return trust_of(slot) != TRUST_BLOCKED && conversation_open(slot); }

static void remember_friend(uint8_t slot) __z88dk_fastcall
{
    uint8_t *dirty = friend_name_dirty + (slot >> 3), bit = 1u << (slot & 7);
    if (!contacts_status(slot)->favorite) { *dirty &= ~bit; return; }
    if (roster_remember_friend(slot)) *dirty &= ~bit;
    else {
        if (!(*dirty & bit)) ui_notify(MSG(FRIEND_NAME_UNSAVED));
        *dirty |= bit;
    }
    if (app_facts.saved_list == PANEL_FRIENDS) later(UI_CHAT);
}

static void retry_friend_name(uint8_t slot) __z88dk_fastcall
{
    if (friend_name_dirty[slot >> 3] & (1u << (slot & 7))) remember_friend(slot);
}

#ifdef OUIJA_HOST
uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee
{
    uint8_t prev = contacts_find(serial);
    uint8_t was_online = prev < MAX_CONTACTS && contacts_profile(prev)->online;
    uint8_t changed, slot = contacts_peer(serial, name, online, &changed);
    if (slot == MAX_CONTACTS) return slot;
    if (changed == CONTACT_ADDED) roster_restore_slot(slot);
    if (online) {
        if (changed >= CONTACT_ADDED) remember_friend(slot);
        else retry_friend_name(slot);
    }
    if (!changed) return slot;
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
#else
OUIJA_STATIC_ASSERT(app_peer_values, CONTACT_ADDED == 2 && CONTACT_RENAMED == 3 && NET_LINKED == 2 &&
    SOUND_FAVORITE == 3 && TRUST_REQUEST == 1 && offsetof(ContactProfile, id) == 0 &&
    offsetof(ContactProfile, state) == 16);
/* Frame: changed, serial, name, was_online and online, under the return address. */
uint8_t app_peer(const char *serial, const char *name, uint8_t online) __naked __z88dk_callee
{
    (void)serial; (void)name; (void)online;
    __asm
        pop bc
        pop de                      ; serial
        pop hl                      ; name
        dec sp
        pop af                      ; A = online
        push bc
        push af                     ; +6 was_online, +7 online
        push hl                     ; +4 name
        push de                     ; +2 serial
        push de                     ; +0 changed
        ex de,hl
        call _contacts_find
        ld a,l
        cp 128
        ld a,0
        jr nc,pe_was
        call _contacts_profile
        ld de,15
        add hl,de
        ld a,(hl)                   ; online before the reply
    pe_was:
        ld hl,6
        add hl,sp
        ld (hl),a
        inc hl
        ld a,(hl)
        ld hl,0
        add hl,sp
        push hl                     ; &changed
        push af
        inc sp                      ; online
        ld hl,7
        add hl,sp
        ld e,(hl)
        inc hl
        ld d,(hl)
        push de                     ; name
        ld hl,7
        add hl,sp
        ld e,(hl)
        inc hl
        ld d,(hl)
        push de                     ; serial
        call _contacts_peer
        pop de                      ; E = changed
        pop bc
        pop bc
        pop bc                      ; C = was_online, B = online
        ld a,l
        cp 128
        ret nc
        ld a,e
        or a
        jr nz,pe_changed
        ld a,b
        or a
        ret z
        push hl
        call _retry_friend_name
        pop hl
        ret
    pe_changed:
        ld d,l                      ; D = slot
        push de
        push bc
        cp 2                        ; CONTACT_ADDED
        jr nz,pe_sound
        ld l,d
        call _roster_restore_slot
    pe_sound:
        pop bc
        pop de
        ld a,b
        or a
        jr z,pe_cursor
        ld a,e
        cp 2
        push de
        push bc
        ld l,d
        jr c,pe_retry
        call _remember_friend
        jr pe_name_done
    pe_retry:
        call _retry_friend_name
    pe_name_done:
        pop bc
        pop de
        ld a,(_lobby_synced)
        or a
        jr z,pe_cursor
        ld a,c
        or a
        jr nz,pe_cursor
        push de
        ld l,d
        call _contacts_profile
        ld de,17
        add hl,de
        ld a,(hl)                   ; favorite
        or a
        jr z,pe_quiet
        inc hl
        ld a,(hl)                   ; trust
        cp 3
        jr z,pe_quiet
        ld l,3                      ; SOUND_FAVORITE
        call _sound_play
    pe_quiet:
        pop de
    pe_cursor:                      ; the cursor waits on the first contact; an open menu keeps its target
        ld a,e
        cp 2
        jr nz,pe_later
        ld a,(_app_facts+1)
        cp 128
        jr c,pe_later
        push de
        call _ui_menu_shown
        pop de
        ld a,l
        or a
        jr nz,pe_later
        push de
        ld l,d
        call _contact_listed
        pop de
        ld a,l
        or a
        jr z,pe_later
        ld a,d
        ld (_app_facts+1),a
    pe_later:
        ld c,3                      ; UI_LOBBY | UI_STATUS
        ld a,e
        cp 3                        ; CONTACT_RENAMED
        jr nz,pe_flags
        ld hl,(_app_facts+2)        ; L = open, H = saved_list
        ld a,l
        cp d
        jr nz,pe_flags
        ld a,h
        or a
        jr nz,pe_flags
        ld c,7                      ; and UI_CHAT
    pe_flags:
        ld hl,_pending
        ld a,(hl)
        or c
        ld (hl),a
        ld l,d
        ret
    __endasm;
}
/* One contacts_profile: a second call for the same slot reads nothing new. */
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __naked __z88dk_callee
{
    (void)slot; (void)state; (void)online;
    __asm
        pop hl
        pop bc                      ; C = slot, B = state
        dec sp
        pop af                      ; A = online
        push hl
        ld e,a                      ; E = online
        ld a,c
        cp 128
        ret nc
        push bc
        push de
        ld l,c
        call _contacts_profile
        pop de
        pop bc
        ld a,(hl)
        inc hl
        or (hl)
        ret z                       ; no contact
        ld a,b
        cp 3
        ret nc
        ld a,e
        cp 2
        ret nc
        ld d,0                      ; D = came online
        ld a,(_lobby_synced)
        or a
        jr z,ps_came
        ld a,e
        or a
        jr z,ps_came
        push de
        ld de,14
        add hl,de
        pop de
        ld a,(hl)                   ; online
        or a
        jr nz,ps_came
        inc hl
        inc hl
        ld a,(hl)                   ; favorite
        or a
        jr z,ps_came
        inc hl
        ld a,(hl)                   ; trust
        cp 3
        jr z,ps_came
        inc d
    ps_came:
        ld a,e
        or a
        jr nz,ps_state
        push bc
        push de
        ld l,c
        call _app_reset_receive
        pop de
        pop bc
    ps_state:
        push de
        ld l,b
        ld h,e
        push hl
        ld a,c
        push af
        inc sp
        call _contacts_state
        pop de
        ld a,l
        or a
        ret z
        ld a,d
        or a
        jr z,ps_later
        ld l,3                      ; SOUND_FAVORITE
        call _sound_play
    ps_later:
        ld l,3                      ; UI_LOBBY | UI_STATUS
        jp _later
    __endasm;
}
/* B = gone, C = the slot; both kept across the calls. */
void app_lobby_complete(void) __naked
{
    __asm
        ld a,1
        ld (_lobby_synced),a
        ld b,0
        ld l,b
    lc_next:
        push bc
        call _contacts_next_missed
        pop bc
        ld a,l
        cp 128
        jr nc,lc_end
        ld c,a
        push bc
        call _contacts_profile
        pop bc
        ld a,(hl)
        inc hl
        or (hl)
        jr z,lc_skip                ; no contact
        dec hl
        push hl
        push bc
        ld l,c
        call _net_hold
        pop bc
        pop de                      ; DE = the profile
        ld a,l
        cp 2                        ; NET_LINKED
        jr z,lc_skip
        or a
        jr nz,lc_keep
        ld hl,17
        add hl,de
        ld a,(hl)                   ; favorite
        or a
        jr nz,lc_keep
        inc hl
        ld a,(hl)                   ; trust
        cp 3
        jr z,lc_keep
        dec a
        jr z,lc_keep
        push de
        push bc
        ld l,c
        call _conversation_has
        pop bc
        pop de
        ld a,l
        or a
        jr nz,lc_keep
        push bc
        ld l,c
        call _contacts_forget
        pop bc
        ld a,(_prev_view)
        cp c
        jr nz,lc_gone
        ld a,255                    ; VIEW_LOBBY
        ld (_prev_view),a
    lc_gone:
        ld b,1
        jr lc_skip
    lc_keep:                        ; still needed: offline, not gone
        ld hl,15
        add hl,de
        ld a,(hl)                   ; online
        or a
        jr z,lc_skip
        inc hl
        ld l,(hl)                   ; state
        ld h,0
        push bc
        push hl
        ld a,c
        push af
        inc sp
        call _app_peer_state
        pop bc
    lc_skip:
        ld l,c
        inc l
        jr lc_next
    lc_end:
        ld a,b
        or a
        ret z
        call _settle
        ld l,3                      ; UI_LOBBY | UI_STATUS
        jp _later
    __endasm;
}
#endif

/* A pairing this client did not start, from a contact not yet accepted. */
/* A requester's chat never opens: its row is selected and Y/N answer on the notice line. */
static uint8_t asking(void) { return contacts_asking(app_facts.selected); }

/* Pin a question only while its owner also receives the answer keys. */
static void show_question(uint8_t request) __z88dk_fastcall
{
    if (request && (app_facts.saved_list || ui_menu_shown())) request = 0;
    ui_ask(confirm_disconnect ? UI_ASK_DISCONNECT : request);
}

/* At the newest row with nothing unread: the envelope goes. */
static void mark_read(uint8_t slot) __z88dk_fastcall
{
    conversation_read(slot);
    if (last_unread == slot) last_unread = VIEW_LOBBY;
}

void conversation_sent(uint8_t slot) __z88dk_fastcall
{
    uint8_t flags = UI_INPUT;
    if (app_facts.open != slot) return;
    if (!app_facts.saved_list && conversation_state(slot)->scroll) {
        mark_read(slot);
        flags |= UI_CHAT | UI_LOBBY;
    }
    ui_render(flags);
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
        notify_join_as(view_peer_label(slot), " wants to chat", 1);
        show_question(asking());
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
        show_question(asking());
    }
    relist(slot);
}

void conversation_arrived(uint8_t slot) __z88dk_fastcall
{
    last_unread = slot;
    notify_join(MSG(MESSAGE_FROM), view_peer_label(slot));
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
    show_question(asking());
}

static void select_contact(uint8_t slot) __z88dk_fastcall
{
    const ConversationState *c = conversation_state(slot);
    if (app_facts.open != slot) prev_view = app_facts.open;
    app_facts.open = app_facts.selected = slot;
    app_facts.roster_focus = 0;
    if (!c->scroll) mark_read(slot);
    else if (last_unread == slot && !c->unread) last_unread = VIEW_LOBBY;
    ui_render(UI_LOBBY | UI_STATUS | UI_CHAT | UI_INPUT); show_question(0);
}

/* ENTER on a row. A request carries no message: an accepted contact's chat opens at once and
   its link comes up behind it; anyone else's chat opens when they accept. */
static void activate(uint8_t slot) __z88dk_fastcall
{
    uint8_t t;
    if (slot >= MAX_CONTACTS) return;
    t = trust_of(slot);
    point(slot, UI_LOBBY);
    if (t == TRUST_BLOCKED) ui_notify(blocked_notice);
    /* An offline contact opens nothing new; the chat it already has stays readable. */
    else if (!contacts_status(slot)->online) {
        if (conversation_has(slot)) select_contact(slot);
        else app_answer(slot, MSG(OFFLINE));
    }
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
    notify_join(view_peer_label(slot), text);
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
    if (asking()) return;
    for (i = 0; i < MAX_CONTACTS; ++i) {
        if (contacts_asking(i) && contact_listed(i)) {
            app_facts.roster_focus = FOCUS_CONTACTS;
            point(i, UI_LOBBY | UI_INPUT);
            return;
        }
    }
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

#ifndef OUIJA_HOST
/* The cartridge twins of the key handlers and the CONFIG helpers read the facts by offset and
   pass the notices as their catalogue references. */
OUIJA_STATIC_ASSERT(app_view_layout, offsetof(AppView, selected) == 1 && offsetof(AppView, open) == 2 &&
    offsetof(AppView, saved_list) == 3 && offsetof(AppView, saved_index) == 4 && offsetof(AppView, clock_valid) == 5 &&
    offsetof(AppView, clock_hour) == 6 && offsetof(AppView, roster_focus) == 10 && offsetof(AppView, cfg_tz) == 11 &&
    offsetof(AppView, cfg_theme) == 12 && offsetof(AppView, cfg_startup) == 13 && offsetof(AppView, cfg_filter) == 14 &&
    offsetof(AppView, cfg_dirty) == 15 && offsetof(AppView, cfg_hide_logo) == 16 && offsetof(AppView, cfg_name_edit) == 17);
OUIJA_STATIC_ASSERT(saved_config_layout, sizeof(SavedConfig) == 6 && offsetof(SavedConfig, utc_hours) == 1 &&
    offsetof(SavedConfig, theme) == 2 && offsetof(SavedConfig, startup) == 3 && offsetof(SavedConfig, filter) == 4 &&
    offsetof(SavedConfig, hide_logo) == 5);
OUIJA_STATIC_ASSERT(app_key_values, PANEL_FRIENDS == 1 && PANEL_BLOCKED == 2 && PANEL_HELP == 3 && PANEL_ABOUT == 4 &&
    PANEL_SETTINGS == 5 && PANEL_SOUNDS == 6 && SAVED_LIMIT == 32 && ROSTER_UNVERIFIED == 2 && SOUND_DISCONNECT == 1 &&
    SOUND_BIT_MASTER == 1 && SOUND_MASK_ALL == 0x1F && FOCUS_EDITOR == 0 && FOCUS_CONTACTS == 1 &&
    UI_ACTION_FAVORITE == 4 && UI_ACTION_CLOSE == 7 && TRUST_BLOCKED == 3 && MAX_CONTACTS == 128 &&
    UI_LOBBY == 1 && UI_STATUS == 2 && UI_CHAT == 4 && UI_INPUT == 8 &&
    offsetof(ContactProfile, online) == 15 && offsetof(ContactProfile, favorite) == 17 &&
    offsetof(ContactProfile, trust) == 18 && offsetof(ConversationState, draft_len) == 1 &&
    offsetof(ConversationState, cursor) == 2);
OUIJA_STATIC_ASSERT(app_key_notices, MESSAGE_SAVING_BLOCKS + 1u == 2 && MESSAGE_CHATS_FULL + 1u == 4 &&
    MESSAGE_LIST_UNCHANGED + 1u == 18 && MESSAGE_LIST_UNVERIFIED + 1u == 19 && MESSAGE_FRIEND_REMOVED + 1u == 20 &&
    MESSAGE_UNBLOCKED + 1u == 21 && MESSAGE_ACCEPTED + 1u == 22 && MESSAGE_REJECTED + 1u == 23 &&
    MESSAGE_OFFLINE_DRAFT + 1u == 24 && MESSAGE_SESSION_CLOSED + 1u == 26 && MESSAGE_DISCONNECT_CANCELLED + 1u == 28 &&
    MESSAGE_SAVING_SETTINGS + 1u == 67 && MESSAGE_SETTINGS_SAVED + 1u == 69 && MESSAGE_SETTINGS_UNSAVED + 1u == 70 &&
    MESSAGE_MENU_CONTACT_GONE + 1u == 75 && MESSAGE_SAVE_UNVERIFIED + 1u == 97);
#endif
#ifdef OUIJA_HOST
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
#else
static void cfg_apply_tz(int8_t from_tz, int8_t to_tz) __naked __z88dk_callee
{
    (void)from_tz; (void)to_tz;
    __asm
        pop hl
        pop de                      ; E = from, D = to
        push hl
        push de
        ld l,d
        call _net_set_utc_hours
        pop de
        ld a,(_app_facts+5)         ; clock_valid
        or a
        ret z
        ld a,e
        sub d
        ret z
        ld a,d
        ld c,a
        rlca
        sbc a,a
        ld b,a                      ; BC = to
        ld a,(_app_facts+6)
        ld l,a
        ld h,0
        add hl,bc
        ld a,e
        ld c,a
        rlca
        sbc a,a
        ld b,a                      ; BC = from
        or a
        sbc hl,bc                   ; HL = hour + to - from
        ld de,24
    ct_negative:
        bit 7,h
        jr z,ct_reduce
        add hl,de
        jr ct_negative
    ct_reduce:
        or a
        sbc hl,de
        jr nc,ct_reduce
        add hl,de
        ld a,l
        ld (_app_facts+6),a
        ret
    __endasm;
}
#endif

static void cfg_apply_filter(uint8_t target) __z88dk_fastcall
{
    if (contacts_filtered() != target) {
        contacts_toggle_favorites();
        settle();
    }
}

#ifdef OUIJA_HOST
static void cfg_sync_dirty(void)
{
    const SavedConfig *saved = saved_config();
    app_facts.cfg_dirty =
        sound_mask() != saved->sound_mask ||
        app_facts.cfg_tz != saved->utc_hours ||
        app_facts.cfg_theme != saved->theme ||
        app_facts.cfg_startup != saved->startup ||
        app_facts.cfg_filter != saved->filter ||
        app_facts.cfg_hide_logo != saved->hide_logo;
}

static void cfg_save(void)
{
    SavedConfig next;
    uint8_t result;
    next.sound_mask = sound_mask();
    next.utc_hours = app_facts.cfg_tz;
    next.theme = app_facts.cfg_theme;
    next.startup = app_facts.cfg_startup;
    next.filter = app_facts.cfg_filter;
    next.hide_logo = app_facts.cfg_hide_logo;
    ui_notify_now(MSG(SAVING_SETTINGS));
    result = saved_save_config(&next);
    if (result == 1) {
        app_facts.cfg_dirty = 0;
        if (app_facts.saved_list == PANEL_SETTINGS && app_facts.saved_index > 5) app_facts.saved_index = 5;
        else if (app_facts.saved_list == PANEL_SOUNDS && app_facts.saved_index > 4) app_facts.saved_index = 4;
        ui_notify_now(MSG(SETTINGS_SAVED));
    } else ui_notify_now(MSG_IF(result == SAVED_LIST_UNVERIFIED, SAVE_UNVERIFIED, SETTINGS_UNSAVED));
}
#else
/* Both getters only read: the mask is taken before the saved settings. */
static void cfg_sync_dirty(void) __naked
{
    __asm
        call _sound_mask
        push hl
        call _saved_config
        pop bc
        ld a,c
        cp (hl)                     ; sound_mask
        jr nz,cd_dirty
        ld de,_app_facts+11         ; cfg_tz, cfg_theme, cfg_startup, cfg_filter
        ld b,4
    cd_field:
        inc hl
        ld a,(de)
        cp (hl)
        jr nz,cd_dirty
        inc de
        djnz cd_field
        inc hl                      ; hide_logo follows filter; cfg_dirty stays at its old ABI offset
        ld a,(_app_facts+16)
        cp (hl)
        jr nz,cd_dirty
        xor a
        jr cd_set
    cd_dirty:
        ld a,1
    cd_set:
        ld (_app_facts+15),a
        ret
    __endasm;
}
/* The settings to save are a SavedConfig built on the stack; A keeps the result while its six bytes go. */
static void cfg_save(void) __naked
{
    __asm
        ld a,(_app_facts+16)        ; hide_logo
        push af
        inc sp
        ld hl,(_app_facts+13)       ; startup, filter
        push hl
        ld hl,(_app_facts+11)       ; utc_hours, theme
        push hl
        call _sound_mask
        ld a,l
        push af
        inc sp                      ; SP = the SavedConfig
        ld hl,67                    ; SAVING_SETTINGS
        call _ui_notify_now
        ld hl,0
        add hl,sp
        call _saved_save_config
        ld a,l
        pop hl
        pop hl
        pop hl
        or a
        ld hl,70                    ; SETTINGS_UNSAVED
        jp z,_ui_notify_now
        dec a
        ld hl,97                    ; SAVE_UNVERIFIED
        jp nz,_ui_notify_now
        ld (_app_facts+15),a
        ld hl,_app_facts+3
        ld a,(hl)                   ; saved_list
        inc hl                      ; saved_index
        ld b,5
        cp 5
        jr z,cs_clamp
        dec b
        cp 6
        jr nz,cs_saved
    cs_clamp:
        ld a,b
        cp (hl)
        jr nc,cs_saved
        ld (hl),b
    cs_saved:
        ld hl,69                    ; SETTINGS_SAVED
        jp _ui_notify_now
    __endasm;
}
#endif

/* CONFIG changes stay active for the session; only SAVE writes them (user decision 2026-12-07). */
static void saved_close(void)
{
    app_facts.saved_list = 0;
    app_facts.cfg_name_edit = 0;
    if (app_facts.open < MAX_CONTACTS && !conversation_state(app_facts.open)->scroll) mark_read(app_facts.open);
    ui_render(UI_CHAT | UI_INPUT | UI_STATUS | UI_LOBBY);
    show_question(asking());
}

static const uint8_t cfg_tabs[4] = {PANEL_SETTINGS, PANEL_SOUNDS, PANEL_FRIENDS, PANEL_BLOCKED};
static const uint8_t sound_preview[5] = {
    SOUND_CONNECT, SOUND_CONNECT, SOUND_REQUEST, SOUND_FAVORITE, SOUND_MESSAGE
};

/* Name persistence is independent of the pending SETTINGS/SOUNDS values. */
static void cfg_name_key(uint8_t key) __z88dk_fastcall
{
    uint8_t len = app_facts.cfg_name_edit;
    uint8_t opening = !len;
    if (opening) {
        const char *current = net_name();
        while (len < 12 && current[len]) { name_edit[len] = current[len]; ++len; }
    } else {
        --len;
        if (key == 3 || key == 27) {
            app_facts.cfg_name_edit = 0;
            ui_notify_now(MSG(NAME_CANCELLED));
            ui_render(UI_CHAT);
            return;
        }
        if (key == 13) {
            uint8_t i, result;
            for (i = 0; i < len && name_edit[i] == ' '; ++i) {}
            if (i == len) len = 0;
            name_edit[len] = 0;
            result = app_store_name(name_edit);
            if (result == 1) {
                app_facts.cfg_name_edit = 0;
                ui_notify_now(MSG(NAME_SAVED));
                ui_render(UI_CHAT | UI_STATUS | UI_LOBBY);
                return;
            }
            ui_notify_now(MSG_IF(result == SAVED_LIST_UNVERIFIED, SAVE_UNVERIFIED, NAME_UNSAVED));
        } else if (key == 12) {
            if (!len) return;
            --len;
        } else {
            if (key < 32 || key >= 127 || key == '"' || key == '\\' || len == 12) return;
            name_edit[len++] = key;
        }
    }
    name_edit[len] = '_';
    name_edit[len + 1] = 0;
    app_facts.cfg_name_edit = len + 1;
    if (opening) ui_render(UI_CHAT);
    else ui_draw_name();
}
#ifdef OUIJA_HOST
static void saved_key(uint8_t key) __z88dk_fastcall
{
    uint8_t i;
    if (app_facts.cfg_name_edit) { cfg_name_key(key); return; }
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
        uint8_t limit = app_facts.cfg_dirty ? 6u : 5u;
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
            } else if (app_facts.saved_index == 4) {
                app_facts.cfg_hide_logo ^= 1u;
            } else if (app_facts.saved_index == 5) {
                cfg_name_key(key);
                return;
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
                uint8_t bit = (uint8_t)(1u << app_facts.saved_index);
                /* SOUNDS switches every category; a category switches SOUNDS on, and sound_set_mask
                   turns it off with the last one (user decision 2026-12-07). */
                sound_set_mask(bit == SOUND_BIT_MASTER ? (sound_mask() ? 0 : SOUND_MASK_ALL)
                                                       : (sound_mask() ^ bit) | SOUND_BIT_MASTER);
                if (sound_mask() & bit) sound_play(sound_preview[app_facts.saved_index]);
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
#else
static void saved_key(uint8_t key) __naked __z88dk_fastcall
{
    (void)key;
    __asm
        ld a,(_app_facts+17)
        or a
        jp nz,_cfg_name_key
        ld a,l
        cp 3
        jp z,_saved_close
        cp 27
        jp z,_saved_close
        ld c,l                      ; C = key
        ld hl,_app_facts+3
        ld a,(hl)                   ; saved_list
        cp 3
        jr z,sk_help
        cp 4
        jr nz,sk_panel
    sk_help:                        ; HELP and ABOUT: a tab key flips between them
        call sk_tab_key
        ret nz
        ld a,7
        sub (hl)
        ld (hl),a
        ld l,6                      ; UI_CHAT | UI_STATUS
        jp _ui_render
    sk_panel:
        ld b,a                      ; B = saved_list
        call sk_tab_key
        jr nz,sk_not_tab
        ld hl,_cfg_tabs
        ld e,0
    sk_find:                        ; E = the tab of the list, 4 when it has none
        ld a,(hl)
        cp b
        jr z,sk_found
        inc hl
        inc e
        ld a,e
        cp 4
        jr nz,sk_find
    sk_found:
        ld a,c
        cp 8
        ld a,e
        jr nz,sk_next
        add a,2                     ; CS+5: three tabs on is one back
    sk_next:
        inc a
        and 3
        ld e,a
        ld d,0
        ld hl,_cfg_tabs
        add hl,de
        ld a,(hl)
        ld hl,_app_facts+3
        ld (hl),a
        cp 5
        jr c,sk_first
        inc hl
        ld (hl),0                   ; saved_index
        jp sk_render
    sk_first:
        call _saved_first
        jp sk_render
    sk_not_tab:
        ld hl,_app_facts+4          ; saved_index
        ld a,b
        ld e,5
        cp 5
        jr z,sk_config
        dec e
        cp 6
        jp nz,sk_lists
    sk_config:                      ; E = the last row without SAVE
        ld a,(_app_facts+15)        ; cfg_dirty
        or a
        jr z,sk_limit
        inc e
    sk_limit:
        ld a,c
        cp 10
        jr nz,sk_cfg_up
        ld a,(hl)
        cp e
        ret nc
        inc (hl)
        jp sk_render
    sk_cfg_up:
        cp 11
        jr nz,sk_cfg_enter
        ld a,(hl)
        or a
        ret z
        dec (hl)
        jp sk_render
    sk_cfg_enter:
        cp 13
        ret nz
        ld d,(hl)                   ; D = saved_index
        ld a,b
        cp 6
        jr z,sk_sound
        ld a,d
        cp 5
        jr nz,sk_setting
        ld l,c
        jp _cfg_name_key
    sk_setting:
        or a
        jr z,sk_tz
        dec a
        jr z,sk_theme
        dec a
        jr z,sk_startup
        dec a
        jr z,sk_filter
        dec a
        jp nz,sk_save
        ld hl,_app_facts+16         ; cfg_hide_logo
        ld a,(hl)
        xor 1
        ld (hl),a
        jp sk_dirty
    sk_filter:
        ld hl,_app_facts+14         ; cfg_filter
        ld a,(hl)
        xor 1
        ld (hl),a
        ld l,a
        call _cfg_apply_filter
        jr sk_dirty
    sk_startup:
        ld hl,_app_facts+13
        ld a,(hl)
        inc a
        and 3
        ld (hl),a
        jr sk_dirty
    sk_theme:
        ld hl,_app_facts+12
        ld a,(hl)
        and 3
        inc a
        ld (hl),a
        add a,48
        ld l,a
        call _ui_key
        jr sk_dirty
    sk_tz:
        ld hl,_app_facts+11
        ld a,(hl)
        ld e,a                      ; E = the previous offset
        xor 0x80
        cp 0x8E                     ; signed: from +14 it wraps to -12
        ld a,0xF4
        jr nc,sk_tz_set
        ld a,e
        inc a
    sk_tz_set:
        ld (hl),a
        ld d,a
        push de
        call _cfg_apply_tz
        jr sk_dirty
    sk_sound:                       ; D = the row: SOUNDS, then one row per category
        ld a,d
        cp 5
        jr nc,sk_save
        ld b,d
        inc b
        ld a,0x80
    sk_bit:
        rlca
        djnz sk_bit
        ld e,a                      ; E = 1 << row
        push de
        call _sound_mask
        pop de
        push de
        ld a,e
        dec a
        ld a,l
        jr nz,sk_category
        or a
        ld a,0
        jr nz,sk_set
        ld a,0x1F
        jr sk_set
    sk_category:
        xor e
        or 1
    sk_set:
        ld l,a
        call _sound_set_mask
        call _sound_mask
        pop de
        ld a,l
        and e
        jr z,sk_dirty
        ld e,d
        ld d,0
        ld hl,_sound_preview
        add hl,de
        ld l,(hl)
        call _sound_play
    sk_dirty:
        call _cfg_sync_dirty
        jr sk_render
    sk_save:
        call _cfg_save
    sk_render:
        ld l,7                      ; UI_CHAT | UI_STATUS | UI_LOBBY
        jp _ui_render
    sk_lists:                       ; FRIENDS and BLOCKED
        ld a,c
        cp 13
        jr z,sk_remove
        ld d,1
        cp 10
        jr z,sk_move
        cp 11
        ret nz
        ld d,255
    sk_move:                        ; D = the step to the next stored entry
        ld a,(hl)
        cp 32
        ret nc
        ld e,a
    sk_scan:
        ld a,e
        add a,d
        cp 32
        ret nc
        ld e,a
        push de
        ld h,a
        ld a,(_app_facts+3)
        dec a
        ld l,a
        push hl
        call _saved_entry
        pop de
        ld a,h
        or l
        jr z,sk_scan
        ld a,e
        ld (_app_facts+4),a
        jr sk_render
    sk_remove:
        ld a,(hl)
        cp 32
        ret nc
        ld a,b
        cp 2
        jr nz,sk_remove_entry
        ld hl,2                     ; SAVING_BLOCKS
        call _ui_notify_now
    sk_remove_entry:
        ld hl,(_app_facts+3)        ; L = saved_list, H = saved_index
        push hl
        call _roster_remove_saved
        ld a,l
        cp 3
        jr nc,sk_removed
        cp 2
        ld hl,19                    ; LIST_UNVERIFIED
        jp z,_ui_notify_now
        ld l,18                     ; LIST_UNCHANGED
        jp _ui_notify_now
    sk_removed:
        cp 4
        call z,_settle
        call _saved_first
        ld a,(_app_facts+3)
        dec a
        ld hl,20                    ; FRIEND_REMOVED
        jr z,sk_notify
        ld l,21                     ; UNBLOCKED
    sk_notify:
        call _ui_notify_now
        jr sk_render
    sk_tab_key:                     ; Z when C is 6, 8 or 9: a tab key
        ld a,c
        cp 6
        ret z
        cp 8
        ret z
        cp 9
        ret
    __endasm;
}
#endif

#ifdef OUIJA_HOST
static uint8_t menu_toggle_flags(void)
{
    uint8_t s = app_facts.selected, on = app_facts.connected && !contacts_local();
    if (s < MAX_CONTACTS) {
        if (contacts_profile(s)->favorite) on |= 2;
        if (trust_of(s) == TRUST_BLOCKED) on |= 4;
    }
    return on;
}
#endif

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
    else if (action != UI_MENU_CONSUMED) return;
    show_question(asking());
}

static void cancel_disconnect(void)
{
    confirm_disconnect = 0;
    ui_notify(MSG(DISCONNECT_CANCELLED));
    show_question(asking());
}

#ifdef OUIJA_HOST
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
    } else if (key) {
        ui_consume_confirmation(key);
        cancel_disconnect();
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
            contacts_answer(app_facts.selected, 1);
            if (!contact_listed(app_facts.selected)) contacts_toggle_favorites();
            select_contact(app_facts.selected); net_request(app_facts.selected); ui_notify(MSG(ACCEPTED));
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
        if (key != 7 || app_facts.cfg_name_edit) { saved_key(key); return; }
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
        if (app_facts.selected < MAX_CONTACTS) {
            if (app_facts.selected == app_facts.open) select_contact(app_facts.open);
            else activate(app_facts.selected);
        }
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
        if (!c->draft_len) {
            if (c->scroll) app_menu_open();
            return;
        }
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
#else
/* The C twin above, with disconnect_answer, in_editor and menu_toggle_flags in line. C keeps the key. */
void app_key(uint8_t key) __naked __z88dk_fastcall
{
    (void)key;
    __asm
        ld c,l
        ld a,l
        cp 134                      ; CS+ENTER: LIVE in the editor, ENTER elsewhere
        jr nz,ak_confirm
        call ak_editor
        ld c,130
        jr z,ak_confirm
        ld c,13
    ak_confirm:
        ld a,(_confirm_disconnect)
        or a
        jr z,ak_asking
        ld a,c
        or a
        ret z                       ; no key event
        or 32
        cp 121                      ; y
        jr z,ak_disconnect
        ld l,c
        call _ui_consume_confirmation
        jp _cancel_disconnect
    ak_disconnect:
        ld a,(_app_facts)           ; connected
        push af
        ld l,c
        call _ui_consume_confirmation
        call _net_close
        call _reset_session
        call _ui_menu_hide
        ld l,0
        call _ui_ask
        ld hl,26                    ; SESSION_CLOSED
        call _ui_notify
        ld l,15                     ; UI_LOBBY | UI_STATUS | UI_CHAT | UI_INPUT
        call _ui_render
        pop af
        or a
        ret z
        ld l,1                      ; SOUND_DISCONNECT
        jp _sound_play
    ak_asking:
        push bc
        ld hl,(_app_facts+1)        ; selected
        call _contacts_asking
        ld a,l
        sub 1
        sbc a,a                     ; NZ when the selected row does not ask
        jr nz,ak_asked
        call _ui_menu_shown
        ld a,l
        or a
        jr nz,ak_asked
        ld a,(_app_facts+3)         ; saved_list
        or a
    ak_asked:
        pop bc
        jr nz,ak_panel              ; NZ: no Y/N question on the notice line
        ld a,c
        or 32
        cp 121                      ; y
        jr z,ak_yes
        cp 110                      ; n
        jr z,ak_no
        ld a,c
        cp 3
        jr z,ak_back
        cp 27
        jr nz,ak_panel
    ak_back:
        ld a,(_app_facts+2)
        ld l,a
        ld h,1                      ; UI_LOBBY
        push hl
        call _point
        ret
    ak_yes:
        ld l,c
        call _ui_consume_confirmation
        ld hl,(_app_facts+1)
        call _conversation_open
        ld a,l
        or a
        ld hl,4                     ; CHATS_FULL
        jp z,_ui_notify
        ld a,(_app_facts+1)
        ld l,a
        ld h,1
        push hl
        call _contacts_answer
        ld hl,(_app_facts+1)
        call _contact_listed
        ld a,l
        or a
        call z,_contacts_toggle_favorites
        ld hl,(_app_facts+1)
        call _select_contact
        ld hl,(_app_facts+1)
        call _net_request
        ld hl,22                    ; ACCEPTED
        jp _ui_notify
    ak_no:
        ld l,c
        call _ui_consume_confirmation
        ld a,(_app_facts+1)
        ld l,a
        ld h,0
        push hl
        call _contacts_answer
        ld hl,(_app_facts+1)
        call _net_reject
        ld l,0
        call _ui_ask
        ld hl,23                    ; REJECTED
        call _ui_notify
        ld hl,(_app_facts+1)
        jp _relist
    ak_panel:
        ld a,(_app_facts+3)
        or a
        jr z,ak_menu
        ld l,c
        ld a,(_app_facts+17)
        or a
        jp nz,_saved_key
        ld a,c
        cp 7
        ld l,c
        jp nz,_saved_key
        push bc
        call _saved_close
        pop bc
    ak_menu:
        ld a,c
        cp 7
        jr nz,ak_menu_key
        xor a
        ld (_menu_contact_lost),a
        push bc
        ld c,a                      ; C = the menu flags
        ld a,(_app_facts)
        or a
        jr z,ak_flags
        call _contacts_local
        pop bc
        push bc
        ld c,0
        ld a,l
        or a
        jr nz,ak_flags
        inc c                       ; connected and ONLINE
    ak_flags:
        ld a,(_app_facts+1)
        cp 128
        jr nc,ak_toggle
        push bc
        ld l,a
        call _contacts_profile
        pop bc
        ld de,17
        add hl,de
        ld a,(hl)                   ; favorite
        or a
        jr z,ak_blocked
        set 1,c
    ak_blocked:
        inc hl
        ld a,(hl)                   ; trust
        cp 3
        jr nz,ak_toggle
        set 2,c
    ak_toggle:
        ld l,c
        call _ui_menu_toggle
        pop bc
    ak_menu_key:
        push bc
        ld l,c
        call _ui_menu_key
        pop bc
        ld a,l
        or a
        jr z,ak_keys
        ld e,a                      ; E = the action
        ld a,(_menu_contact_lost)
        or a
        jr z,ak_action
        ld a,e
        sub 4                       ; FAVORITE to CLOSE need the contact the menu opened on
        cp 4
        jr nc,ak_action
        ld hl,75                    ; MENU_CONTACT_GONE
        jp _ui_notify_now
    ak_action:
        ld l,e
        jp _app_action
    ak_keys:
        ld a,c
        cp 3
        jr z,ak_break
        cp 27
        jr nz,ak_vertical
    ak_break:
        ld a,(_app_facts+2)
        cp 128
        ret nc
        ld hl,_app_facts+10         ; roster_focus
        ld a,(hl)
        dec a
        ret z
        ld (hl),1                   ; FOCUS_CONTACTS
        ld l,11                     ; UI_LOBBY | UI_STATUS | UI_INPUT
        jp _ui_render
    ak_vertical:
        cp 11
        jr z,ak_rows
        cp 10
        jr nz,ak_page
    ak_rows:
        push bc
        call ak_editor
        pop bc
        jr nz,ak_move
        ld a,c
        sub 10
        xor 1                       ; down for key 10
        ld l,a
        jp _scroll_chat
    ak_page:
        cp 8
        jr z,ak_page_side
        cp 9
        jr nz,ak_fast
    ak_page_side:
        call ak_away
        jr z,ak_fast
    ak_move:
        ld l,c
        jp _move_contact
    ak_fast:
        ld a,c
        cp 6
        jp z,_fast_reply
        sub 128                     ; 128 to 133: older, newer and menu, twice
        jr c,ak_enter
        cp 6
        jr nc,ak_enter
        cp 3
        jr c,ak_scroll
        sub 3
    ak_scroll:
        cp 2
        jp nc,_app_menu_open
        ld l,a
        jp _scroll_chat
    ak_enter:
        ld a,c
        cp 13
        jr nz,ak_type
        call ak_away
        jr z,ak_type
        ld hl,(_app_facts+1)        ; L = selected, H = open
        ld a,l
        cp 128
        ret nc
        cp h
        jp nz,_activate
        jp _select_contact
    ak_type:                        ; typing goes to the open chat: so does the cursor
        ld a,(_app_facts+10)
        or a
        ret nz
        ld a,(_app_facts+2)
        cp 128
        ret nc
        ld hl,(_app_facts+1)
        ld a,l
        cp h
        jr z,ak_profile
        push bc
        ld l,h
        ld h,1                      ; UI_LOBBY
        push hl
        call _point
        pop bc
    ak_profile:
        push bc
        ld hl,(_app_facts+2)
        call _contacts_profile
        ld de,18
        add hl,de
        ld a,(hl)                   ; trust
        cp 3
        jr z,ak_done
        dec hl
        dec hl
        dec hl
        push hl                     ; &online
        ld hl,(_app_facts+2)
        call _conversation_state
        pop de
        pop bc
        inc hl                      ; &draft_len
        ld a,c
        cp 13
        jr nz,ak_edit
        ld a,(hl)
        or a
        jr z,ak_empty_enter
        ld a,(_app_facts)
        or a
        jr z,ak_offline
        ld a,(de)
        or a
        jr z,ak_offline
        ld hl,(_app_facts+2)
        jp _conversation_send
    ak_empty_enter:
        ld de,4                     ; draft_len + 4 = scroll
        add hl,de
        ld a,(hl)
        or a
        ret z
        jp _app_menu_open
    ak_offline:
        ld hl,24                    ; OFFLINE_DRAFT
        jp _ui_notify
    ak_done:
        pop bc
        ret
    ak_edit:                        ; HL = &draft_len: the edit starts at the cursor, at most draft_len
        ld a,(hl)
        inc hl
        cp (hl)
        jr c,ak_old
        ld a,(hl)
    ak_old:
        push hl                     ; &cursor
        ld b,a                      ; B = old
        push bc
        ld a,(_app_facts+2)
        ld l,a
        ld h,c
        push hl
        call _conversation_edit
        pop bc
        pop de
        ld a,l
        or a
        ret z
        ld a,(de)                   ; the cursor after the edit
        cp b
        jr c,ak_from
        ld a,b
    ak_from:                        ; nothing before here changed
        ld e,a
        ld a,c
        cp 8
        jr z,ak_side
        cp 9
        jr nz,ak_dirty
    ak_side:
        set 7,e                     ; a cursor move leaves the text in place
    ak_dirty:
        ld l,e
        call _ui_input_dirty
        ld l,8                      ; UI_INPUT
        jp _ui_render
    ak_away:                        ; NZ when the cursor is off the open chat or on the list
        ld a,(_app_facts+10)
        or a
        ret nz
        ld hl,(_app_facts+1)
        ld a,l
        cp h
        ret
    ak_editor:                      ; Z when the open chat editor has the keys
        ld a,(_app_facts+2)
        cp 128
        jr nc,ak_not_editor
        ld a,(_app_facts+10)
        or a
        jr nz,ak_not_editor
        ld hl,(_app_facts+1)
        ld a,l
        cp h
        jr nz,ak_not_editor
        call _ui_menu_shown
        ld a,l
        or a
        jr nz,ak_not_editor
        ld a,(_app_facts+3)
        or a
        jr nz,ak_not_editor
        ld a,(_confirm_disconnect)
        or a
        ret
    ak_not_editor:
        or 255
        ret
    __endasm;
}
#endif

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
    settle();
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
        ui_ask(UI_ASK_DISCONNECT);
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
    if (on) remember_friend(slot);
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
    app_facts.cfg_name_edit = 0;
    app_facts.saved_list = mode;
    if (mode <= PANEL_BLOCKED) saved_first();
    else if (mode == PANEL_SETTINGS) {
        if (!app_facts.cfg_dirty) { /* unsaved session values stay as they are */
            const SavedConfig *cfg = saved_config();
            app_facts.cfg_tz = cfg->utc_hours;
            app_facts.cfg_startup = cfg->startup;
            app_facts.cfg_hide_logo = cfg->hide_logo;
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

static void clock_tick(void)
{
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
void app_tick(void) { conversation_tick(); clock_tick(); }
