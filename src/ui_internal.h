/* Bindings between ui.c and the ASM renderer only; GPL-2.0-only. */
#ifndef OUIJA_UI_INTERNAL_H
#define OUIJA_UI_INTERNAL_H
#include "ui.h"
#include "client_limits.h"

extern uint8_t current_theme;
extern uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
extern char ui_menu_labels[];
extern char chat_cache[CHAT_ROWS][CHAT_WIDTH + 3];
void print_str64_char(uint8_t c) __z88dk_fastcall;
/* Chat text[0..40] in bytes 1..21 of screen row `row`: draws only the bytes whose characters
   differ from cache and leaves cache equal to text. Bitmap only. */
void chat_line(const char *text, char *cache, uint8_t row) __z88dk_callee;
void scroll_lobby_pixels(uint8_t up) __z88dk_fastcall;
void lobby_heading_rule(uint8_t row, uint8_t halves, uint8_t attr) __z88dk_callee;
void lobby_count_shift(void);
/* Scroll mark: dots on the chat's right frame line for 45 frames after the user scrolls it. */
void scroll_mark_chat(const void *chat) __z88dk_fastcall;  /* its ConversationState, after a user scroll */
void scroll_mark_tick(void);
void scroll_mark_off(void);  /* the line whole again, now */
/* Layout of each palette record emitted by v40_assets.py. */
typedef struct { uint8_t ink[8], chat_bar, contacts_bar, selection; } Palette;
extern const Palette v40_palettes[];
void v40_editor_char(uint8_t ch) __z88dk_fastcall;
void v40_clock_char(uint8_t c) __z88dk_fastcall;
void v40_header_text(const char *text, char *cache) __z88dk_callee;
void v40_menu_action(void);
void ikkle_draw_scan(uint8_t y, uint8_t x, const char *s, uint8_t attr, uint8_t scan) __z88dk_callee;
void ikkle_draw(uint8_t y, uint8_t x, const char *s, uint8_t attr) __z88dk_callee;
void ui_reset_cache(void);
void ui_draw_panel(void);
/* Chat panel and cache one row up (new row at the bottom), or down when older is set;
   returns the entering chat row. */
uint8_t scroll_main_zone(uint8_t rows) __z88dk_fastcall; /* rows up; 0: one down */
extern uint8_t ui_menu_visible, ui_menu_focus, ui_menu_item;
extern const uint8_t ui_menu_counts[]; /* options per tab; 0 = direct tab */
void taboption_init(void);
/* 0x90 toggles; returns 0, or the chosen option 1..15 in tab order. */
uint8_t taboption_key(uint8_t key) __z88dk_fastcall;
void taboption_hide(void);
/* One animation step of a running label roll; called each frame. */
void taboption_tick(void);
void spectrum_render_menu(void);
#endif
