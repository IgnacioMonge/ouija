/* Exercise the production P2P application model against a scripted network boundary. */
#include "app.h"
#include "view.h"
#include "session_events.h"
#include "net.h"
#include "saved.h"
#include "contacts.h"
#include "conversation.h"
#include "peer_directory.h"
#include "ui.h"
#include "history.h"
#include "memory.h"
#include "sound.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Read-only views of the application's session, as the renderer sees them. */
#define view (app_test_session()->open)
#define selected (app_test_session()->selected)
#define connected (app_test_session()->connected)
#define saved_list (view_app()->saved_list)
#define saved_index (view_app()->saved_index)
#define clock_valid (view_app()->clock_valid)
#define clock_hour (view_app()->clock_hour)
#define clock_minute (view_app()->clock_minute)
#define clock_second (view_app()->clock_second)
#define local_state (contacts_local())
#define favorites_only (contacts_filtered())

static char sent[TEXT_MAX + 1], favorite_serial[17];
static unsigned draws, chat_renders, chat_scrolls, closes, connects, sends, cancels, favorites, forgets, resets;
static uint8_t sent_slot, sent_state, favorite_value;
static uint16_t sent_seq;
static int send_failure, state_failure, favorite_failure, history_failure;
static int lists_fail, config_fail, config_save_fail;
static SavedConfig saved_cfg = {SOUND_MASK_ALL, 1, 1, 0, 0, 0};
static unsigned config_saves;
static unsigned name_saves;
static uint8_t name_save_failure;
static char saved_alias[13], current_name[13] = "Ignacio";
static int8_t last_utc_hours = 1;
static uint8_t last_ui_key;
static unsigned history_writes, history_fail_at;
static char history_rows[MAX_CONTACTS * HISTORY_ROWS][64];
static unsigned clock_updates, notices, net_requests, rejects;
static uint8_t render_flags;
static uint8_t request_slot, reject_slot;
static int request_failure;
static char last_notice[64];
static const char ada[] = "aaaaaaaaaaaaaaaa", bruno[] = "bbbbbbbbbbbbbbbb";
uint8_t saved_load_all(void) { return !lists_fail; }
uint8_t saved_load_config(void) { return !config_fail; }
uint8_t saved_save_config(const SavedConfig *cfg) __z88dk_fastcall { if (config_save_fail) return config_save_fail == 2 ? 2 : 0; saved_cfg = *cfg; ++config_saves; return 1; }
const SavedConfig *saved_config(void) { return &saved_cfg; }
const char *saved_load_name(void) { return saved_alias; }
uint8_t saved_store_name(const char *text) __z88dk_fastcall {
    if (name_save_failure) return name_save_failure == 2 ? 2 : 0;
    assert(strlen(text) <= 12);
    strcpy(saved_alias, text); ++name_saves; return 1;
}
void net_set_alias(const char *text) __z88dk_fastcall { strcpy(current_name, *text ? text : "Ignacio"); }
const char *history_read(uint16_t key) { return key < MAX_CONTACTS * HISTORY_ROWS ? history_rows[key] : 0; }
uint8_t history_write(uint16_t key, const char *text) {
    if (++history_writes == history_fail_at) return 0;
    if (history_failure || key >= MAX_CONTACTS * HISTORY_ROWS) return 0;
    strncpy(history_rows[key], text, 63); history_rows[key][63] = 0; return 1;
}
void ui_init(void) {}
void ui_render(uint8_t flags) { render_flags = flags; if (flags & UI_CHAT) chat_renders++; if (flags & UI_STATUS) clock_updates++; draws++; }
uint8_t ui_chat_room(uint8_t rows) { assert(rows && rows <= 6); draws++; return CHAT_ROWS - rows; }
void ui_chat_row(uint8_t index, const char *line) __z88dk_callee { assert(index < CHAT_ROWS && line && *line); }
void ui_draw_name(void) { draws++; }
void ui_chat_scroll(uint8_t older) { (void)older; chat_scrolls++; draws++; }
void ui_tick(void) {}
uint8_t ui_question_frame(void) { return 0; }
void net_poll_peers(void) {}
void ui_key(uint8_t key) { last_ui_key = key; }
uint8_t ui_theme(void) { return last_ui_key ? last_ui_key - '0' : 1; }
void ui_consume_confirmation(uint8_t key) { (void)key; }
static uint8_t ui_menu_visible;
uint8_t ui_menu_key(uint8_t key) {
    if (ui_menu_visible && (key == 3 || key == 27)) {
        ui_menu_visible = 0; return UI_MENU_CONSUMED;
    }
    return 0;
}
void ui_menu_toggle(uint8_t flags) { (void)flags; }
uint8_t ui_menu_shown(void) { return ui_menu_visible; }
void ui_menu_hide(void) { ui_menu_visible = 0; }
void ui_input_dirty(uint8_t spec) { (void)spec; }
void ui_chat_mark(uint8_t row, char marker) { (void)row; (void)marker; draws++; }
void ui_notify(const char *s) { strncpy(last_notice, memory_text(s), sizeof last_notice - 1); draws++; notices++; }
void ui_request(const char *name) { ui_notify(name); }
void ui_notify_now(const char *s) { ui_notify(s); }
static uint8_t asked;
void ui_ask(uint8_t on) { asked = on; }
void frame_wait(void) {}
char *net_identify(void) { static char scratch[141]; return scratch; }
void net_connect(void) { connects++; }
void net_close(void) { closes++; }
void net_forget_all(void) { resets++; }
void net_poll(void) {}
void net_cancel_send(void) { cancels++; }
void net_forget(uint8_t slot) { assert(slot < MAX_CONTACTS && contacts_profile(slot)->id); forgets++; }
void net_block(uint8_t slot) { assert(contacts_profile(slot)->trust == TRUST_BLOCKED); net_forget(slot); }
uint8_t net_request(uint8_t slot) { net_requests++; request_slot = slot; return !request_failure; }
void net_reject(uint8_t slot) { rejects++; reject_slot = slot; }
static uint8_t holds[MAX_CONTACTS];
uint8_t net_hold(uint8_t slot) { assert(slot < MAX_CONTACTS); return holds[slot]; }
uint8_t net_send_message(uint8_t slot, uint16_t seq, const char *text) {
    sends++; sent_slot = slot; sent_seq = seq; strcpy(sent, text); return !send_failure;
}
uint8_t net_set_state(uint8_t state) {
    sent_state = state;
    if (state_failure) return 0;
    return 1;
}
void net_set_utc_hours(int8_t hours) __z88dk_fastcall { last_utc_hours = hours; }
const char *net_service(void) { return "ouijazx.dev"; }
const char *net_name(void) { return current_name; }
uint8_t saved_set_favorite(const char *serial, uint8_t value) {
    favorites++; favorite_value = value;
    if (!favorite_failure) strcpy(favorite_serial, value ? serial : "");
    return !favorite_failure;
}
const char *saved_friend_name(uint8_t index) __z88dk_fastcall { (void)index; return NULL; }
const char *saved_cached_friend(const char *serial) __z88dk_fastcall { (void)serial; return NULL; }
uint8_t saved_store_friend(const char *serial, const char *name) __z88dk_callee
{ (void)serial; (void)name; return 1; }
uint8_t saved_is_favorite(const char *serial) { return !strcmp(serial, favorite_serial); }
static unsigned blocks, unblocks;
static int block_failure;
static char blocked_serial[17];
uint8_t saved_set_blocked(const char *serial, uint8_t value) {
    assert(serial && serial[0]);
    assert(!strcmp(last_notice, "Saving block list..."));
    if (value) blocks++; else unblocks++;
    if (!block_failure) strcpy(blocked_serial, value ? serial : "");
    return !block_failure;
}
uint8_t saved_is_blocked(const char *serial) { return !strcmp(serial, blocked_serial); }
static char saved_entries[2][SAVED_LIMIT][17];
static uint8_t saved_unavailable[2];
const char *saved_entry(uint8_t list, uint8_t index) {
    return list < 2 && index < SAVED_LIMIT && !saved_unavailable[list] && saved_entries[list][index][0]
        ? saved_entries[list][index] : 0;
}
uint8_t saved_ready(uint8_t list) { return list < 2 && !saved_unavailable[list]; }
uint8_t saved_remove(uint8_t list, uint8_t index) {
    const char *id = saved_entry(list, index);
    if (list && id) assert(!strcmp(last_notice, "Saving block list..."));
    if (!id || (list ? block_failure : favorite_failure)) return 0;
    if (!strcmp(id, list ? blocked_serial : favorite_serial)) (list ? blocked_serial : favorite_serial)[0] = 0;
    saved_entries[list][index][0] = 0;
    return 1;
}
/* Up/down as a user moves the list: from the open chat's editor, where they scroll, BREAK comes first. */
static void nav(uint8_t key) {
    if (!saved_list && !ui_menu_visible && view < MAX_CONTACTS && selected == view && !view_app()->roster_focus) app_key(3);
    app_key(key);
}
/* What opening a chat takes: the cursor, ENTER, and the peer's link when it had to be asked. */
/* The cursor walks the display order, not slots: up to the first row, then down to the slot. */
static void seek(uint8_t slot) {
    unsigned i;
    /* In the open chat's editor up/down scroll its history: BREAK hands them to the list first. */
    for (i = 0; i < MAX_CONTACTS && selected != slot; ++i) nav(11);
    for (i = 0; i < MAX_CONTACTS && selected != slot; ++i) nav(10);
    assert(selected == slot);
}
/* What Comunicación does when a pairing completes: the link takes a chat, then accepts. */
static void link_up(uint8_t slot) { assert(app_link_allowed(slot)); app_linked(slot); }
static void open_chat(uint8_t slot) {
    seek(slot);
    if (view != slot) { app_key(13); link_up(slot); }
    assert(view == slot);
}
/* USER > CLOSE frees the chat with its history; ENTER opens a fresh one. */
static void reopen(uint8_t slot) {
    app_action(UI_ACTION_CLOSE);
    assert(!conversation_has(slot) && view == VIEW_LOBBY);
    open_chat(slot);
    assert(conversation_has(slot) && !conversation_state(slot)->history_count);
}
static void ready(void) {
    app_connect(); app_ready("Ignacio");
    assert(app_peer(ada, "Ada_lab", 1) == 0);
    assert(app_peer(bruno, "Bruno_lab", 1) == 1);
    assert(connected && contacts_profile(0)->id == 1 && contacts_profile(1)->id == 2);
    if (view == VIEW_LOBBY) open_chat(0);
}
static void type(const char *s) { while (*s) app_key(*s++); }

