/* OuijaZX session/UI contract. GPL-2.0-only. */
#ifndef OUIJA_APP_H
#define OUIJA_APP_H
#include <stdint.h>
#ifdef OUIJA_HOST
#define __z88dk_fastcall
#define __z88dk_callee
#endif
#define MAX_CONTACTS 8
#define HISTORY_ROWS 32
#if (MAX_CONTACTS & (MAX_CONTACTS - 1)) || (HISTORY_ROWS & (HISTORY_ROWS - 1))
#error "ring indexes wrap with a mask"
#endif
#define CHAT_ROWS 15
#define CHAT_WIDTH 40
#define LOBBY_ROWS 15
#define TEXT_MAX 120
#define VIEW_LOBBY 255
#define UI_LOBBY 1
#define UI_STATUS 2
#define UI_CHAT 4
#define UI_INPUT 8
#define UI_ALL 16
#define UI_THEME 32 /* colours only: a theme change keeps pixels and text caches */

typedef struct {
    uint16_t id;
    char name[13];
    uint8_t online, state, favorite, unread;
    char draft[TEXT_MAX + 1];
    uint8_t draft_len;
    uint8_t history_count, history_head, scroll;
    char serial[17];
} Contact;

extern Contact contacts[MAX_CONTACTS];
Contact *contact_at(uint8_t slot) __z88dk_fastcall;
extern char self_name[13];
extern uint8_t connected, local_state, selected, view;
extern uint8_t clock_valid, clock_hour, clock_minute;
extern uint8_t draft_cursor[MAX_CONTACTS], dirty_row;
extern uint8_t input_from, input_to;
/* The cursor (selected) only points at a row; ENTER activates it. view is the open chat. */
/* Session consent per contact: only accepted contacts may complete a pairing they started. */
#define TRUST_NONE 0
#define TRUST_REQUEST 1
#define TRUST_ACCEPTED 2
/* Listed and selectable, never paired: its chat stays closed until USERS > UNBLCK. */
#define TRUST_BLOCKED 3
extern uint8_t trust[MAX_CONTACTS];
extern char dirty_mark;
/* USERS > FAVS: the lobby lists only favourites while set. */
extern uint8_t favorites_only;
/* CONFIG manages persistent entries without consuming live contact slots. */
extern uint8_t saved_list, saved_index; /* 0 closed, 1 friends, 2 blocked; physical list index */
uint8_t contact_listed(uint8_t slot) __z88dk_fastcall;
/* USERS acts on `selected`, the row under the cursor; >= MAX_CONTACTS when nothing is selected.
   A selected request traps the keys, so the menu cannot reach it. */

void app_init(void);
void app_key(uint8_t key) __z88dk_fastcall;
void app_tick(void);
uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee;
void app_ready(const char *name) __z88dk_fastcall;
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee;
void app_reset_receive(uint8_t slot) __z88dk_fastcall;
void app_request(uint8_t slot) __z88dk_fastcall;
/* The ringing PAIR ended with no answer: a row still asking stops. Any other slot is ignored. */
void app_request_gone(uint8_t slot) __z88dk_fastcall;
/* A link came up: a contact not yet accepted has accepted this client's request. */
void app_linked(uint8_t slot) __z88dk_fastcall;
/* "<name><text>" on the notice line: what became of this client's request. */
void app_answer(uint8_t slot, const char *text) __z88dk_callee;
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void app_receipt(uint8_t slot, uint16_t seq) __z88dk_callee;
void app_send_failed(const char *reason) __z88dk_fastcall;
void app_time(uint8_t hour, uint8_t minute, uint8_t second) __z88dk_callee;
void app_disconnect(const char *reason) __z88dk_fastcall;
void app_connect(void);
/* Retransmits from text, which must stay unchanged until ACK or net_cancel_send. */
uint8_t net_send_message(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void net_cancel_send(void);
/* Pair without a message; 0 when the contact is offline or another request is under way. */
uint8_t net_request(uint8_t slot) __z88dk_fastcall;
/* Tells a ringing requester no and releases its PAIR. */
void net_reject(uint8_t slot) __z88dk_fastcall;
void net_forget(uint8_t slot) __z88dk_fastcall;
uint8_t net_set_state(uint8_t state) __z88dk_fastcall;
/* List edits return 1 on confirmed success, 0 on failure, or this if XFS is uncertain. */
#define SAVED_LIST_UNVERIFIED 2
uint8_t net_set_favorite(uint8_t slot, uint8_t value) __z88dk_callee;
uint8_t net_is_favorite(const char *serial) __z88dk_fastcall;
uint8_t net_set_blocked(uint8_t slot, uint8_t value) __z88dk_callee;
uint8_t net_is_blocked(const char *serial) __z88dk_fastcall;
const char *net_saved_entry(uint8_t list, uint8_t index) __z88dk_callee;
uint8_t net_saved_ready(uint8_t list) __z88dk_fastcall;
uint8_t net_saved_remove(uint8_t list, uint8_t index) __z88dk_callee;
void net_connect(void);
void net_close(void);
void net_poll(void);

/* UI reads this model; no network or model mutation in render functions. */
void ui_render(uint8_t flags) __z88dk_fastcall;
uint8_t ui_chat_room(uint8_t rows) __z88dk_fastcall;
void ui_chat_row(uint8_t index, const char *line);
void ui_chat_scroll(uint8_t older) __z88dk_fastcall;
/* Resident taboption callbacks retain the shared UI controls. Binary options act on the
   live state, which their label shows when the menu opens. */
void app_menu_favorite(void); /* ADDFAV | REMFAV */
void app_menu_block(void);    /* BLOCK | UNBLCK */
void app_menu_forget(void);
void app_menu_clear(void);
void app_menu_filter(void);   /* FAVS | ALL */
/* STATUS owns the connection: a state chosen offline connects with it. */
void app_menu_state_online(void); /* ONLINE | DISCNT */
void app_menu_state_away(void);
void app_menu_state_busy(void);
void app_menu_theme1(void);
void app_menu_theme2(void);
void app_menu_theme3(void);
void app_menu_theme4(void);
void app_menu_config(void);
void app_menu_about(void);
void app_menu_open(void); /* LIVE: keys only since T-25 */
#endif
