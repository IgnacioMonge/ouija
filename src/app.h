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
extern char self_name[13];
extern uint8_t connected, local_state, selected, view;
extern uint8_t clock_valid, clock_hour, clock_minute;
extern uint8_t draft_cursor[MAX_CONTACTS], dirty_row;
/* Session consent per contact: only accepted contacts may complete a pairing they started. */
#define TRUST_NONE 0
#define TRUST_REQUEST 1
#define TRUST_ACCEPTED 2
extern uint8_t trust[MAX_CONTACTS];
extern char dirty_mark;

void app_init(void);
void app_key(uint8_t key) __z88dk_fastcall;
void app_tick(void);
uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee;
void app_ready(const char *name) __z88dk_fastcall;
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee;
void app_reset_receive(uint8_t slot) __z88dk_fastcall;
void app_request(uint8_t slot) __z88dk_fastcall;
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void app_receipt(uint8_t slot, uint16_t seq) __z88dk_callee;
void app_send_failed(const char *reason) __z88dk_fastcall;
void app_time(uint8_t hour, uint8_t minute, uint8_t second) __z88dk_callee;
void app_disconnect(const char *reason) __z88dk_fastcall;
void app_connect(void);
/* Retransmits from text, which must stay unchanged until ACK or net_cancel_send. */
uint8_t net_send_message(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void net_cancel_send(void);
void net_forget(uint8_t slot) __z88dk_fastcall;
uint8_t net_set_state(uint8_t state) __z88dk_fastcall;
uint8_t net_set_favorite(uint8_t slot, uint8_t value) __z88dk_callee;
uint8_t net_is_favorite(const char *serial) __z88dk_fastcall;
uint8_t net_block(uint8_t slot) __z88dk_fastcall;
uint8_t net_unblock_all(void);
void net_connect(void);
void net_close(void);
void net_poll(void);

/* UI reads this model; no network or model mutation in render functions. */
void ui_render(uint8_t flags) __z88dk_fastcall;
void ui_chat_append(const char *line) __z88dk_fastcall;
/* Resident taboption callbacks retain the shared UI controls. */
void app_menu_unread(void);
void app_menu_favorite(void);
void app_menu_clear(void);
void app_menu_forget(void);
void app_menu_block(void);
void app_menu_unblock(void);
void app_menu_open(void);
void app_menu_state_online(void);
void app_menu_state_away(void);
void app_menu_state_busy(void);
void app_menu_disconnect(void);
void app_menu_theme1(void);
void app_menu_theme2(void);
void app_menu_theme3(void);
void app_menu_theme4(void);
#endif