static void forget_contact(void) {
    unsigned i, before;
    char serial[17], text[TEXT_MAX + 1];
    ContactProfile empty_peer = {0};
    ConversationState empty_chat = {0};
    app_init(); ready();
    for (i = 2; i < MAX_CONTACTS; ++i) {
        snprintf(serial, sizeof serial, "%016x", i);
        assert(app_peer(serial, "Extra", 1) == i);
    }
    assert(app_peer("cccccccccccccccc", "New", 1) == MAX_CONTACTS);
    type("pending"); app_key(13); before = forgets;
    app_action(UI_ACTION_FORGET); assert(forgets == before && view == 0 && contacts_profile(0)->id);
    open_chat(1); type("discard draft");
    if (!contacts_profile(1)->favorite) app_action(UI_ACTION_FAVORITE);
    app_action(UI_ACTION_FORGET); /* An ACK pending for a different contact is preserved. */
    assert(forgets == before + 1 && view == VIEW_LOBBY && selected == 0);
    assert(!memcmp(contacts_profile(1), &empty_peer, sizeof empty_peer) &&
           !memcmp(conversation_state(1), &empty_chat, sizeof empty_chat) && !*peer_serial(1) && !conversation_state(1)->cursor);
    app_receipt(0, sent_seq); assert(!conversation_state(0)->draft_len && history_rows[0][0] == '+');
    assert(app_peer("cccccccccccccccc", "New", 1) == 1);
    assert(!contacts_profile(1)->favorite && !conversation_state(1)->history_count && !conversation_state(1)->draft_len);
    seek(1); app_action(UI_ACTION_FORGET);
    assert(app_peer(bruno, "Bruno returns", 1) == 1 && contacts_profile(1)->favorite);
    memset(text, 'x', TEXT_MAX); text[TEXT_MAX] = 0;
    link_up(1); history_writes = 0; history_fail_at = 2;
    assert(!app_receive(1, 99, text)); history_fail_at = 0;
    seek(1); app_action(UI_ACTION_FORGET);
    assert(app_peer("cccccccccccccccc", "New", 1) == 1);
    assert(!app_receive(1, 1, "no chat")); link_up(1);
    assert(app_receive(1, 1, "fresh") && conversation_state(1)->history_count == 1);
    assert(!strcmp(history_rows[HISTORY_ROWS], "> FRESH"));
    for (i = 0; i < MAX_CONTACTS; ++i) app_action(UI_ACTION_FORGET);
    assert(view == VIEW_LOBBY && selected == VIEW_LOBBY);
    before = forgets; app_action(UI_ACTION_FORGET); assert(forgets == before);
    assert(app_peer(ada, "Ada", 1) == 0 && view == VIEW_LOBBY && selected == 0 && !conversation_state(0)->history_count);
}

static void send_restores_input(void) {
    app_init(); ready();
    type("uno"); app_key(13);
    assert(!conversation_state(0)->draft_len && !strcmp(sent, "uno"));
    type("dos"); app_send_failed("x"); /* a newer draft is never overwritten */
    assert(!strcmp(conversation_draft(0), "dos") && history_rows[0][0] == '!');
    app_key(13); assert(!conversation_state(0)->draft_len && !strcmp(sent, "dos"));
    app_disconnect("Corte"); /* unknown outcome: the text returns for review */
    assert(!strcmp(conversation_draft(0), "dos") && conversation_state(0)->cursor == 3 && history_rows[1][0] == '?');
}

static void consent(void) {
    unsigned before, old_forgets, old_resets;
    favorite_serial[0] = 0; app_init(); ready();
    assert(contacts_profile(0)->trust == TRUST_ACCEPTED && contacts_profile(1)->trust == TRUST_NONE && view == 0);
    before = notices; app_request(1); app_request(1); /* net calls it once per pairing attempt */
    assert(contacts_profile(1)->trust == TRUST_REQUEST && notices == before + 2 && !strcmp(last_notice, "Bruno_lab wants to chat"));
    type("hola"); app_key(13);
    app_action(UI_ACTION_BLOCK); assert(!blocks && contacts_profile(0)->id); /* its ACK is still pending */
    app_receipt(0, sent_seq);
    nav(11); assert(view == 0 && selected == 1 && asked); /* REQUESTS leads; its chat stays closed */
    nav(10); assert(view == 0 && selected == 0 && !asked && contacts_profile(1)->trust == TRUST_REQUEST);
    nav(11); app_key(3); assert(view == 0 && selected == 0 && !asked && contacts_profile(1)->trust == TRUST_REQUEST); /* BREAK leaves it */
    nav(11); app_key('Y');
    assert(contacts_profile(1)->trust == TRUST_ACCEPTED && view == 1 && selected == 1 && !asked && !conversation_state(1)->draft_len);
    app_action(UI_ACTION_FORGET); assert(!contacts_profile(1)->id && !contacts_profile(1)->trust);
    assert(view == VIEW_LOBBY && selected == 0 && app_peer(bruno, "Bruno_lab", 1) == 1 && contacts_profile(1)->trust == TRUST_NONE);
    nav(10); assert(selected == 1 && view == VIEW_LOBBY);
    app_action(UI_ACTION_FAVORITE); assert(contacts_profile(1)->favorite && contacts_profile(1)->trust == TRUST_ACCEPTED);
    app_action(UI_ACTION_FAVORITE); assert(!contacts_profile(1)->favorite && contacts_profile(1)->trust == TRUST_ACCEPTED);
    app_key(13); assert(view == 1); /* accepted: ENTER opens at once */
    block_failure = 1; app_action(UI_ACTION_BLOCK); assert(blocks == 1 && view == 1 && contacts_profile(1)->trust == TRUST_ACCEPTED);
    block_failure = 0; old_forgets = forgets; type("kept"); app_action(UI_ACTION_BLOCK);
    /* BLOCK keeps the row, chat, history and draft; its link and visible panel close. */
    assert(blocks == 2 && forgets == old_forgets + 1 && contacts_profile(1)->id && contacts_profile(1)->trust == TRUST_BLOCKED);
    assert(view == VIEW_LOBBY && selected == 1 && contact_listed(1) && !asked);
    assert(conversation_has(1) && !strcmp(conversation_draft(1), "kept"));
    type("x"); app_key(13); assert(!strcmp(conversation_draft(1), "kept")); /* keys never reach it */
    nav(11); app_key(13); assert(view == 0);
    nav(10); app_key(13); assert(view == 0 && selected == 1); /* ENTER on a blocked row opens nothing */
    app_action(UI_ACTION_FAVORITE); assert(contacts_profile(1)->favorite && contacts_profile(1)->trust == TRUST_BLOCKED); /* never unblocks */
    app_action(UI_ACTION_FORGET); assert(!contacts_profile(1)->id && view == 0); /* FORGET reaches the blocked row */
    view = selected = VIEW_LOBBY; /* the block persists and a blocked newcomer never opens */
    assert(app_peer(bruno, "Bruno_lab", 1) == 1 && contacts_profile(1)->trust == TRUST_BLOCKED && view == VIEW_LOBBY);
    selected = VIEW_LOBBY; ui_menu_visible = 1; /* an open menu keeps its target: a newcomer waits */
    assert(app_peer("cccccccccccccccc", "Carla", 1) == 2 && selected == VIEW_LOBBY); ui_menu_visible = 0;
    nav(10); assert(view == VIEW_LOBBY && selected == 0); /* direct link first */
    seek(1); /* blocking takes precedence over the saved star */
    app_action(UI_ACTION_BLOCK); /* UNBLCK opens nothing; the favourite is accepted again */
    assert(!strcmp(last_notice, "Contact unblocked"));
    assert(unblocks == 1 && contacts_profile(1)->trust == TRUST_ACCEPTED && view == VIEW_LOBBY && selected == 1);
    /* Only Y confirms DISCNT. An idle scan keeps the question, every other key cancels. */
    before = closes; app_action(UI_ACTION_STATE_ONLINE);
    assert(connected && closes == before && asked == UI_ASK_DISCONNECT);
    app_key(0); assert(asked == UI_ASK_DISCONNECT);
    app_key('x');
    assert(connected && closes == before && contacts_count() && !asked && !strcmp(last_notice, "Disconnect cancelled"));
    old_resets = resets; app_action(UI_ACTION_STATE_ONLINE); app_key('y');
    assert(!connected && closes == before + 1 && !contacts_count() && view == VIEW_LOBBY && selected == VIEW_LOBBY &&
           !strcmp(last_notice, "Session closed")); /* DISCNT */
    assert(resets == old_resets + 1); /* the slots are gone, and with them what each one had delivered */
    before = connects; app_action(UI_ACTION_STATE_BUSY); assert(connects == before + 1 && local_state == 2);
    before = connects; app_action(UI_ACTION_STATE_ONLINE); assert(connects == before + 1 && !local_state);
    assert(app_peer(ada, "Ada", 1) == 0 && app_peer(bruno, "Bruno", 1) == 1);
    /* N rejects: the requester hears it, its row stays under the cursor and the open chat too. */
    before = rejects; app_init(); ready(); app_request(1); seek(1); app_key('n');
    assert(rejects == before + 1 && reject_slot == 1 && contacts_profile(1)->id && contacts_profile(1)->trust == TRUST_NONE);
    assert(view == 0 && selected == 1 && !asked && !strcmp(last_notice, "Request rejected"));
    /* A request never closes an open chat or blocks moving away/typing; Y still accepts on its row. */
    app_request(0); assert(view == 0 && selected == 1);
    nav(11); assert(view == 0 && selected == 0 && asked);
    before = net_requests; app_key('y');
    assert(view == 0 && contacts_profile(0)->trust == TRUST_ACCEPTED && !asked && net_requests == before + 1 && request_slot == 0);
}

/* The cursor only points. ENTER asks with no message; the chat opens when the link comes up. */
static void chat_requests(void) {
    unsigned before, n;
    favorite_serial[0] = blocked_serial[0] = 0; app_init(); app_connect(); app_ready("Ignacio");
    assert(view == VIEW_LOBBY && selected == VIEW_LOBBY);
    assert(app_peer(ada, "Ada", 1) == 0 && app_peer(bruno, "Bruno", 1) == 1);
    assert(view == VIEW_LOBBY && selected == 0); /* the cursor waits on the first row */
    n = net_requests; nav(10); nav(11); nav(10);
    assert(view == VIEW_LOBBY && selected == 1 && net_requests == n);
    type("x"); assert(!conversation_state(1)->draft_len && !conversation_state(1)->cursor); /* no chat, no input */
    before = sends; app_key(13);
    assert(net_requests == n + 1 && request_slot == 1 && sends == before && !strcmp(last_notice, "Chat request sent"));
    assert(view == VIEW_LOBBY && contacts_profile(1)->trust == TRUST_NONE && !conversation_state(1)->history_count);
    request_failure = 1; app_key(13); request_failure = 0;
    assert(!strcmp(last_notice, "Chat request not sent") && view == VIEW_LOBBY);
    link_up(1); /* accepted, and the cursor is still there */
    assert(contacts_profile(1)->trust == TRUST_ACCEPTED && view == 1 && selected == 1 && !strcmp(last_notice, "Bruno accepted your request"));
    n = notices; link_up(1); assert(notices == n && view == 1); /* a relink says nothing */
    /* Typing belongs to the open chat; down in its editor scrolls and leaves the cursor there. */
    app_key(10); assert(selected == 1 && view == 1);
    type("y"); assert(selected == 1 && !strcmp(conversation_draft(1), "y") && !conversation_state(0)->draft_len);
    app_key(12);
    /* Accepted with the cursor elsewhere: the chat waits, and ENTER opens it at once. */
    seek(0); app_key(13); seek(1); link_up(0);
    assert(contacts_profile(0)->trust == TRUST_ACCEPTED && view == 1 && selected == 1);
    nav(11); n = net_requests; app_key(13);
    assert(view == 0 && selected == 0 && net_requests == n + 1);
    app_answer(1, " rejected your request"); assert(!strcmp(last_notice, "Bruno rejected your request"));
    /* Incoming request while chatting never locks navigation or drafts. */
    app_init(); ready(); open_chat(0); type("keep");
    app_request(1); assert(view == 0 && selected == 0 && !asked && !strcmp(last_notice, "Bruno_lab wants to chat"));
    nav(11); assert(selected == 1 && asked && contacts_profile(1)->trust == TRUST_REQUEST); /* above the open chat */
    nav(10); assert(selected == 0 && !asked && view == 0);
    app_key(13); type("!"); assert(!strcmp(conversation_draft(0), "keep!")); /* ENTER returns to the editor */
    seek(1); app_key('n'); assert(contacts_profile(1)->trust == TRUST_NONE && view == 0);
    /* BREAK also leaves a request with no chat open, and it asks again on return. */
    app_init(); app_connect(); app_ready("Ignacio"); assert(app_peer(ada, "Ada", 1) == 0);
    app_request(0); assert(asked && selected == 0 && view == VIEW_LOBBY);
    app_key(3); assert(!asked && selected == VIEW_LOBBY && contacts_profile(0)->trust == TRUST_REQUEST);
    nav(10); assert(asked && selected == 0);
    app_key('n'); assert(!asked && selected == 0 && contacts_profile(0)->id && contacts_profile(0)->trust == TRUST_NONE);
    /* The requester gave up: its row stops asking. No ring, or an answered one, changes nothing. */
    app_request(0); assert(asked);
    n = notices; app_request_gone(255); assert(asked && notices == n);
    app_request_gone(0);
    assert(!asked && contacts_profile(0)->trust == TRUST_NONE && selected == 0 && !strcmp(last_notice, "Ada's request expired"));
    n = notices; app_request_gone(0); assert(notices == n);
    app_request(0); app_key('y'); n = notices; app_request_gone(0);
    assert(contacts_profile(0)->trust == TRUST_ACCEPTED && view == 0 && notices == n);
}

