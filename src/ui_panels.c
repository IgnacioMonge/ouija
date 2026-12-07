/* Help, About, Friends and Blocked panels inside the chat pane (OVL_PANELS); GPL-2.0-only. */
#include "ui_internal.h"
#include "view.h"
#include "messages.h"
#include <string.h>
#include <stddef.h>

OUIJA_STATIC_ASSERT(panel_palette_size, sizeof(Palette) == 11u && offsetof(Palette, ink) == 0u);
#define S VIEW_APP
#define SAVED_ROWS 8

static void draw_help_line(uint8_t row, const char *text) __naked __z88dk_callee
{
    (void)row; (void)text;
    __asm
        pop de
        dec sp
        pop af
        pop hl
        push de
        push af
        push hl
        call clear_chat_row
        pop hl
        call _view_text
        call center_col
        ld c, a
        push bc
        push hl
        ld e, 6
        call pal_ink
        pop de
        pop bc
        ld h, c
        pop bc
        ld c, a
        push bc
        push af
        inc sp
        push de
        ld a, b
        add a, 5
        ld l, a
        push hl
        call _ikkle_draw
        pop bc
        ld a, b
        push af
        ld b, c
        ld e, 0
        ld c, 21
        call fca_row
        pop af
        ld b, 111
        jp ic_row
    center_col:
        push hl
        ld e, 0
    cc_len:
        ld a, (hl)
        or a
        jr z, cc_fit
        inc hl
        inc e
        ld a, e
        cp 41
        jr c, cc_len
    cc_fit:
        ld a, 41
        sub e
        srl a
        add a, 3
        pop hl
        ret
    card_empty:
        defb 0
    clear_chat_row:
        push af
        ld hl, card_empty
        push hl
        push af
        inc sp
        call _ui_chat_row
        pop af
        ret
    pal_ink:
        ld a, (_current_theme)
        dec a
        and 3
        ld d, a
        add a, a
        add a, a
        add a, a
        add a, d
        add a, d
        add a, d
        add a, e
        ld e, a
        ld d, 0
        ld hl, _v40_palettes
        add hl, de
        ld a, (hl)
        ret
    fca_row:
        add a, a
        add a, a
        add a, a
        ld l, a
        ld h, 0
        add hl, hl
        add hl, hl
        ld d, 0
        add hl, de
        ld de, 0x58A1
        add hl, de
        ld a, b
        ld b, c
    fca_lp:
        ld (hl), a
        inc hl
        djnz fca_lp
        ret
    ic_row:
        ld hl, _chat_cache
        or a
        jr z, ic_base
        ld de, 43
    ic_mul:
        add hl, de
        dec a
        jr nz, ic_mul
    ic_base:
        ld (hl), 0xFF
        ld d, h
        ld e, l
        inc de
        ld a, b
        ld bc, 40
        ldir
        or a
        ret z
        inc de
        ld (de), a
        ret
    __endasm;
}

/* draw_help_line clears the row first: redraw it only when its text or theme ink changed.
   It marks the row cache with kind 111; bytes 39..40 keep the text reference. */
static void help_line(uint8_t row, const char *text)
{
    char *cache = chat_cache[row];
    uint8_t ink = v40_palettes[(current_theme - 1u) & 3u].ink[6];
    if (cache[42] == 111 && *(const char **)(cache + 39) == text &&
        *(uint8_t *)(uintptr_t)(0x58A1u + (uint16_t)row * 32u) == ink) return;
    draw_help_line(row, text);
    *(const char **)(cache + 39) = text;
}
#define draw_help_line help_line

static void draw_card_rule(uint8_t row) __naked __z88dk_fastcall
{
    (void)row;
    __asm
        ld a, l
        call clear_chat_row
        push af
        add a, 5
        ld l, a
        and 7
        rrca
        rrca
        rrca
        or 2
        ld e, a
        ld a, l
        and 24
        or 0x44
        ld d, a
        ex de, hl
        ld b, 19
    dcr_lp:
        ld (hl), 0xFF
        inc hl
        djnz dcr_lp
        ld e, 5
        call pal_ink
        ld b, a
        pop af
        push af
        ld e, 1
        ld c, 19
        call fca_row
        pop af
        ld b, 0
        jp ic_row
    __endasm;
}

