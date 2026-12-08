/* UX operations for the application; GPL-2.0-only. Rendering ABI inherited from SpecTalkZX. */
#ifndef OUIJA_UI_H
#define OUIJA_UI_H
#include "abi.h"

enum {
    UI_MENU_NONE = 0,
    UI_ACTION_STATE_ONLINE = 1, UI_ACTION_STATE_AWAY, UI_ACTION_STATE_BUSY,
    UI_ACTION_FAVORITE, UI_ACTION_BLOCK, UI_ACTION_FORGET, UI_ACTION_CLOSE, UI_ACTION_VIEW_ALL, UI_ACTION_VIEW_FAVS,
    UI_ACTION_CONFIG, UI_ACTION_HELP, UI_ACTION_ABOUT,
    UI_MENU_CONSUMED = 255
};

#define UI_LOBBY 1
#define UI_STATUS 2
#define UI_CHAT 4
#define UI_INPUT 8
#define UI_ALL 16
#define UI_THEME 32 /* colours only: a theme change keeps pixels and text caches */
#define UI_CURSOR 64 /* only the lobby cursor moved: its old and new rows */

uint8_t read_key(void);
/* Mask the physical switch that answered until it is released. */
void ui_consume_confirmation(uint8_t key) __z88dk_fastcall;
uint8_t key_down(void); /* non-zero while the last key read is still held */
/* UI reads view.h; no network or model mutation in render functions. */
void ui_render(uint8_t flags) __z88dk_fastcall;
void ui_input_dirty(uint8_t spec) __z88dk_fastcall;
/* row is a display index of the open chat, as view_history counts it. */
void ui_chat_mark(uint8_t row, char marker) __z88dk_callee;
uint8_t ui_chat_room(uint8_t rows) __z88dk_fastcall;
void ui_chat_row(uint8_t index, const char *line) __z88dk_callee;
void ui_chat_scroll(uint8_t older) __z88dk_fastcall;
void ui_init(void);
void ui_draw_name(void); /* Refresh the editable NAME row in SETTINGS. */
/* Resident startup message: no SRAM, and preserves the cold loader block for ENTER retry. */
void ui_boot_error(const char *reason) __z88dk_fastcall;
void ui_key(uint8_t key) __z88dk_fastcall;
uint8_t ui_theme(void); /* the theme in use, 1..4 */
/* Menu keys: UI_MENU_NONE when closed, UI_MENU_CONSUMED, or the UI_ACTION_* chosen. */
uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall;
uint8_t ui_menu_shown(void);
void ui_menu_hide(void);
/* Rewrites the binary labels: bit 0 ONLINE|DISCNT, 1 ADDFAV|REMFAV, 2 BLOCK|UNBLCK,
   3 FAVS|ALL. */
void ui_menu_toggle(uint8_t flags) __z88dk_fastcall;
/* Once per frame: notices, blinking markers and menu animation advance here. */
void ui_tick(void);
/* Advance the reflection at the foreground frame boundary. Nonzero during a visible pass. */
uint8_t ui_question_frame(void);
void ui_notify(const char *message) __z88dk_fastcall;
void ui_notify_now(const char *message) __z88dk_fastcall;
void ui_request(const char *name) __z88dk_fastcall;
/* Use ui_ask for every question taking an answer: its text stays pinned under a moving highlight.
   0 clears the question, 1 asks about a chat request. */
enum { UI_ASK_DISCONNECT = 5 };
void ui_ask(uint8_t question) __z88dk_fastcall;
#endif