/* CS+2 points at a request before changing chats, preserving the current draft. */
static void request_shortcut(void) {
    app_init(); ready(); open_chat(0); type("hola");
    app_request(1);
    assert(view == 0 && selected == 0 && !asked);
    app_key(6);
    assert(selected == 1 && asked && view == 0);
    app_key('y');
    assert(view == 1 && !asked && !strcmp(conversation_draft(0), "hola"));

    assert(app_receive(0, 1, "unread") && conversation_state(0)->unread);
    assert(app_peer("cccccccccccccccc", "Carla", 1) == 2);
    app_request(1); app_request(2);
    assert(selected == 1 && asked);
    app_key(6);
    assert(selected == 1 && asked && view == 1 && conversation_state(0)->unread);
}

/* ENTER on an offline row opens nothing new: no chat for an accepted contact, no request for a
   stranger. A chat the contact already has stays readable. */
static void offline_rows(void) {
    unsigned n;
    favorite_serial[0] = blocked_serial[0] = 0; app_init(); app_connect(); app_ready("Ignacio");
    assert(app_peer(ada, "Ada", 1) == 0 && app_peer(bruno, "Bruno", 1) == 1);
    open_chat(0); app_action(UI_ACTION_CLOSE);
    assert(contacts_profile(0)->trust == TRUST_ACCEPTED && !conversation_has(0) && view == VIEW_LOBBY);
    app_peer_state(0, 0, 0); app_peer_state(1, 0, 0);
    n = net_requests; seek(0); app_key(13);
    assert(view == VIEW_LOBBY && !conversation_has(0) && net_requests == n && !strcmp(last_notice, "Ada is offline"));
    seek(1); app_key(13);
    assert(view == VIEW_LOBBY && net_requests == n && !strcmp(last_notice, "Bruno is offline"));
    app_peer_state(0, 0, 1); open_chat(0); type("hi"); app_peer_state(0, 0, 0);
    seek(1); seek(0); app_key(13);
    assert(view == 0 && !view_app()->roster_focus && !strcmp(conversation_draft(0), "hi"));
}

static void partial_receive(void) {
    unsigned fail_at, filled, i, n, old_sends;
    char text[TEXT_MAX + 1];
    memset(text, 'x', TEXT_MAX); text[TEXT_MAX] = 0;
    for (filled = 0; filled <= 1; ++filled) for (fail_at = 1; fail_at <= 4; ++fail_at) {
        app_init(); ready(); open_chat(1);
        if (filled) for (i = 1; i <= HISTORY_ROWS; ++i) assert(app_receive(0, i, "older"));
        history_writes = 0; history_fail_at = fail_at;
        assert(!app_receive(0, 20, text));
        n = conversation_state(0)->history_count;
        assert(conversation_state(0)->unread == (filled ? 99 : 0)); /* the unread count stops at 99 */
        history_failure = 1;
        assert(!app_receive(0, 20, text) && conversation_state(0)->history_count == n);
        history_failure = 0; history_fail_at = 0;
        assert(app_receive(1, 1, "other contact"));
        assert(app_receive(0, 20, text));
        assert(conversation_state(0)->history_count == (filled ? HISTORY_ROWS : 4));
        assert(conversation_state(0)->history_head == (filled ? 4 : 0));
        assert(conversation_state(0)->unread == (filled ? 99 : 1));
        n = (conversation_state(0)->history_head + conversation_state(0)->history_count - 4) % HISTORY_ROWS;
        assert(history_rows[n][0] == '>' && strlen(history_rows[n]) == 33);
        assert(history_rows[(n + 1) % HISTORY_ROWS][0] == 'i' && strlen(history_rows[(n + 1) % HISTORY_ROWS]) == 42);
        assert(history_rows[(n + 2) % HISTORY_ROWS][0] == 'i' && strlen(history_rows[(n + 2) % HISTORY_ROWS]) == 42);
        assert(history_rows[(n + 3) % HISTORY_ROWS][0] == 'i' && strlen(history_rows[(n + 3) % HISTORY_ROWS]) == 11);
    }
    app_init(); ready();
    history_writes = 0; history_fail_at = 3;
    assert(!app_receive(0, 20, text) && conversation_state(0)->history_count == 2);
    history_fail_at = 0;
    assert(!app_receive(0, 19, "older") && !app_receive(0, 20, "shorter"));
    app_key(13); type("own draft"); old_sends = sends; app_key(13);
    assert(sends == old_sends && conversation_state(0)->history_count == 2);
    assert(!strcmp(conversation_draft(0), "own draft"));
    assert(app_receive(0, 20, text) && conversation_state(0)->history_count == 4);
    app_key(13); assert(sends == old_sends + 1);
    app_receipt(0, sent_seq);

    app_init(); ready(); history_writes = 0; history_fail_at = 2;
    assert(!app_receive(0, 20, text) && conversation_state(0)->history_count == 1);
    app_action(UI_ACTION_CLOSE); history_fail_at = 0;
    assert(!conversation_has(0) && !app_receive(0, 20, text)); link_up(0);
    assert(app_receive(0, 20, text) && conversation_state(0)->history_count == 4);
    assert(history_rows[0][0] == '>' && strlen(history_rows[0]) == 33);

    for (i = 0; i < 3; ++i) {
        app_init(); ready(); history_writes = 0; history_fail_at = 3;
        assert(!app_receive(0, 1, text));
        history_fail_at = 0;
        if (!i) app_reset_receive(0);
        else if (i == 1) { app_peer_state(0, 0, 0); app_peer_state(0, 0, 1); }
        else ready();
        assert(app_receive(0, 1, "new session"));
        assert(conversation_state(0)->history_count == 3 && !strcmp(history_rows[2], "> NEW SESSION"));
    }
    memcpy(text, "word ", 5); memset(text + 5, 'x', 60); text[65] = ' ';
    memset(text + 66, 'y', 54); text[120] = 0;
    for (fail_at = 1; fail_at <= 5; ++fail_at) {
        app_init(); ready(); history_writes = 0; history_fail_at = fail_at;
        assert(!app_receive(0, 1, text)); history_fail_at = 0;
        assert(app_receive(0, 1, text) && conversation_state(0)->history_count == 5);
        assert(!strcmp(history_rows[0], "> WORD"));
        assert(strlen(history_rows[1]) == 42 && strlen(history_rows[2]) == 22);
        assert(strlen(history_rows[3]) == 42 && strlen(history_rows[4]) == 16);
    }
    memset(text, 'z', 80); text[80] = 0;
    for (filled = 0; filled <= 1; ++filled) for (fail_at = 1; fail_at <= 3; ++fail_at) {
        app_init(); ready();
        if (filled) for (i = 1; i <= HISTORY_ROWS; ++i) assert(app_receive(0, i, "older"));
        type(text); old_sends = sends;
        history_writes = 0; history_fail_at = fail_at;
        app_key(13);
        assert(sends == old_sends && !strcmp(conversation_draft(0), text));
        if (fail_at == 1) {
            assert(conversation_state(0)->history_count == (filled ? HISTORY_ROWS : 0));
            assert(conversation_state(0)->history_head == 0);
        } else {
            assert(conversation_state(0)->history_count == (filled ? HISTORY_ROWS : fail_at - 1));
            assert(conversation_state(0)->history_head == (filled ? fail_at - 1 : 0));
            assert(history_rows[0][0] == '!');
        }
        history_fail_at = 0;
        app_key(13);
        assert(sends == old_sends + 1);
        app_receipt(0, sent_seq);
        assert(!conversation_state(0)->draft_len);
        for (i = 0; i < conversation_state(0)->history_count; ++i) {
            n = (conversation_state(0)->history_head + i) % HISTORY_ROWS;
            assert(history_rows[n][0] != '?');
        }
    }
}