static void draw_about_lines(const uint8_t *spec) __naked __z88dk_fastcall
{
    (void)spec;
    __asm
    dal_next:
        ld a, (hl)
        cp 255
        ret z
        inc hl
        ld b, (hl)
        inc hl
        ld e, (hl)
        inc hl
        ld c, (hl)
        inc hl
        push hl
        push af
        push bc
        call pal_ink
        pop bc
        pop de
        ld e, a
        push de
        push bc
        ld l, c
        ld h, 0
        call _view_text
        pop bc
        ld a, b
        or a
        jr z, dal_noskip
        ld c, b
        ld b, 0
        add hl, bc
    dal_noskip:
        call center_col
        pop de
        push de
        ld c, a
        ld a, d
        add a, 5
        ld (_g_ps64_y), a
        ld a, e
        ld (_g_ps64_attr), a
        call pa_hl
        pop de
        push de
        ld a, d
        ld b, e
        ld e, 0
        ld c, 21
        call fca_row
        pop af
        ld b, 0
        call ic_row
        pop hl
        jr dal_next
    pa_hl:
        ld a, (hl)
        or a
        ret z
        inc hl
        push hl
        push bc
        call up_upper
        ld l, a
        ld a, c
        ld (_g_ps64_col), a
        call _print_str64_char
        pop bc
        pop hl
        inc c
        jr pa_hl
    up_upper:
        cp 97
        ret c
        cp 123
        ret nc
        sub 32
        ret
    __endasm;
}

static void draw_saved(void)
{
    uint8_t i, row = 1, seen = 0, skip = 0;
    const char *id, *name;
    char line[44];
    ui_chat_row(0, MSG_IF(S->saved_list == 1, SAVED_FRIENDS, SAVED_BLOCKED));
    /* Eight rows show the entries around the selected one: skip those above it past seven. */
    for (i = 0; i < S->saved_index && i < SAVED_LIMIT; ++i) if (view_saved_entry(S->saved_list - 1, i)) ++seen;
    if (seen > SAVED_ROWS - 1) skip = seen - (SAVED_ROWS - 1);
    for (i = 0; i < SAVED_LIMIT && row <= SAVED_ROWS; ++i) {
        id = view_saved_entry(S->saved_list - 1, i);
        if (!id) continue;
        if (skip) { --skip; continue; }
        line[0] = line[1] = ' '; line[2] = i == S->saved_index ? '>' : ' '; line[3] = ' ';
        strcpy(line + 4, id);
        name = view_saved_name(id);
        if (name) { line[20] = ' '; strcpy(line + 21, name); }
        ui_chat_row(row++, line);
    }
    if (row == 1) ui_chat_row(row++, MSG_IF(view_saved_ready(S->saved_list - 1), SAVED_EMPTY, SAVED_UNAVAILABLE));
    while (row <= SAVED_ROWS) ui_chat_row(row++, "");
    ui_chat_row(9, "");
    draw_help_line(10, MSG_IF(S->saved_list == PANEL_FRIENDS, SAVED_KEYS_FRIENDS, SAVED_KEYS_BLOCKED));
    draw_help_line(11, MSG_IF(S->saved_list == PANEL_FRIENDS, SAVED_TAB_BLOCKED, SAVED_TAB_FRIENDS));
}

OUIJA_STATIC_ASSERT(help_contiguous, MESSAGE_HELP_6 == MESSAGE_HELP_1 + 5u);

static void draw_card(uint8_t about) __z88dk_fastcall
{
    static const uint8_t about_spec[] = {
        2, 2, 6, MESSAGE_WELCOME_TITLE + 1u,
        3, 2, 7, MESSAGE_ABOUT_APP + 1u,
        5, 4, 7, MESSAGE_WELCOME_COPYRIGHT + 1u,
        6, 2, 7, MESSAGE_ABOUT_LICENSE + 1u,
        7, 2, 5, MESSAGE_ABOUT_URL + 1u,
        255
    };
    uint8_t i;
    draw_card_rule(0);
    for (i = 0; i < 7; ++i)
        ui_chat_row(1 + i, (!about && i) ? (const char *)(uintptr_t)(MESSAGE_HELP_1 + i) : "");
    if (about) draw_about_lines(about_spec);
    draw_card_rule(8);
    ui_chat_row(9, "");
    ui_chat_row(10, "");
    draw_help_line(11, MSG_IF(about, PANEL_TAB_HELP, PANEL_TAB_ABOUT));
}

