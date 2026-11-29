/* GPL-2.0-only; rendering ABI inherited from SpecTalkZX. */
#ifndef OUIJA_UI_H
#define OUIJA_UI_H
#include <stdint.h>

extern uint8_t current_theme, theme_attrs[20];
extern uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
extern const uint8_t theme_raw[100];
extern void clear_line(uint8_t y, uint8_t attr) __z88dk_callee;
extern void clear_zone(uint8_t y, uint8_t count, uint8_t attr) __z88dk_callee;
extern void print_str64_char(uint8_t c) __z88dk_fastcall;
extern void print_big_str(uint8_t y, uint8_t x, const char *s, uint8_t attr) __z88dk_callee;
extern void draw_badge(void);
extern void draw_logo(void);
extern void draw_divider(void);
extern void draw_alto_stripes(void);
extern void v40_frame(void);
extern void v40_clock_char(uint8_t c) __z88dk_fastcall;
extern void v40_menu_root(uint8_t focus) __z88dk_fastcall;
extern void ikkle_draw(uint8_t y, uint8_t x, const char *s, uint8_t attr);
#define IKKLE_LOW 0x80 /* ikkle_draw y flag: glyphs one scanline lower (3..6) */
extern void ui_reset_cache(void);
extern void frame_wait(void);
/* FRAMES low byte ($5C78): only the ROM ISR advances it, once per frame_wait. */
extern volatile uint8_t rom_frames;
extern uint8_t read_key(void);
/* Chat panel and cache one row up (new row at the bottom), or down when older is set;
   returns the entering chat row. */
extern uint8_t scroll_main_zone(uint8_t rows) __z88dk_fastcall; /* rows up; 0: one down */
extern uint8_t ui_menu_visible, ui_menu_focus, ui_menu_item;
extern const uint8_t ui_menu_counts[]; /* options per tab; 0 = direct tab */
extern void taboption_init(void);
extern void taboption_key(uint8_t key) __z88dk_fastcall;
extern void taboption_hide(void);
extern void taboption_cursor(uint8_t tab) __z88dk_fastcall;
/* T-27: one pixel right for the tab name just drawn on row 2 (the rolled options match). */
extern void tab_shift(uint8_t tab) __z88dk_fastcall;
/* Rewrites the binary labels in RAM: bit 0 ONLINE|DISCNT, 1 ADDFAV|REMFAV, 2 BLOCK|UNBLCK,
   3 FAVS|ALL. */
extern void ui_menu_toggle(uint8_t flags) __z88dk_fastcall;
extern char *sb_append(char *dst, const char *src, const char *limit) __z88dk_callee;

void ui_init(void);
void ui_key(uint8_t key) __z88dk_fastcall;
uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall;
void ui_tick(void);
void ui_notify(const char *message) __z88dk_fastcall;
void ui_ask(uint8_t on) __z88dk_fastcall;
#endif