static void compact_chat_contract(void)
{
    unsigned length, i, at, before;
    char nick[13], text[TEXT_MAX + 1], saved[4][64];
    /* Every valid nickname length leaves a full prefix and a separate body attribute cell. */
    for (length = 1; length <= 12; ++length) {
        app_init(); ready();
        memset(nick, 'n', length); nick[length] = 0;
        assert(app_peer(ada, nick, 1) == 0);
        memset(text, 'x', TEXT_MAX); text[TEXT_MAX] = 0;
        assert(app_receive(0, 1, text) && conversation_state(0)->history_count == 4);
        assert(strlen(history_rows[0]) == 40 - length && history_rows[0][0] == '>');
        assert(strlen(history_rows[1]) == 42 && history_rows[1][0] == 'i');
        assert(strlen(history_rows[2]) == 42 && history_rows[2][0] == 'i');
        assert(strlen(history_rows[3]) == length + 4 && history_rows[3][0] == 'i');
        assert((16 + length * 4) / 8 != (24 + length * 4) / 8);
    }
    /* Wrap before a word or hard-cut it; the narrow first row can require six rows. */
    strcpy(text, "a ");
    at = 2;
    for (i = 0; i < 5; ++i) {
        length = i & 1 ? 15 : 25;
        memset(text + at, 'b' + i, length);
        at += length;
        if (i < 4) text[at++] = ' ';
    }
    text[at] = 0;
    for (before = 1; before <= 6; ++before) {
        reopen(0);
        history_writes = 0; history_fail_at = before;
        assert(!app_receive(0, 2, text) && conversation_state(0)->history_count == before - 1);
        history_fail_at = 0;
        assert(app_receive(0, 2, text) && conversation_state(0)->history_count == 6);
        assert(!strcmp(history_rows[0], "> A"));
        for (i = 1; i < 6; ++i) assert(history_rows[i][0] == 'i');
    }

    /* A word ending exactly at either row limit fits, even with earlier spaces. */
    app_init(); ready();
    memset(text, 'x', 31); text[31] = ' '; text[32] = 'a'; text[33] = ' ';
    memset(text + 34, 'y', 38); strcpy(text + 72, " tail");
    assert(app_receive(0, 1, text) && conversation_state(0)->history_count == 3);
    assert(strlen(history_rows[0]) == 33 && strlen(history_rows[1]) == 42);
    assert(history_rows[1][2] == 'A' && !strcmp(history_rows[2], "i TAIL"));
    reopen(0);
    strcpy(text, "ab "); memset(text + 3, 'x', 28); strcpy(text + 31, " next");
    assert(app_receive(0, 2, text) && conversation_state(0)->history_count == 2);
    assert(strlen(history_rows[0]) == 33 && !strcmp(history_rows[1], "i NEXT"));
    reopen(0);
    strcpy(text, "Ab "); memset(text + 3, 'x', 32); strcpy(text + 35, " next");
    type(text); app_key(13);
    assert(conversation_state(0)->history_count == 2 && strlen(history_rows[0]) == 37);
    assert(!strcmp(history_rows[1], "o NEXT"));
    app_receipt(0, sent_seq);

    app_init(); ready();
    memset(text, 'x', TEXT_MAX); text[0] = 'm'; text[1] = 'I'; text[TEXT_MAX] = 0;
    type(text); app_key(13);
    text[DRAFT_MAX] = 0;
    assert(!strcmp(sent, text) && conversation_state(0)->history_count == 4 && !conversation_state(0)->draft_len);
    assert(strlen(history_rows[0]) == 37 && history_rows[0][0] == '?');
    assert(strlen(history_rows[3]) == 5 && history_rows[3][0] == 'o');
    memcpy(saved, history_rows, sizeof saved);
    app_receipt(0, sent_seq);
    assert(history_rows[0][0] == '+' && !strcmp(history_rows[0] + 1, saved[0] + 1));
    for (i = 1; i < 4; ++i) assert(!strcmp(history_rows[i], saved[i]));
    assert(history_rows[0][2] == 'M' && history_rows[0][3] == 'I');
    type("draft"); before = sends;
    app_action(UI_ACTION_HELP);
    assert(saved_list == PANEL_HELP && view == 0 && selected == 0 && !strcmp(conversation_draft(0), "draft") && sends == before);
    app_key(6);
    assert(saved_list == PANEL_ABOUT);
    app_key(3);
    assert(!saved_list && view == 0 && selected == 0 && !strcmp(conversation_draft(0), "draft") && sends == before);
    app_action(UI_ACTION_ABOUT);
    assert(saved_list == PANEL_ABOUT);
    app_key(3);
    assert(!saved_list && !strcmp(conversation_draft(0), "draft") && sends == before);
}

/* USERS: ADDFAV|REMFAV toggles the favourite; FAVS lists only favourites and the cursor skips the rest. */
static void favorites_filter(void) {
    unsigned before;
    favorite_serial[0] = blocked_serial[0] = 0; app_init(); ready();
    assert(app_peer("cccccccccccccccc", "Carla", 1) == 2);
    nav(10); assert(selected == 1 && view == 0);
    before = favorites; app_action(UI_ACTION_FAVORITE);
    assert(favorites == before + 1 && contacts_profile(1)->favorite && contacts_profile(1)->trust == TRUST_ACCEPTED);
    nav(11); assert(selected == 0); /* Ada's confirmed link leads the favourite */
    app_action(UI_ACTION_VIEW_FAVS); /* Ada is hidden: her chat closes and the cursor takes the only listed row */
    assert(favorites_only && view == VIEW_LOBBY && selected == 1 && !contact_listed(0) && !contact_listed(2));
    /* VIEW and CONFIG > FILTER are one session value: CONFIG shows it, unsaved until SAVE. */
    app_action(UI_ACTION_CONFIG);
    assert(saved_list == PANEL_SETTINGS && view_app()->cfg_filter == 1 && view_app()->cfg_dirty);
    app_key(27);
    assert(!saved_list && favorites_only && view == VIEW_LOBBY && selected == 1);
    nav(10); nav(11); assert(selected == 1);
    app_action(UI_ACTION_FAVORITE); /* the last favourite leaves: no selection and no open chat */
    assert(!contacts_profile(1)->favorite && view == VIEW_LOBBY && selected == VIEW_LOBBY && !asked);
    nav(10); nav(11); assert(view == VIEW_LOBBY && selected == VIEW_LOBBY);
    assert(app_peer("dddddddddddddddd", "Dora", 1) == 3 && selected == VIEW_LOBBY); /* a hidden newcomer gets no cursor */
    app_action(UI_ACTION_VIEW_ALL); assert(!favorites_only && view == VIEW_LOBBY && selected == 0);
    /* FAVS lists a non-favourite requester until it is answered or expires: Y/N need its row. */
    app_action(UI_ACTION_VIEW_FAVS); assert(favorites_only && selected == VIEW_LOBBY);
    app_request(2); assert(contact_listed(2));
    nav(10); assert(selected == 2 && asked);
    app_key('n'); assert(!contact_listed(2) && selected == VIEW_LOBBY && view == VIEW_LOBBY && !asked);
    app_request(3); nav(10); assert(selected == 3 && asked);
    app_request_gone(3); assert(!contact_listed(3) && selected == VIEW_LOBBY && !asked);
    app_action(UI_ACTION_VIEW_ALL); assert(!favorites_only);
}

static void saved_management(void)
{
    unsigned before;
    app_init(); ready(); type("draft stays");
    memset(saved_entries, 0, sizeof saved_entries);
    strcpy(saved_entries[0][0], ada); strcpy(saved_entries[0][7], "cccccccccccccccc");
    strcpy(saved_entries[1][3], bruno);
    strcpy(favorite_serial, ada); contacts_favorite(0, 1);
    strcpy(blocked_serial, bruno); contacts_block(1, 1);
    app_action(UI_ACTION_CONFIG); assert(saved_list == PANEL_SETTINGS && saved_index == 0);
    app_key(6); assert(saved_list == PANEL_SOUNDS && saved_index == 0);
    app_key(6); assert(saved_list == PANEL_FRIENDS && saved_index == 0);
    before = sends; app_key('x'); assert(sends == before && !strcmp(conversation_draft(0), "draft stays"));
    nav(10); assert(saved_index == 7); nav(10); assert(saved_index == 7);
    favorite_failure = 1; app_key(13); assert(saved_entries[0][7][0] && saved_index == 7);
    favorite_failure = 0; app_key(13); assert(!saved_entries[0][7][0] && saved_index == 0);
    assert(app_receive(0, 44, "behind manager") && conversation_state(0)->unread);
    app_key(13); assert(!contacts_profile(0)->favorite && !saved_entries[0][0][0] && saved_index == VIEW_LOBBY);
    app_key(6); assert(saved_list == PANEL_BLOCKED && saved_index == 3);
    app_key(6); assert(saved_list == PANEL_SETTINGS && saved_index == 0);
    app_key(8); assert(saved_list == PANEL_BLOCKED && saved_index == 3);
    app_key(8); assert(saved_list == PANEL_FRIENDS && saved_index == VIEW_LOBBY);
    app_key(8); assert(saved_list == PANEL_SOUNDS && saved_index == 0);
    app_key(8); assert(saved_list == PANEL_SETTINGS && saved_index == 0);
    app_key(6); app_key(6); assert(saved_list == PANEL_FRIENDS && saved_index == VIEW_LOBBY);
    app_key(6); assert(saved_list == PANEL_BLOCKED && saved_index == 3);
    block_failure = 1; app_key(13); assert(contacts_profile(1)->trust == TRUST_BLOCKED);
    block_failure = 0; app_key(13); assert(contacts_profile(1)->trust == TRUST_NONE && view == 0);
    app_key(3); assert(!saved_list && !conversation_state(0)->unread && !strcmp(conversation_draft(0), "draft stays"));
    /* The manager remains usable with no live slots and while disconnected. */
    app_init(); strcpy(saved_entries[0][7], "dddddddddddddddd");
    app_action(UI_ACTION_CONFIG); app_key(6); app_key(6); app_key(13); assert(!saved_entries[0][7][0] && !connected);
    saved_unavailable[1] = 1; app_key(6); assert(saved_list == PANEL_BLOCKED && saved_index == VIEW_LOBBY); app_key(13);
    app_key(3); saved_unavailable[1] = 0;
    ui_menu_visible = 1; app_disconnect(0); assert(!ui_menu_visible);
    ui_menu_visible = 1; app_ready("Ignacio"); assert(!ui_menu_visible);
}

/* BLOCK suspends a chat; CLOSE and FORGET release it. Unblocking requires an explicit reopen. */
static void blocked_chat(void)
{
    unsigned n, before;
    ConversationState kept;
    char text[TEXT_MAX + 1], rows[HISTORY_ROWS][64];
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); ready(); open_chat(1);
    type("kept"); app_key(8);
    assert(app_receive(1, 1, "saved"));
    open_chat(0); type("other send"); app_key(13);
    assert(app_receive(1, 2, "unread") && conversation_state(1)->unread);
    memset(text, 'x', TEXT_MAX); text[TEXT_MAX] = 0;
    history_fail_at = history_writes + 2;
    assert(!app_receive(1, 90, text)); history_fail_at = 0;
    kept = *conversation_state(1); memcpy(rows, history_rows[HISTORY_ROWS], sizeof rows);
    seek(1); n = forgets;
    block_failure = 1; app_action(UI_ACTION_BLOCK);
    assert(forgets == n && contacts_profile(1)->trust == TRUST_ACCEPTED && view == 0);
    assert(!memcmp(&kept, conversation_state(1), sizeof kept));
    block_failure = 0; app_action(UI_ACTION_BLOCK);
    assert(forgets == n + 1 && contacts_profile(1)->trust == TRUST_BLOCKED && view == 0 && selected == 1);
    assert(conversation_has(1) && conversation_state(1)->history_count == kept.history_count);
    assert(!conversation_state(1)->unread && !strcmp(conversation_draft(1), "kept") && conversation_state(1)->cursor == 3);
    assert(!memcmp(rows, history_rows[HISTORY_ROWS], sizeof rows) && conversation_busy(0));
    n = history_writes; before = notices;
    assert(!app_receive(1, 90, text) && history_writes == n && !app_link_allowed(1));
    app_request(1); assert(contacts_profile(1)->trust == TRUST_BLOCKED && notices == before && !asked);
    view = selected = 1; n = sends; type("x"); app_key(13); /* stale UI state cannot bypass the block */
    assert(sends == n && !strcmp(conversation_draft(1), "kept")); view = 0;
    block_failure = 1; app_action(UI_ACTION_BLOCK);
    assert(contacts_profile(1)->trust == TRUST_BLOCKED && view == 0);
    block_failure = 0; app_action(UI_ACTION_BLOCK);
    assert(contacts_profile(1)->trust == TRUST_NONE && view == 0 && conversation_has(1));
    open_chat(1);
    assert(!strcmp(conversation_draft(1), "kept") && conversation_state(1)->history_count == kept.history_count);
    /* A fresh sequence succeeds only if blocking discarded the partial receive cursor. */
    assert(app_receive(1, 1, "new link"));
    app_key(13); assert(sends == n && conversation_busy(0)); /* another send still owns the wire */
    app_receipt(0, sent_seq); app_key(13); assert(sends == n + 1 && !strcmp(sent, "kept"));
    n = sends; app_key(13); assert(sends == n); app_receipt(1, sent_seq);
    /* Blocking the visible chat closes its panel while retaining it through CONFIG > UNBLCK. */
    type("second draft"); app_action(UI_ACTION_BLOCK);
    assert(view == VIEW_LOBBY && conversation_has(1) && !strcmp(conversation_draft(1), "second draft"));
    memset(saved_entries, 0, sizeof saved_entries); strcpy(saved_entries[1][0], bruno);
    app_action(UI_ACTION_CONFIG); app_key(8);
    block_failure = 1; app_key(13); assert(contacts_profile(1)->trust == TRUST_BLOCKED && conversation_has(1));
    block_failure = 0; app_key(13); assert(contacts_profile(1)->trust == TRUST_NONE && view == VIEW_LOBBY);
    app_key(3); open_chat(1); assert(!strcmp(conversation_draft(1), "second draft"));
    app_action(UI_ACTION_CLOSE); assert(!conversation_has(1));
    open_chat(1); assert(!conversation_state(1)->history_count && !conversation_state(1)->draft_len);
    app_action(UI_ACTION_FORGET); assert(!contacts_profile(1)->id && !conversation_has(1));
}