static void paint_row_attr(uint8_t row, uint8_t cell, uint8_t cells, uint8_t ink_idx)
{
    uint8_t a = v40_palettes[(current_theme - 1u) & 3u].ink[ink_idx];
    uint8_t *dst = (uint8_t *)(uintptr_t)(0x58A1u + (uint16_t)row * 32u + cell);
    while (cells--) *dst++ = a;
}

static void draw_cfg_row(uint8_t row, uint8_t focused, const char *label, const char *value, uint8_t value_at)
{
    char line[45];
    uint8_t pos = 5;
    line[0] = line[1] = line[2] = line[4] = ' ';
    line[3] = focused ? '>' : ' ';
    while (*label && pos < 43) line[pos++] = *label++;
    if (value) {
        while (pos < value_at) line[pos++] = ' ';
        while (*value && pos < 43) line[pos++] = *value++;
    }
    line[pos] = 0;
    ui_chat_row(row, line);
}

static void format_tz(char *out, int8_t tz) __z88dk_callee
{
    uint8_t abs_tz = tz < 0 ? (uint8_t)(-tz) : (uint8_t)tz;
    out[0] = 'U'; out[1] = 'T'; out[2] = 'C';
    out[3] = tz < 0 ? '-' : '+';
    out[4] = '0';
    while (abs_tz >= 10u) { ++out[4]; abs_tz -= 10u; }
    out[5] = (char)('0' + abs_tz);
    out[6] = 0;
}

static void draw_save_row(uint8_t row, uint8_t focused) __z88dk_callee
{
    if (S->cfg_dirty) {
        draw_cfg_row(row, focused, "SAVE", 0, 5);
        paint_row_attr(row, 2, 2, 4);
    } else ui_chat_row(row, "");
}

static void draw_settings(void)
{
    static const char *const labels[4] = {"TIMEZONE", "THEME", "STARTUP", "FILTER"};
    static const char *const themes[4] = {"SPCTNX", "TERMNL", "COMNDR", "ALTOX"};
    static const char *const startups[4] = {"ONLINE", "AWAY", "BUSY", "OFFLINE"};
    static const char *const filters[2] = {"ALL", "FAVS ONLY"};
    char tz_buf[7];
    uint8_t i;
    format_tz(tz_buf, S->cfg_tz);
    for (i = 0; i < 4; ++i) {
        const char *val = i == 0 ? (const char *)tz_buf :
            i == 1 ? themes[(S->cfg_theme - 1u) & 3u] :
            i == 2 ? startups[S->cfg_startup & 3u] :
            filters[S->cfg_filter & 1u];
        draw_cfg_row(i, S->saved_index == i, labels[i], val, 15);
        paint_row_attr(i, 2, 4, 5);
    }
    ui_chat_row(4, "");
    draw_save_row(5, S->saved_index == 4);
    ui_chat_row(6, "");
    draw_cfg_row(7, 0, "SERVICE", view_service(), 15);
    paint_row_attr(7, 2, 4, 5);
    draw_cfg_row(8, 0, "NAME", view_name(), 15);
    paint_row_attr(8, 2, 4, 5);
    ui_chat_row(9, "");
    draw_help_line(10, MSG(SETTINGS_KEYS));
    draw_help_line(11, MSG(SETTINGS_TAB));
}

static void draw_sounds(void)
{
    static const char *const labels[5] = {
        "SOUNDS", "CONNECT / DISCNT", "CHAT REQUESTS", "FAVOURITE ONLINE", "NEW MESSAGES"
    };
    uint8_t mask = view_sound_mask(), master = mask & 1u, i, r;
    for (i = 0; i < 5; ++i) {
        uint8_t on = (mask & (uint8_t)(1u << i)) != 0;
        draw_cfg_row(i, S->saved_index == i, labels[i],
                     !i || master ? (on ? "ON" : "OFF") : (on ? "(ON)" : "(OFF)"), 23);
        paint_row_attr(i, 2, 8, 5);
    }
    ui_chat_row(5, "");
    draw_save_row(6, S->saved_index == 5);
    for (r = 7; r < 10; ++r) ui_chat_row(r, "");
    draw_help_line(10, MSG(SOUNDS_KEYS));
    draw_help_line(11, MSG(SOUNDS_TAB));
}

void ui_draw_panel(void)
{
    if (S->saved_list == PANEL_SETTINGS) draw_settings();
    else if (S->saved_list == PANEL_SOUNDS) draw_sounds();
    else if (S->saved_list >= PANEL_HELP) draw_card(S->saved_list == PANEL_ABOUT);
    else draw_saved();
}
