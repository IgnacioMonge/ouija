/* GPL-2.0-only; rendering ABI inherited from SpecTalkZX. */
#ifndef OUIJA_UI_H
#define OUIJA_UI_H
#include "abi.h"
#include "frame.h"

extern uint8_t current_theme;
extern uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
extern void print_str64_char(uint8_t c) __z88dk_fastcall;
extern void v40_frame(void);
extern void v40_clock_char(uint8_t c) __z88dk_fastcall;
extern void v40_menu_root(uint8_t focus) __z88dk_fastcall;
extern void ikkle_draw(uint8_t y, uint8_t x, const char *s, uint8_t attr);
#define IKKLE_LOW 0x80 /* ikkle_draw y flag: glyphs one scanline lower (3..6) */
extern void ui_reset_cache(void);
extern uint8_t read_key(void);
/* Chat panel and cache one row up (new row at the bottom), or down when older is set;
   returns the entering chat row. */
extern uint8_t scroll_main_zone(uint8_t rows) __z88dk_fastcall; /* rows up; 0: one down */
extern uint8_t ui_menu_visible, ui_menu_focus, ui_menu_item;
extern const uint8_t ui_menu_counts[]; /* options per tab; 0 = direct tab */
extern void taboption_init(void);
extern uint8_t taboption_key(uint8_t key) __z88dk_fastcall;
extern void taboption_hide(void);
/* Rewrites the binary labels in RAM: bit 0 ONLINE|DISCNT, 1 ADDFAV|REMFAV, 2 BLOCK|UNBLCK,
   3 FAVS|ALL. */
extern void ui_menu_toggle(uint8_t flags) __z88dk_fastcall;
void ui_yield(void);

enum {
    UI_MENU_NONE = 0,
    UI_ACTION_STATE_ONLINE = 1, UI_ACTION_STATE_AWAY, UI_ACTION_STATE_BUSY,
    UI_ACTION_FAVORITE, UI_ACTION_BLOCK, UI_ACTION_FORGET, UI_ACTION_CLEAR, UI_ACTION_FILTER,
    UI_ACTION_CONFIG, UI_ACTION_HELP, UI_ACTION_ABOUT,
    UI_MENU_CONSUMED = 255
};

#define UI_LOBBY 1
#define UI_STATUS 2
#define UI_CHAT 4
#define UI_INPUT 8
#define UI_ALL 16
#define UI_THEME 32 /* colours only: a theme change keeps pixels and text caches */

/* UI reads this model; no network or model mutation in render functions. */
void ui_render(uint8_t flags) __z88dk_fastcall;
void ui_input_dirty(uint8_t spec) __z88dk_fastcall;
void ui_chat_mark(uint8_t row, char marker) __z88dk_callee;
uint8_t ui_chat_room(uint8_t rows) __z88dk_fastcall;
void ui_chat_row(uint8_t index, const char *line) __z88dk_callee;
void ui_chat_scroll(uint8_t older) __z88dk_fastcall;
void ui_init(void);
void ui_key(uint8_t key) __z88dk_fastcall;
uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall;
void ui_tick(void);
void ui_notify(const char *message) __z88dk_fastcall;
void ui_ask(uint8_t on) __z88dk_fastcall;
#endif