/* A full directory: chats follow opening order, not directory slots. Slot 0 holds chat 0, so
   slot 63's rows start at chat 1's keys. */
#define R0 HISTORY_ROWS
static void full_directory(void)
{
    unsigned i;
    char id[17], name[13], text[TEXT_MAX + 1];
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); ready();
    for (i = 2; i < MAX_CONTACTS; ++i) {
        snprintf(id, sizeof id, "%016x", i + 1000);
        snprintf(name, sizeof name, "Peer_%u", i);
        assert(app_peer(id, name, 1) == i);
    }
    assert(app_peer("cccccccccccccccc", "overflow", 1) == MAX_CONTACTS);
    type("draft low"); open_chat(63); type("MiXeD"); app_key(8); type("a");
    assert(!strcmp(conversation_draft(0), "draft low") && !strcmp(conversation_draft(63), "MiXeaD"));
    app_key(13);
    assert(sent_slot == 63 && !strcmp(sent, "MiXeaD") && !strcmp(history_rows[R0], "? MIXEAD"));
    app_receipt(0, sent_seq); assert(history_rows[R0][0] == '?');
    app_receipt(63, sent_seq); assert(history_rows[R0][0] == '+');
    link_up(62); assert(app_receive(62, 1, "upper unread"));
    app_key(6); assert(view == 62 && !conversation_state(62)->unread);
    app_key(6); assert(view == 63);
    memset(text, 'x', TEXT_MAX); text[TEXT_MAX] = 0;
    history_writes = 0; history_fail_at = 2;
    assert(!app_receive(63, 1, text) && conversation_state(63)->history_count == 2);
    history_fail_at = 0;
    assert(app_receive(0, 1, "low history") && !strcmp(history_rows[0], "> LOW HISTORY"));
    assert(app_receive(63, 1, text) && conversation_state(63)->history_count == 5);
    assert(history_rows[R0 + 1][0] == '>' && history_rows[R0 + 2][0] == 'i');
    for (i = 5; i < HISTORY_ROWS; ++i) assert(app_receive(63, i + 100, "top row"));
    assert(conversation_state(63)->history_count == HISTORY_ROWS && !strcmp(history_rows[R0 + HISTORY_ROWS - 1], "> TOP ROW"));
    assert(!strcmp(history_rows[0], "> LOW HISTORY") && !strcmp(conversation_draft(0), "draft low"));
    type("tail draft");
    memset(saved_entries, 0, sizeof saved_entries);
    strcpy(saved_entries[0][SAVED_LIMIT - 1], peer_serial(63));
    strcpy(favorite_serial, peer_serial(63)); contacts_favorite(63, 1);
    app_action(UI_ACTION_CONFIG); app_key(6); app_key(6); assert(saved_index == SAVED_LIMIT - 1);
    nav(10); assert(saved_index == SAVED_LIMIT - 1);
    app_key(13); assert(!contacts_profile(63)->favorite && saved_index == VIEW_LOBBY);
    app_key(3); assert(view == 63 && !strcmp(conversation_draft(63), "tail draft"));
    app_action(UI_ACTION_FORGET);
    assert(!contacts_profile(63)->id && !conversation_state(63)->cursor && !contacts_profile(63)->trust && view == VIEW_LOBBY);
    assert(app_peer("cccccccccccccccc", "replacement", 1) == 63);
    assert(!conversation_state(63)->history_count && !conversation_state(63)->draft_len);
}

/* MAX_CHATS chats at once: ENTER, Y and a link past them change nothing until USER > CLOSE
   frees one. A complete lobby reply then drops the rows it left out that nothing holds. */
static void select_row(uint8_t slot) { seek(slot); }
static void chats_and_sweep(void)
{
    /* Rows: 0..MAX_CHATS-1 take every chat; ASK rings, FAV is a favourite, MET only met. */
    enum { ASK = MAX_CHATS + 1, FAV = MAX_CHATS + 2, MET = MAX_CHATS + 3, ROWS = MAX_CHATS + 4 };
    unsigned i, n;
    char id[ROWS][17];
    favorite_serial[0] = blocked_serial[0] = 0;
    memset(holds, 0, sizeof holds);
    app_init(); ready();
    strcpy(id[0], ada); strcpy(id[1], bruno);
    for (i = 2; i < ROWS; ++i) {
        snprintf(id[i], sizeof id[i], "%016x", i + 2000);
        assert(app_peer(id[i], "Peer", 1) == i);
    }
    for (i = 1; i < MAX_CHATS; ++i) link_up(i);
    for (i = 0; i < MAX_CHATS; ++i) assert(conversation_has(i));
    assert(!app_link_allowed(MAX_CHATS) && !conversation_has(MAX_CHATS));
    select_row(MAX_CHATS); n = net_requests; app_key(13);
    assert(net_requests == n && !strcmp(last_notice, "12 chats open: USER > CLOSE one") && view == 0);
    app_request(ASK); select_row(ASK); assert(asked);
    app_key('y');
    assert(contacts_profile(ASK)->trust == TRUST_REQUEST && !conversation_has(ASK) && !strcmp(last_notice, "12 chats open: USER > CLOSE one"));
    app_key('n'); assert(!asked && contacts_profile(ASK)->trust == TRUST_NONE);
    /* CLOSE frees the chat; the row and its consent stay. */
    select_row(1); n = forgets; app_action(UI_ACTION_CLOSE);
    assert(!conversation_has(1) && forgets == n + 1 && contacts_profile(1)->id && contacts_profile(1)->trust == TRUST_ACCEPTED);
    assert(view == 0 && app_link_allowed(MAX_CHATS) && conversation_has(MAX_CHATS));
    n = forgets; app_action(UI_ACTION_CLOSE); assert(forgets == n); /* no chat, nothing to close */
    /* The sweep: 0 and 5..7 are listed; 2 is linked; 3, 4 and 8..MAX_CHATS have chats. */
    app_lobby_complete(); /* everyone was listed while setting up */
    assert(contacts_profile(MET)->id && contacts_profile(1)->online);
    holds[2] = NET_LINKED; app_request(ASK); contacts_favorite(FAV, 1);
    for (i = 0; i < ROWS; ++i) if (!i || (i >= 5 && i <= 7)) assert(app_peer(id[i], i ? "Peer" : "Ada_lab", 1) == i);
    app_lobby_complete();
    assert(!contacts_profile(1)->id && !contacts_profile(MET)->id);
    assert(contacts_profile(2)->online && contacts_profile(0)->online && contacts_profile(7)->online);
    for (i = 3; i <= FAV; ++i) if (i < 5 || i > 7) assert(contacts_profile(i)->id && !contacts_profile(i)->online);
    assert(contacts_profile(ASK)->trust == TRUST_REQUEST && contacts_profile(FAV)->favorite);
    holds[2] = NET_HELD; app_lobby_complete();
    assert(contacts_profile(2)->id && !contacts_profile(2)->online && !contacts_profile(0)->online);
    holds[2] = 0;
    assert(app_peer(id[MET], "Again", 1) == 1); /* a dropped row frees its slot */
}

static void explicit_roster_focus(void)
{
    ConversationState kept;
    unsigned i, old_sends, old_requests, old_chat_renders;
    favorite_serial[0] = blocked_serial[0] = 0;
    memset(saved_entries, 0, sizeof saved_entries);
    app_init(); ready();
    for (i = 1; i <= CHAT_ROWS + 3; ++i) assert(app_receive(0, i, "kept history"));
    app_key(128); app_key(128);
    type("draft"); app_key(8);
    kept = *conversation_state(0);
    old_sends = sends; old_requests = net_requests; old_chat_renders = chat_renders;
    ui_menu_visible = 1; app_key(3);
    assert(!ui_menu_visible && !view_app()->roster_focus); /* the menu consumes BREAK first */
    app_key(3);
    assert(view_app()->roster_focus && selected == 0 && view == 0);
    assert((render_flags & (UI_INPUT | UI_STATUS | UI_LOBBY)) == (UI_INPUT | UI_STATUS | UI_LOBBY));
    assert(chat_renders == old_chat_renders);
    type("ignored"); app_key(12);
    assert(!strcmp(conversation_draft(0), "draft") && !memcmp(&kept, conversation_state(0), sizeof kept));
    app_key(9); assert(selected == 1 && view == 0); /* same-row RIGHT pages instead of editing */
    app_key(8); assert(selected == 0 && view_app()->roster_focus);
    app_key(13); /* restoring the editor never submits its old draft or requests a link */
    assert(!view_app()->roster_focus && sends == old_sends && net_requests == old_requests);
    assert(!memcmp(&kept, conversation_state(0), sizeof kept));
    app_key(27); assert(view_app()->roster_focus);
    app_action(UI_ACTION_CONFIG); assert(saved_list);
    app_key(3); assert(!saved_list && view_app()->roster_focus && view == 0);
    type("ignored"); assert(!strcmp(conversation_draft(0), "draft"));
    app_key(13); assert(!view_app()->roster_focus && sends == old_sends);
    app_key(10); type("x"); /* down in the editor scrolls; typing stays in the draft */
    assert(selected == 0 && !strcmp(conversation_draft(0), "drafxt") && conversation_state(0)->scroll == kept.scroll - 1);
    app_key(12); assert(!strcmp(conversation_draft(0), "draft"));
    app_key(11); assert(conversation_state(0)->scroll == kept.scroll); /* up scrolls back */

    open_chat(1); type("other draft");
    seek(0); app_key(13); /* prev_view is Bruno */
    app_key(3); old_requests = net_requests;
    app_reset_receive(0); app_linked(0); /* a late link must keep explicit focus and old position */
    assert(view_app()->roster_focus && view == 0 && selected == 0);
    assert(conversation_state(0)->cursor == kept.cursor && conversation_state(0)->scroll == kept.scroll);
    app_key(13); assert(!view_app()->roster_focus && net_requests == old_requests && sends == old_sends);
    app_key(6); assert(view == 1 && !view_app()->roster_focus); /* same-chat link kept prev_view */
    app_key(3); app_key(6); assert(view == 0 && !view_app()->roster_focus);
    app_key(3); nav(10); assert(selected == 1);
    app_reset_receive(1); app_linked(1);
    assert(view == 0 && selected == 1 && view_app()->roster_focus); /* unsolicited link cannot open Bruno */
    app_key(13); assert(view == 1 && !view_app()->roster_focus && sends == old_sends);

    app_key(3); app_request(0); seek(0); assert(asked);
    app_key(3); /* a selected request keeps BREAK precedence over the editor focus */
    assert(view_app()->roster_focus && view == 1 && selected == 1 && !asked);
    seek(0); old_requests = net_requests; app_key('y');
    assert(view == 0 && !view_app()->roster_focus && !asked && net_requests == old_requests + 1);
    assert(!strcmp(conversation_draft(0), "draft"));
    open_chat(1);

    app_key(3); app_disconnect(0); app_ready("Ignacio");
    assert(view_app()->roster_focus && view == 1 && !contacts_profile(1)->online);
    old_requests = net_requests;
    app_key(13); /* an offline retained chat still restores the editor without sending */
    assert(!view_app()->roster_focus && net_requests == old_requests && sends == old_sends);
    app_key(13); assert(sends == old_sends && !strcmp(conversation_draft(1), "other draft"));
    app_key(3); app_action(UI_ACTION_CLOSE);
    assert(view == VIEW_LOBBY && !view_app()->roster_focus && !conversation_has(1));
    app_action(UI_ACTION_FORGET);
    assert(app_peer(bruno, "Reused", 1) == 1 && !conversation_state(1)->draft_len && !view_app()->roster_focus);
    app_init(); assert(!view_app()->roster_focus);
    ready(); app_key(3); seek(1); app_key(13);
    assert(view == 0 && view_app()->roster_focus);
    type("ignored while waiting");
    link_up(1);
    assert(view == 1 && !view_app()->roster_focus && !*conversation_draft(0));
    app_init(); ready(); app_key(3); seek(1); app_key(13);
    seek(0); seek(1); link_up(1);
    assert(view == 0 && view_app()->roster_focus);
}

