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
extern void draw_badge_dither(uint8_t count) __z88dk_fastcall;
extern void draw_alto_stripes(void);
extern void notif_draw(uint8_t x, const char *s, uint8_t attr);
extern void notif_clear(void);
extern void ikkle_draw(uint8_t y, uint8_t x, const char *s, uint8_t attr);
extern void ui_reset_cache(void);
extern void frame_wait(void);
extern uint8_t read_key(void);
extern void scroll_main_zone(void);
extern void lobby_cursor(uint8_t row) __z88dk_fastcall;
extern uint8_t ui_menu_visible, ui_menu_focus, ui_menu_item;
extern void taboption_init(void);
extern void taboption_key(uint8_t key) __z88dk_fastcall;
extern void taboption_hide(void);
extern void taboption_cursor(uint8_t tab) __z88dk_fastcall;
extern char *sb_append(char *dst, const char *src, const char *limit) __z88dk_callee;
extern void print_status_left54_fast(const char *text) __z88dk_fastcall;
extern void draw_indicator(uint8_t attr) __z88dk_fastcall;
extern void inbox_draw(uint8_t visible) __z88dk_fastcall;

void ui_init(void);
void ui_key(uint8_t key) __z88dk_fastcall;
uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall;
void ui_tick(void);
void ui_notify(const char *message) __z88dk_fastcall;
void ui_clock_set(uint8_t hour, uint8_t minute, uint8_t second, uint8_t valid) __z88dk_callee;
#endif