static void settings_name(void) {
    unsigned cfg_writes = config_saves, i;
    app_init(); ready(); app_action(UI_ACTION_CONFIG);
    app_key(13); /* A pending timezone change must survive every name operation. */
    assert(view_app()->cfg_dirty);
    for (i = 0; i < 5; ++i) nav(10);
    assert(saved_index == 5);
    app_key(13);
    assert(view_app()->cfg_name_edit == 8 && !strcmp(view_name_edit(), "Ignacio_"));
    app_key('X'); app_key(3);
    assert(!view_app()->cfg_name_edit && saved_list == PANEL_SETTINGS && view_app()->cfg_dirty && !name_saves);
    assert(!strcmp(net_name(), "Ignacio"));
    app_key(13);
    for (i = 0; i < 7; ++i) app_key(12);
    assert(!strcmp(view_name_edit(), "_") && view_app()->cfg_name_edit == 1);
    app_key('"'); app_key('\\'); app_key(127); app_key(7); app_key(9);
    assert(!strcmp(view_name_edit(), "_") && saved_list == PANEL_SETTINGS);
    for (i = 0; i < 13; ++i) app_key((uint8_t)('A' + i));
    assert(!strcmp(view_name_edit(), "ABCDEFGHIJKL_") && view_app()->cfg_name_edit == 13);
    app_request(1); /* Background requests do not consume letters in the name editor. */
    app_key('y');
    assert(view_app()->cfg_name_edit == 13 && saved_list == PANEL_SETTINGS);
    name_save_failure = 1; app_key(13);
    assert(view_app()->cfg_name_edit == 13 && !strcmp(view_name_edit(), "ABCDEFGHIJKL_") && !name_saves);
    assert(!strcmp(last_notice, "Name not saved. ENTER retries"));
    name_save_failure = 2; app_key(13);
    assert(!strcmp(net_name(), "Ignacio") && view_app()->cfg_name_edit == 13 && !strcmp(last_notice, "Save unverified. Retry to confirm"));
    name_save_failure = 0; render_flags = 0; app_key(13);
    assert(!view_app()->cfg_name_edit && saved_list == PANEL_SETTINGS && name_saves == 1 && config_saves == cfg_writes);
    assert((render_flags & (UI_CHAT | UI_STATUS | UI_LOBBY)) == (UI_CHAT | UI_STATUS | UI_LOBBY));
    assert(!strcmp(saved_alias, "ABCDEFGHIJKL") && !strcmp(net_name(), saved_alias) && view_app()->cfg_dirty);
    app_key(13);
    for (i = 0; i < 12; ++i) app_key(12);
    app_key(13); /* An empty alias restores the cartridge name. */
    assert(!view_app()->cfg_name_edit && name_saves == 2 && !saved_alias[0] && !strcmp(net_name(), "Ignacio"));
    assert(view_app()->cfg_dirty && config_saves == cfg_writes);
    app_key(13); /* An all-spaces alias also restores the cartridge name instead of saving blank. */
    for (i = 0; i < 7; ++i) app_key(12);
    app_key(' '); app_key(' '); app_key(' ');
    name_save_failure = 1; app_key(13);
    assert(view_app()->cfg_name_edit == 1 && !strcmp(view_name_edit(), "_") && name_saves == 2);
    name_save_failure = 0; render_flags = 0; app_key(13);
    assert(!view_app()->cfg_name_edit && name_saves == 3 && !saved_alias[0] && !strcmp(net_name(), "Ignacio"));
    assert((render_flags & (UI_CHAT | UI_STATUS | UI_LOBBY)) == (UI_CHAT | UI_STATUS | UI_LOBBY));
    app_key(13); /* Mixed spaces with visible text stay intact. */
    for (i = 0; i < 7; ++i) app_key(12);
    app_key(' '); app_key('A'); app_key(' '); app_key(13);
    assert(!strcmp(saved_alias, " A ") && !strcmp(net_name(), " A ") && name_saves == 4);
    app_key(13); app_key(12); app_key(12); app_key(12); app_key(13);
    assert(!saved_alias[0] && !strcmp(net_name(), "Ignacio") && name_saves == 5);
    app_key(13); app_key(27);
    assert(saved_list == PANEL_SETTINGS && !view_app()->cfg_name_edit);
    nav(10); assert(saved_index == 6); app_key(13);
    assert(config_saves == cfg_writes + 1 && !view_app()->cfg_dirty && saved_index == 5 && name_saves == 5);
    app_key(3);
}

static void prerelease_regressions(void) {
    unsigned n;
    /* A-03: Y on a non-favourite requester under VIEW > FAVS switches to VIEW > ALL so the chat survives settle(). */
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); app_connect(); app_ready("Ignacio");
    assert(app_peer(ada, "Ada", 1) == 0 && app_peer(bruno, "Bruno", 1) == 1);
    assert(app_peer("cccccccccccccccc", "Carla", 1) == 2);
    app_action(UI_ACTION_FAVORITE); /* Ada is a favourite */
    app_action(UI_ACTION_VIEW_FAVS);
    assert(favorites_only && contact_listed(0) && !contact_listed(1));
    app_request(1); assert(contact_listed(1));
    seek(1); assert(asked && view == VIEW_LOBBY);
    app_key('y');
    assert(!favorites_only && contact_listed(1) && view == 1 && selected == 1 && !asked);
    assert(contacts_profile(1)->trust == TRUST_ACCEPTED && !strcmp(last_notice, "Chat request accepted"));
    seek(2); app_action(UI_ACTION_FAVORITE); /* toggle favorite triggers settle(): Bruno's new chat stays open and listed */
    assert(view == 1 && contact_listed(1));
    app_action(UI_ACTION_VIEW_FAVS); app_request(0); seek(0); app_key('y');
    assert(favorites_only && view == 0 && contact_listed(0)); /* favourite requester keeps FAVS */
    app_action(UI_ACTION_VIEW_ALL);

    /* A-04: CS+2 -> BREAK -> ENTER with no chat open (and stale roster_focus / selected == VIEW_LOBBY) is a safe no-op. */
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); app_connect(); app_ready("Ignacio");
    assert(app_peer(ada, "Ada", 1) == 0 && app_peer(bruno, "Bruno", 1) == 1);
    app_request(1); app_key(6); assert(selected == 1 && asked && view == VIEW_LOBBY);
    app_key(3); assert(!asked && selected == VIEW_LOBBY && view == VIEW_LOBBY);
    n = net_requests;
    app_key(13);
    assert(view == VIEW_LOBBY && selected == VIEW_LOBBY && net_requests == n && !conversation_has(0) && !conversation_has(1));
    app_key(134);
    assert(view == VIEW_LOBBY && selected == VIEW_LOBBY && net_requests == n && !conversation_has(1));
    app_test_session()->roster_focus = 1;
    app_key(13);
    assert(view == VIEW_LOBBY && selected == VIEW_LOBBY && net_requests == n && !conversation_has(0) && !conversation_has(1));
    app_test_session()->roster_focus = 0;
    open_chat(0); selected = VIEW_LOBBY; n = net_requests;
    app_key(13);
    assert(view == 0 && selected == VIEW_LOBBY && net_requests == n);

    /* A-08: BLOCK under VIEW > FAVS settles unlisted non-favourite targets off the cursor. */
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); app_connect(); app_ready("Ignacio");
    assert(app_peer(ada, "Ada", 1) == 0 && app_peer(bruno, "Bruno", 1) == 1);
    app_action(UI_ACTION_FAVORITE); app_action(UI_ACTION_VIEW_FAVS);
    app_request(1); seek(1); assert(asked && contact_listed(1));
    app_action(UI_ACTION_BLOCK);
    assert(contacts_profile(1)->trust == TRUST_BLOCKED && !contact_listed(1) && selected == 0 && !asked);
    assert(!strcmp(last_notice, "Blocked (USER > UNBLCK)"));
    seek(0); app_action(UI_ACTION_FAVORITE); assert(selected == VIEW_LOBBY);
    assert(app_peer("cccccccccccccccc", "Carla", 1) == 2);
    app_request(2); seek(2); assert(asked);
    app_action(UI_ACTION_BLOCK);
    assert(contacts_profile(2)->trust == TRUST_BLOCKED && !contact_listed(2) && selected == VIEW_LOBBY && !asked);
    assert(!strcmp(last_notice, "Blocked (USER > UNBLCK)"));
    app_action(UI_ACTION_VIEW_ALL);

    /* A-11: unblocked non-favourite offline contact with retained chat opens instead of requesting. */
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); ready();
    open_chat(1); type("retained"); assert(app_receive(1, 1, "from bruno"));
    app_action(UI_ACTION_BLOCK);
    assert(contacts_profile(1)->trust == TRUST_BLOCKED && view == VIEW_LOBBY && conversation_has(1));
    app_action(UI_ACTION_BLOCK);
    assert(contacts_profile(1)->trust == TRUST_NONE && conversation_has(1));
    app_peer_state(1, 0, 0);
    open_chat(0); seek(1); n = net_requests; app_key(13);
    assert(view == 1 && !view_app()->roster_focus && net_requests == n && !strcmp(conversation_draft(1), "retained"));
    assert(app_peer("cccccccccccccccc", "Carla", 0) == 2);
    seek(2); n = net_requests; app_key(13);
    assert(view == 1 && net_requests == n && !strcmp(last_notice, "Carla is offline"));

    /* A-14.1: unread arrival notice includes the disambiguating badge for homonyms. */
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); app_connect(); app_ready("Ignacio");
    assert(app_peer(ada, "Sam", 1) == 0 && app_peer(bruno, "Sam", 1) == 1);
    open_chat(0); link_up(1);
    assert(app_receive(1, 1, "hi"));
    assert(!strncmp(last_notice, "New message from ", 17));
    assert(!strcmp(last_notice + 17, view_peer_label(1)));
    assert(strcmp(last_notice + 17, contacts_profile(1)->name) != 0);
    assert(!strncmp(last_notice + 17, "Sam\x7f", 4));
}

int main(void) {
    unsigned i, previous, n, old_sends;
    char text[TEXT_MAX + 2], serial[17];
    app_init(); ready();
    assert(view_app()->lobby_phase == LOBBY_READY);
    ui_menu_visible = 1;
    previous = draws;
    app_ready("Ignacio");
    assert(draws == previous && ui_menu_visible);
    app_lobby_phase(LOBBY_RETRYING);
    assert(connected && view == 0 && view_app()->lobby_phase == LOBBY_RETRYING);
    assert(draws == previous + 1 && ui_menu_visible);
    app_lobby_phase(LOBBY_RETRYING);
    assert(draws == previous + 1);
    app_ready("Ignacio");
    assert(view_app()->lobby_phase == LOBBY_READY && draws == previous + 2 && ui_menu_visible);
    ui_menu_visible = 0;
    n = conversation_state(0)->history_count;
    history_failure = 1;
    assert(!app_receive(0, 1, "No storage") && conversation_state(0)->history_count == n);
    history_failure = 0;
    previous = draws;
    for (i = 0; i < 400; i++) app_tick();
    assert(draws == previous);
    app_time(23, 59, 59);
    assert(clock_hour == 23 && clock_minute == 59 && clock_valid);
    for (i = 0; i < 49; i++) app_idle();
    app_tick();
    assert(clock_hour == 0 && clock_minute == 0 && clock_updates >= 2);
    /* Each second updates the clock; the renderer limits repaints to changed digits. */
    n = clock_updates;
    for (i = 0; i < 50 * 59; i++) app_tick();
    assert(clock_updates == n + 59 && clock_minute == 0 && clock_second == 59);
    for (i = 0; i < 50; i++) app_tick();
    assert(clock_updates == n + 60 && clock_minute == 1 && clock_second == 0);
    n = clock_updates; app_time(24, 0, 0); app_time(0, 60, 0); app_time(0, 0, 60);
    assert(clock_updates == n && connected);
    assert(view == 0 && selected == 0);
    app_key(11); app_key(8); app_key(9); /* up in the editor: no older rows to scroll */
    assert(view == 0 && selected == 0);
    type("borrador de Ada"); open_chat(1);
    assert(!strcmp(conversation_draft(0), "borrador de Ada"));
    type("Hola Bruno");
    assert(app_receive(0, 1, "Hola desde Ada"));
    app_peer_state(1, 2, 1);
    assert(conversation_state(0)->unread == 1 && conversation_state(0)->history_count == 1 && conversation_state(1)->history_count == 0);
    assert(contacts_profile(1)->state == 2 && !strcmp(conversation_draft(1), "Hola Bruno"));
    app_key(13);
    assert(sent_slot == 1 && sent_seq == 1 && !strcmp(sent, "Hola Bruno"));
    assert(!conversation_state(1)->draft_len && !conversation_state(1)->cursor && history_rows[HISTORY_ROWS][0] == '?');
    app_receipt(0, 1); app_receipt(1, 2);
    assert(!conversation_state(1)->draft_len && history_rows[HISTORY_ROWS][0] == '?');
    n = conversation_state(1)->history_count; old_sends = sends;
    app_key('x'); app_key(13); /* typing continues; the second send waits for the ACK */
    assert(sends == old_sends && conversation_state(1)->history_count == n && !strcmp(conversation_draft(1), "x"));
    app_receipt(1, 1);
    assert(history_rows[HISTORY_ROWS][0] == '+' && !strcmp(conversation_draft(1), "x"));
    app_key(12); assert(!conversation_state(1)->draft_len);
    app_peer_state(0, 0, 0); app_peer_state(0, 0, 1);
    assert(app_receive(0, 1, "Nueva sesion"));
    assert(conversation_state(0)->history_count == 2);
    for (i = 2; i < HISTORY_ROWS + 3; i++) {
        snprintf(text, sizeof text, "Linea de historial %u", i); assert(app_receive(1, i, text));
    }
    assert(conversation_state(1)->history_count == HISTORY_ROWS);
    n = conversation_state(1)->history_head; history_failure = 1;
    assert(!app_receive(1, 31, "No storage") && conversation_state(1)->history_head == n);
    assert(conversation_state(1)->history_count == HISTORY_ROWS); history_failure = 0;
    old_sends = sends;
    app_key(128); assert(conversation_state(1)->scroll && !conversation_state(1)->unread);
    app_key(13); assert(!conversation_state(1)->scroll);
    n = draws; app_key(13); assert(draws == n && sends == old_sends);
    app_key(128); assert(conversation_state(1)->scroll == 1);
    n = draws; previous = chat_renders; assert(app_receive(1, 30, "Llega mientras lees"));
    assert(conversation_state(1)->scroll == 2 && conversation_state(1)->unread == 1 && draws > n && chat_renders == previous);
    assert(!strncmp(last_notice, "New message from ", 17) && !strcmp(last_notice + 17, contacts_profile(1)->name));
    while (conversation_state(1)->scroll < HISTORY_ROWS - CHAT_ROWS) app_key(128);
    assert(conversation_state(1)->scroll == HISTORY_ROWS - CHAT_ROWS);
    previous = chat_renders; assert(app_receive(1, 31, "Tope de anillo lleno"));
    assert(conversation_state(1)->scroll == HISTORY_ROWS - CHAT_ROWS && chat_renders == previous + 1);
    app_action(UI_ACTION_FAVORITE);
    assert(favorites == 1 && !strcmp(favorite_serial, peer_serial(1)) && favorite_value == 1 && contacts_profile(1)->favorite);
    favorite_failure = 1; app_action(UI_ACTION_FAVORITE);
    assert(contacts_profile(1)->favorite && !strcmp(last_notice, "Favourites not saved")); favorite_failure = 0;
    connected = 0; app_action(UI_ACTION_FAVORITE);
    assert(favorites == 3 && !favorite_value && !contacts_profile(1)->favorite);
    app_action(UI_ACTION_FAVORITE); assert(favorites == 4 && contacts_profile(1)->favorite); connected = 1;
    app_action(UI_ACTION_STATE_AWAY); assert(sent_state == 1 && local_state == 1);
    state_failure = 1; app_action(UI_ACTION_STATE_BUSY); assert(sent_state == 2 && local_state == 1); state_failure = 0;
    app_action(UI_ACTION_STATE_ONLINE); assert(sent_state == 0 && local_state == 0);
    app_action(UI_ACTION_STATE_AWAY); assert(sent_state == 1 && local_state == 1);
    assert(conversation_state(1)->scroll);
    type("conservar"); send_failure = 1; app_key(13);
    assert(connected && !strcmp(conversation_draft(1), "conservar"));
    assert(conversation_state(1)->scroll && conversation_state(1)->unread);
    n = (conversation_state(1)->history_head + conversation_state(1)->history_count - 1) % HISTORY_ROWS;
    assert(history_rows[HISTORY_ROWS + n][0] == '!');
    send_failure = 0; app_key(13);
    assert(!conversation_state(1)->scroll && !conversation_state(1)->unread);
    assert(!conversation_state(1)->draft_len && !strcmp(sent, "conservar"));
    for (i = 0; i < 1499; i++) app_tick();
    assert(!cancels); app_tick(); assert(cancels == 1);
    assert(!strcmp(conversation_draft(1), "conservar") && conversation_state(1)->cursor == 9);
    app_receipt(1, sent_seq); assert(!strcmp(conversation_draft(1), "conservar"));
    app_key(12); assert(!strcmp(conversation_draft(1), "conserva"));
    n = conversation_state(0)->history_count; ready();
    assert(!strcmp(conversation_draft(0), "borrador de Ada") && conversation_state(0)->history_count == n);
    assert(!strcmp(conversation_draft(1), "conserva") && contacts_profile(1)->favorite);
    assert(app_peer(ada, "Nombre con espacio largo", 1) == 0);
    assert(!strcmp(peer_serial(0), ada) && !strcmp(contacts_profile(0)->name, "Nombre con e"));
    assert(app_peer("short", "Bad", 1) == MAX_CONTACTS);
    assert(app_peer("aaaaaaaaaaaaaaaaa", "Bad", 1) == MAX_CONTACTS);
    for (i = 2; i < MAX_CONTACTS; i++) {
        snprintf(serial, sizeof serial, "%016x", i); assert(app_peer(serial, "Extra", 1) == i);
    }
    assert(app_peer("cccccccccccccccc", "Overflow", 1) == MAX_CONTACTS);
    assert(app_peer(ada, "Ada_lab", 1) == 0);
    previous = draws;
    assert(app_peer(ada, "Ada_lab", 1) == 0 && draws == previous);
    for (i = 1; i < MAX_CONTACTS; ++i) nav(10);
    assert(selected == MAX_CONTACTS - 1);
    nav(10); assert(selected == MAX_CONTACTS - 1);
    for (i = 1; i < MAX_CONTACTS; ++i) nav(11);
    assert(selected == 1 && view == 1); /* Bruno, an online favourite, leads the list */
    nav(10);
    assert(selected == 0 && view == 1 && conversation_state(0)->unread); /* pointing opens nothing */
    app_key(13); assert(view == 0 && conversation_state(0)->unread == 0);
    type("1568csf");
    assert(!strcmp(conversation_draft(0), "borrador de Ada1568csf"));
    for (i = 0; i < 7; ++i) app_key(12);
    /* Cursor movement and mid-line insert/delete (SpecTalkZX editor). */
    assert(!strcmp(conversation_draft(0), "borrador de Ada") && conversation_state(0)->cursor == 15);
    app_key(8); app_key(8); app_key(8);
    assert(conversation_state(0)->cursor == 12);
    type("gran ");
    assert(!strcmp(conversation_draft(0), "borrador de gran Ada") && conversation_state(0)->cursor == 17);
    for (i = 0; i < 5; ++i) app_key(12);
    assert(!strcmp(conversation_draft(0), "borrador de Ada") && conversation_state(0)->cursor == 12);
    for (i = 0; i < 10; ++i) app_key(9);
    assert(conversation_state(0)->cursor == 15);
    /* Direct scroll keys (CS+3/4, SS+Q/W/E/I) and Fast-Reply TAB (CS+2 = 6). */
    link_up(2); assert(app_receive(2, 1, "Urgente desde Extra"));
    assert(conversation_state(2)->unread == 1);
    app_key(6);
    assert(view == 2 && selected == 2 && conversation_state(2)->unread == 0);
    app_key(6);
    assert(view == 0 && selected == 0);
    nav(11); app_key(13); assert(view == 1); /* Bruno, the favourite, sits above Ada */
    n = chat_renders; previous = chat_scrolls;
    app_key(128); assert(conversation_state(1)->scroll == 1);
    app_key(131); assert(conversation_state(1)->scroll == 2);
    app_key(129); assert(conversation_state(1)->scroll == 1);
    app_key(132); assert(conversation_state(1)->scroll == 0);
    app_key(128); app_key(128); assert(conversation_state(1)->scroll == 2);
    /* One-row steps move the panel (ui_chat_scroll); only LIVE redraws the chat. */
    assert(chat_scrolls == previous + 6 && chat_renders == n);
    app_key(130); assert(conversation_state(1)->scroll == 0 && chat_renders == n + 1);
    app_key(128); assert(conversation_state(1)->scroll == 1);
    app_key(133); assert(conversation_state(1)->scroll == 0);
    /* In the editor up/down scroll too; CS+ENTER (134) is LIVE there and ENTER elsewhere. */
    app_key(11); app_key(11); assert(conversation_state(1)->scroll == 2 && selected == 1);
    app_key(10); assert(conversation_state(1)->scroll == 1 && selected == 1);
    n = sends; app_key(134); assert(conversation_state(1)->scroll == 0 && view == 1 && sends == n);
    app_key(3); nav(10); app_key(134); assert(view == 0); /* in the list CS+ENTER opens like ENTER */
    n = conversation_state(0)->history_count;
    memset(text, 'a', TEXT_MAX); text[TEXT_MAX] = 0;
    assert(app_receive(0, 1, text) && conversation_state(0)->history_count == n + 4);
    app_peer_state(0, 3, 1); app_peer_state(MAX_CONTACTS, 0, 1);
    assert(contacts_profile(0)->state == 0);
    app_disconnect("Corte");
    assert(!connected && !contacts_profile(0)->online && !contacts_profile(1)->online);
    assert(!strcmp(conversation_draft(0), "borrador de Ada"));
    assert(!app_receive(0, 1, "Offline"));
    assert(closes && connects);
    partial_receive();
    compact_chat_contract();
    forget_contact();
    send_restores_input();
    consent();
    chat_requests();
    request_shortcut();
    offline_rows();
    favorites_filter();
    saved_management();
    blocked_chat();
    full_directory(); chats_and_sweep();
    explicit_roster_focus();
    memset(saved_entries, 0, sizeof saved_entries);
    strcpy(saved_entries[0][31], ada);
    strcpy(saved_entries[1][12], ada);
    strcpy(favorite_serial, ada); strcpy(blocked_serial, ada);
    app_init(); app_connect();
    assert(!connected && contacts_count() == 1 && contacts_find(ada) == 0);
    assert(!contacts_profile(0)->online && contacts_profile(0)->favorite && contacts_profile(0)->trust == TRUST_BLOCKED);
    assert(app_peer(ada, "Ada_lab", 1) == 0);
    app_connect();
    assert(contacts_count() == 1 && !contacts_profile(0)->online && !strcmp(contacts_profile(0)->name, "Ada_lab"));
    lists_fail = 1;
    assert(!app_prepare_storage() && !strcmp(last_notice, "Saved lists unreadable; retry ONLINE"));
    lists_fail = 0;
    assert(app_prepare_storage());

    /* Sound triggers, anti-spam initial sync, 4-tab CONFIG (live for the session, SAVE persists), and startup modes. */
    saved_cfg = (SavedConfig){SOUND_MASK_ALL, 1, 1, 0, 0, 0};
    config_fail = config_save_fail = 0; config_saves = 0; last_utc_hours = 1; last_ui_key = 0;
    sound_set_mask(SOUND_MASK_ALL); sound_test_reset();
    memset(saved_entries, 0, sizeof saved_entries);
    favorite_serial[0] = blocked_serial[0] = 0;
    app_init(); app_connect();
    assert(!sound_test_count());
    app_ready("Ignacio");
    assert(sound_test_count() == 1 && sound_test_last() == SOUND_CONNECT);
    strcpy(favorite_serial, ada);
    assert(app_peer(ada, "Ada", 1) == 0);
    assert(sound_test_count() == 1); /* initial lobby sync never spams favorite cue */
    app_lobby_complete();
    assert(app_peer(bruno, "Bruno", 1) == 1);
    app_peer_state(0, 0, 0);
    assert(sound_test_count() == 1);
    app_peer_state(0, 0, 1);
    assert(sound_test_count() == 2 && sound_test_last() == SOUND_FAVORITE);
    app_request(1);
    assert(sound_test_count() == 3 && sound_test_last() == SOUND_REQUEST);
    nav(10); app_key('y'); link_up(1);
    assert(app_receive(1, 1, "hi there") && sound_test_count() == 4 && sound_test_last() == SOUND_MESSAGE);
    app_action(UI_ACTION_CONFIG);
    assert(saved_list == PANEL_SETTINGS && saved_index == 0 && !view_app()->cfg_dirty);
    /* Edit SETTINGS and SOUNDS with zero XFS writes; every change is live at once. */
    app_time(14, 15, 0);
    app_key(13); assert(view_app()->cfg_tz == 2 && last_utc_hours == 2 && clock_hour == 15 && view_app()->cfg_dirty);
    nav(10); app_key(13); assert(view_app()->cfg_theme == 2 && last_ui_key == '2');
    nav(10); app_key(13); assert(view_app()->cfg_startup == 1);
    nav(10); app_key(13); assert(view_app()->cfg_filter == 1 && favorites_only);
    nav(10); app_key(13); assert(view_app()->cfg_hide_logo == 1 && !saved_cfg.hide_logo && !config_saves);
    app_key(6); assert(saved_list == PANEL_SOUNDS && saved_index == 0 && view_app()->cfg_dirty);
    nav(10); app_key(13); /* CONNECT/DISCNT off in RAM without saving to XFS yet */
    assert(sound_mask() == (SOUND_MASK_ALL & ~SOUND_BIT_LINK) && !config_saves);
    app_key(3); /* BREAK keeps every change active for this session, still unsaved */
    assert(!saved_list && view_app()->cfg_dirty && last_utc_hours == 2 && clock_hour == 15 && last_ui_key == '2' &&
           favorites_only && sound_mask() == (SOUND_MASK_ALL & ~SOUND_BIT_LINK) && !config_saves);
    app_connect(); /* so does a reconnection */
    assert(last_utc_hours == 2 && sound_mask() == (SOUND_MASK_ALL & ~SOUND_BIT_LINK) && view_app()->cfg_dirty);

    /* CONFIG reopens on the session values; SAVE persists them in OZC2. */
    app_action(UI_ACTION_CONFIG);
    assert(view_app()->cfg_tz == 2 && view_app()->cfg_theme == 2 && view_app()->cfg_startup == 1 &&
           view_app()->cfg_filter == 1 && view_app()->cfg_hide_logo == 1 && view_app()->cfg_dirty);
    nav(10); nav(10); nav(10); nav(10); nav(10); nav(10); app_key(13); /* row 6 SAVE */
    assert(config_saves == 1 && saved_cfg.utc_hours == 2 && saved_cfg.theme == 2 && saved_cfg.startup == 1 &&
           saved_cfg.filter == 1 && saved_cfg.hide_logo == 1 && saved_index == 5 && saved_cfg.sound_mask == (SOUND_MASK_ALL & ~SOUND_BIT_LINK) &&
           !view_app()->cfg_dirty && !strcmp(last_notice, "Settings saved"));
    app_key(6); assert(saved_list == PANEL_SOUNDS);
    nav(10); nav(10); app_key(13); /* CHAT REQUESTS off: silent & still unsaved */
    assert(sound_mask() == (SOUND_MASK_ALL & ~(SOUND_BIT_LINK | SOUND_BIT_REQUEST)) && config_saves == 1 && view_app()->cfg_dirty);
    app_disconnect("Bye");
    assert(sound_test_count() == 4); /* suppressed by link bit */
    config_save_fail = 1;
    nav(10); nav(10); nav(10); app_key(13); /* SAVE at row 5 fails -> stays dirty */
    assert(config_saves == 1 && view_app()->cfg_dirty && !strcmp(last_notice, "Settings not saved"));
    config_save_fail = 2; app_key(13);
    assert(config_saves == 1 && view_app()->cfg_dirty && !strcmp(last_notice, "Save unverified. Retry to confirm"));
    config_save_fail = 0; app_key(13); /* retry SAVE succeeds */
    assert(config_saves == 2 && !view_app()->cfg_dirty &&
           saved_cfg.sound_mask == (SOUND_MASK_ALL & ~(SOUND_BIT_LINK | SOUND_BIT_REQUEST)));
    nav(11); nav(11); nav(11); nav(11); nav(11); /* back to row 0 (SOUNDS) */
    app_key(13); /* SOUNDS off silences every category */
    assert(!sound_mask());
    app_ready("Ignacio"); app_request(1);
    assert(sound_test_count() == 4);
    nav(10); nav(10); app_key(13); /* CHAT REQUESTS on switches SOUNDS on and previews */
    assert(sound_mask() == (SOUND_BIT_MASTER | SOUND_BIT_REQUEST) && sound_test_count() == 5 && sound_test_last() == SOUND_REQUEST);
    app_key(13); /* the last category off switches SOUNDS off */
    assert(!sound_mask() && sound_test_count() == 5);
    nav(11); nav(11); app_key(13); /* SOUNDS on restores every category and previews */
    assert(sound_mask() == SOUND_MASK_ALL && sound_test_count() == 6 && sound_test_last() == SOUND_CONNECT);
    sound_set_mask(SOUND_BIT_REQUEST); assert(!sound_mask()); /* a category without SOUNDS is silent */
    sound_set_mask(SOUND_BIT_MASTER); assert(!sound_mask()); /* SOUNDS without a category too */
    sound_set_mask(SOUND_MASK_ALL);
    nav(10); nav(10); nav(10); nav(10); nav(10); app_key(13); app_key(3); /* SAVE, close */
    assert(!view_app()->cfg_dirty && saved_cfg.sound_mask == SOUND_MASK_ALL);

    /* Saved STARTUP=OFFLINE applies theme/filter while remaining disconnected; BUSY starts in BUSY. */
    {
        unsigned before = connects;
        saved_cfg = (SavedConfig){SOUND_MASK_ALL, -3, 3, 3, 1, 0};
        app_init(); app_connect();
        assert(connects == before && !connected && last_ui_key == '3' && favorites_only && last_utc_hours == -3);
        saved_cfg.startup = 2; saved_cfg.filter = 0; saved_cfg.theme = 2;
        app_init(); app_connect();
        assert(connects == before + 1 && local_state == 2 && last_ui_key == '2' && !favorites_only);

        /* Open panel shields conversation_redraw/marked from OVL_PANELS reentrancy during MATCH/UDP. */
        ready(); open_chat(1); app_action(UI_ACTION_CONFIG);
        before = chat_renders;
        assert(app_receive(1, 2, "bg msg"));
        assert(chat_renders == before);
        app_key(3);
        assert(chat_renders > before);
    }

    settings_name();
    prerelease_regressions();
    printf("PASS: %u contacts and %u chats (limit, CLOSE, lobby sweep), slot63 drafts/receipts/history, saved lists, name editor, events/retries/requests/clock/idle\n", MAX_CONTACTS, MAX_CHATS);
    return 0;
}
