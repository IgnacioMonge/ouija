/* OuijaZX shared-screen UI, adapted from SpecTalkZX and the approved TAP study.
 * Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only.
 * Portions derived from BitchZX. See THIRD_PARTY.md and LICENSE. */
#include "ui.h"
#include "app.h"
#include "history.h"
#include <string.h>
#include <arch/zx.h>

#define INPUT_ATTR 15 /* White ink, dark blue paper, no BRIGHT or FLASH. */
uint8_t current_theme = 1, theme_attrs[20];
uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
static char chat_cache[CHAT_ROWS][CHAT_WIDTH + 2], input_cache[TEXT_MAX];
static char name_cache[12], footer_cache[54], clock_cache[7], prompt_cache[2];
static struct { char name[13]; uint8_t attr, state, envelope; } lobby_cache[MAX_CONTACTS];
static uint8_t lobby_offset, cached_count, cached_peer_state, cached_favorite, cached_scroll, cached_led;
static uint8_t blink_ticks, blink_on;
static uint8_t clock_hour, clock_minute, clock_valid;
static char notif_buf[64];
static uint8_t notif_slide_len, notif_slide_pos;
static uint16_t notif_timeout;
static const uint8_t disc[] = {0,60,126,126,126,126,60,0};
static const uint8_t away[] = {0,60,78,78,78,78,60,0};
static const uint8_t offline[] = {0,60,66,66,66,66,60,0};
static const uint8_t envelope[] = {0,126,66,102,90,66,126,0};
static const uint8_t people[] = {36,90,36,0,126,126,126,0};
static const uint8_t arrow_up[] = {0,24,60,126,24,24,24,0};
static const uint8_t arrow_down[] = {0,24,24,24,126,60,24,0};
const char ui_menu_tabs[] = "CHAT \0YO   \0TEMA \0";
const char ui_menu_labels[] = "CHAT ANTERSIGUEVIVO ARRIBABAJO"
                              "YO   ESTADFAVORCONEC"
                              "TEMA UNO  DOS  TRES ALTO ";

static uint8_t *bitmap(uint8_t row, uint8_t cell)
{
    return (uint8_t *)(0x4000u + ((uint16_t)(row & 24u) << 8) +
                       ((uint16_t)(row & 7u) << 5) + cell);
}

static void rect(uint8_t row, uint8_t cell, uint8_t width, uint8_t height, uint8_t attr)
{
    uint8_t scan;
    while (height--) {
        uint8_t *p = bitmap(row, cell);
        for (scan = 0; scan < 8; ++scan, p += 256) memset(p, 0, width);
        memset((void *)(0x5800u + (uint16_t)row * 32u + cell), attr, width);
        ++row;
    }
}

static void text(uint8_t row, uint8_t col, const char *s, uint8_t attr)
{
    g_ps64_y = row; g_ps64_col = col; g_ps64_attr = attr;
    while (*s && g_ps64_col < 64) { print_str64_char(*s++); ++g_ps64_col; }
}

static void changed_text(uint8_t row, uint8_t col, const char *s, uint8_t width,
                         uint8_t attr, char *cache)
{
    char c;
    g_ps64_y = row; g_ps64_col = col; g_ps64_attr = attr;
    while (width--) {
        c = *s ? *s++ : ' ';
        if (*cache != c) { print_str64_char(c); *cache = c; }
        ++cache; ++g_ps64_col;
    }
}

static void icon(uint8_t row, uint8_t cell, const uint8_t *shape, uint8_t attr)
{
    uint8_t scan, *p = bitmap(row, cell);
    for (scan = 0; scan < 8; ++scan, p += 256) *p = shape ? shape[scan] : 0;
    *(uint8_t *)(0x5800u + (uint16_t)row * 32u + cell) = attr;
}

static uint8_t colour(uint8_t state, uint8_t paper)
{
    static const uint8_t ink[] = {4,6,2,7,7};
    return (paper & 56u) | 64u | ink[state];
}

static void status_icon(uint8_t row, uint8_t cell, uint8_t state, uint8_t paper)
{
    icon(row, cell, state == 4 ? 0 : state == 3 ? offline : state == 1 ? away : disc, colour(state, paper));
}

/* SpecTalkZX banner_render_ovl, resident here: no overlay/RX ownership. */
static void draw_banner(void)
{
    const uint8_t *t = theme_raw + (current_theme - 1) * 25;
    uint8_t attr = theme_attrs[0], paper = (attr >> 3) & 7, i;
    if (current_theme == 4) {
        clear_line(0, attr); clear_line(1, attr);
        draw_alto_stripes();
        print_big_str(0, (64 - 7) / 2, "OUIJAZX", attr);
    } else {
        clear_line(0, attr | 64); clear_line(1, attr & 191);
        print_big_str(0, 0, "OUIJAZX - ", attr);
        print_big_str(0, 10, "SPECTRANEXT MESSENGER", attr);
        if (t[21] != 0x40) {
            uint8_t *attrs = (uint8_t *)0x581C;
            *(attrs - 1) = 64 | (paper << 3) | paper;
            for (i = 0; i < 4; ++i) attrs[i] = attrs[31 + i] = (t[21 + i] & 127) | 64;
            attrs[35] = 64 | ((t[24] & 7) << 3) | ((t[20] >> 3) & 7);
            draw_badge_dither(5);
        } else print_big_str(0, paper ? 58 : 61, paper ? "_ [] X" : "<<<", attr);
    }
}

static void draw_tabs(void)
{
    char label[6];
    uint8_t group, attr = ui_menu_visible ? theme_attrs[1] : 7;
    if ((attr & 7) != 7 && (attr & 56) != 56) attr = (attr & 0xC7) | 56;
    clear_line(2, attr);
    if (ui_menu_visible) {
        for (group = 0; group < 3; ++group) {
            memcpy(label, ui_menu_tabs + group * 6, 5); label[5] = 0;
            if (group == ui_menu_focus) memcpy(label, ui_menu_labels + ui_menu_item * 5, 5);
            ikkle_draw(2, 1 + group * 6, label, attr);
        }
        taboption_cursor(ui_menu_focus);
    } else if (notif_timeout && notif_slide_pos) {
        ikkle_draw(2, 64 - notif_slide_pos, notif_buf + notif_slide_len - notif_slide_pos, attr);
    }
    /* SpecTalkZX switcher_close: keep the hairline outside the Ikkle glyphs. */
    memset((void *)0x4040, (attr & 7) == 7 ? 255 : 0, 32);
}

void spectrum_render_menu(uint8_t mark) __z88dk_fastcall { (void)mark; draw_tabs(); }

uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall
{
    if (key == 7) { taboption_key(0x90); return 1; }
    if (!ui_menu_visible) return 0;
    if (key == 3 || key == 27) taboption_hide();
    else {
        if (key == 11 || key == '7') key = 0x81;
        else if (key == 10 || key == '6') key = 0x82;
        else if (key == 8 || key == '5') key = 0x83;
        else if (key == 9 || key == '8') key = 0x84;
        taboption_key(key);
    }
    return 1;
}

static void draw_context(void)
{
    Contact *c = view < MAX_CONTACTS ? &contacts[view] : 0;
    uint8_t state = c ? (c->online ? c->state : 3) : 4;
    uint8_t fav = c && c->favorite, scroll = c && c->scroll;
    if (state != cached_peer_state) {
        status_icon(3, 11, state, theme_attrs[1]); cached_peer_state = state;
    }
    changed_text(3, 24, c ? c->name : "", 12, theme_attrs[1], name_cache);
    if (fav != cached_favorite) {
        text(3, 60, fav ? "*" : " ", theme_attrs[1]); cached_favorite = fav;
    }
    if (scroll != cached_scroll) {
        text(3, 62, scroll ? "^" : " ", theme_attrs[1]); cached_scroll = scroll;
    }
}

static void draw_status(void)
{
    char line[55], clock[] = "[--:--]", users[] = " [0 ON]";
    char *p = line;
    uint8_t i, online = 0, state = connected ? local_state : 3;
    for (i = 0; i < MAX_CONTACTS; ++i) if (contacts[i].id && contacts[i].online) ++online;
    *p++ = '['; p = sb_append(p, self_name, line + 13);
    *p++ = ']'; *p++ = ' '; *p++ = '['; *p++ = '@';
    p = sb_append(p, view < MAX_CONTACTS ? contacts[view].name : "--", line + 31);
    *p++ = ']'; users[2] = '0' + online;
    p = sb_append(p, connected ? users : " [OFF]", line + 54); *p = 0;
    changed_text(23, 0, line, 54, theme_attrs[1], footer_cache);
    if (clock_valid) {
        clock[1] = '0' + clock_hour / 10; clock[2] = '0' + clock_hour % 10;
        clock[4] = '0' + clock_minute / 10; clock[5] = '0' + clock_minute % 10;
    }
    changed_text(23, 55, clock, 7, theme_attrs[1], clock_cache);
    if (state != cached_led) { status_icon(23, 31, state, theme_attrs[1]); cached_led = state; }
}

void ui_clock_set(uint8_t hour, uint8_t minute, uint8_t second, uint8_t valid) __z88dk_callee
{
    if (!valid || hour > 23 || minute > 59 || second > 59) return;
    clock_hour = hour; clock_minute = minute; clock_valid = 1; draw_status();
}

static void draw_envelope(uint8_t slot)
{
    uint8_t visible = contacts[slot].unread && blink_on;
    if (visible != lobby_cache[slot].envelope) {
        icon(4 + slot - lobby_offset, 8, visible ? envelope : 0, colour(1, lobby_cache[slot].attr));
        lobby_cache[slot].envelope = visible;
    }
}

static void draw_lobby(void)
{
    uint8_t i, row, total = 0, offset = selected / LOBBY_ROWS * LOBBY_ROWS;
    uint8_t state, attr;
    char count[] = "00", page[] = "0/0";
    Contact *c;
    if (offset != lobby_offset) {
        lobby_offset = offset; memset(lobby_cache, 255, sizeof(lobby_cache));
        rect(4, 0, 9, LOBBY_ROWS + 1, theme_attrs[5]); cached_count = 255;
    }
    for (i = 0; i < MAX_CONTACTS; ++i) {
        c = &contacts[i]; if (c->id) ++total;
        if (i < offset || i >= offset + LOBBY_ROWS) continue;
        row = 4 + i - offset;
        attr = c->id && i == selected ? theme_attrs[1] : theme_attrs[5];
        state = c->id ? (c->online ? c->state : 3) : 4;
        if (lobby_cache[i].attr != attr) {
            uint8_t *a = (uint8_t *)(0x5800u + (uint16_t)row * 32u);
            memset(a, attr, 9); a[0] = colour(state, attr); a[8] = colour(1, attr);
            lobby_cache[i].attr = attr;
        }
        if (lobby_cache[i].state != state) {
            status_icon(row, 0, state, attr); lobby_cache[i].state = state;
        }
        changed_text(row, 3, c->id ? c->name : "", 13, attr, lobby_cache[i].name);
        draw_envelope(i);
    }
    if (total != cached_count) {
        count[0] = '0' + total / 10; count[1] = '0' + total % 10;
        text(3, 3, count, theme_attrs[1]); cached_count = total;
        rect(22, 0, 9, 1, theme_attrs[5]);
        if (offset + LOBBY_ROWS < total) icon(22, 0, arrow_down, theme_attrs[9]);
        if (offset) icon(22, 8, arrow_up, theme_attrs[9]);
        page[0] = '1' + offset / LOBBY_ROWS; page[2] = '0' + (total + LOBBY_ROWS - 1) / LOBBY_ROWS;
        if (total > LOBBY_ROWS) text(22, 7, page, theme_attrs[9]);
    }
}

static void draw_chat_row(uint8_t index, const char *line)
{
    char mark[] = "  ";
    uint8_t attr = theme_attrs[5], ink = 4;
    if (line[0] == '>') { mark[0] = '>'; ink = 5; }
    else if (line[0] == '?' || line[0] == '!' || line[0] == '+') {
        mark[0] = '<';
        if (line[0] != '+') { mark[1] = line[0]; ink = line[0] == '?' ? 6 : 2; }
    }
    if (mark[0] != ' ') attr = (attr & 56u) | 64u | ink;
    changed_text(4 + index, 22, mark, 2, attr, chat_cache[index]);
    changed_text(4 + index, 24, *line ? line + 2 : "", CHAT_WIDTH, theme_attrs[5], chat_cache[index] + 2);
}

static void draw_chat(void)
{
    Contact *c = view < MAX_CONTACTS ? &contacts[view] : 0;
    uint8_t count = c && c->scroll <= c->history_count ? c->history_count - c->scroll : 0;
    uint8_t start = count > CHAT_ROWS ? count - CHAT_ROWS : 0, i;
    const char *line;
    for (i = 0; i < CHAT_ROWS; ++i) {
        line = start + i < count ? history_read((uint16_t)view * HISTORY_ROWS +
                    (c->history_head + start + i) % HISTORY_ROWS) : "";
        draw_chat_row(i, line ? line : "  Historial no disponible");
    }
}

static void draw_input(void)
{
    Contact *c = view < MAX_CONTACTS ? &contacts[view] : 0;
    uint8_t i, n = c ? c->draft_len : 0;
    char ch;
    changed_text(20, 22, c ? "< " : "", 2, INPUT_ATTR, prompt_cache);
    for (i = 0; i < TEXT_MAX; ++i) {
        ch = i < n ? c->draft[i] : c && i == n ? '_' : ' ';
        if (input_cache[i] != ch) {
            g_ps64_y = 20 + i / CHAT_WIDTH; g_ps64_col = 24 + i % CHAT_WIDTH; g_ps64_attr = INPUT_ATTR;
            print_str64_char(ch); input_cache[i] = ch;
        }
    }
}

void ui_render(uint8_t flags) __z88dk_fastcall
{
    uint8_t row, scan;
    if (flags & UI_ALL) {
        memset(chat_cache, 0, sizeof(chat_cache)); memset(input_cache, 0, sizeof(input_cache));
        memset(name_cache, 0, sizeof(name_cache)); memset(footer_cache, 0, sizeof(footer_cache));
        memset(clock_cache, 0, sizeof(clock_cache)); memset(prompt_cache, 0, sizeof(prompt_cache));
        memset(lobby_cache, 255, sizeof(lobby_cache));
        cached_count = cached_peer_state = cached_favorite = cached_scroll = cached_led = 255;
        clear_zone(2, 22, theme_attrs[5]);
        clear_line(3, theme_attrs[1]); clear_line(23, theme_attrs[1]);
        icon(3, 0, people, theme_attrs[1]); rect(20, 10, 22, 3, INPUT_ATTR);
        for (row = 3; row < 23; ++row) {
            uint8_t *p = bitmap(row, 9);
            for (scan = 0; scan < 8; ++scan, p += 256) *p = 1;
        }
        draw_banner(); draw_tabs(); flags |= UI_LOBBY | UI_CHAT | UI_INPUT | UI_STATUS;
    }
    if (flags & UI_LOBBY) draw_lobby();
    if (flags & (UI_LOBBY | UI_CHAT | UI_STATUS)) draw_context();
    if (flags & UI_CHAT) draw_chat();
    if (flags & UI_INPUT) draw_input();
    if (flags & UI_STATUS) draw_status();
}

void ui_chat_append(void)
{
    Contact *c;
    const char *line;
    if (view >= MAX_CONTACTS) return;
    c = &contacts[view];
    if (c->scroll || !c->history_count) return;
    line = history_read((uint16_t)view * HISTORY_ROWS + (c->history_head + c->history_count - 1) % HISTORY_ROWS);
    if (c->history_count > CHAT_ROWS) {
        scroll_main_zone();
        memmove(chat_cache, chat_cache[1], (CHAT_ROWS - 1) * (CHAT_WIDTH + 2));
        memset(chat_cache[CHAT_ROWS - 1], ' ', CHAT_WIDTH + 2);
    }
    draw_chat_row(c->history_count < CHAT_ROWS ? c->history_count - 1 : CHAT_ROWS - 1,
                  line ? line : "  Historial no disponible");
}

void ui_init(void)
{
    current_theme = 1; lobby_offset = blink_ticks = 0; blink_on = 1;
    notif_timeout = notif_slide_len = notif_slide_pos = 0; notif_buf[0] = 0;
    clock_valid = 0;
    memcpy(theme_attrs, theme_raw, 20); taboption_init(); ui_reset_cache(); zx_border(theme_attrs[19]);
}

/* SpecTalkZX notification queue; the menu temporarily owns the shared row. */
void ui_notify(const char *message) __z88dk_fastcall
{
    char *d = notif_buf, *end = notif_buf + 62;
    if (notif_timeout && notif_buf[0]) {
        char *sep;
        if (!strcmp(notif_buf, message)) return;
        sep = strchr(notif_buf, 1);
        if (sep) { char *s = sep + 1; while (*s) *d++ = *s++; }
        else d += strlen(notif_buf);
        if (d + 3 < end) { *d++ = ' '; *d++ = '-'; *d++ = 1; }
    }
    while (*message && d < end) *d++ = *message++;
    *d = 0; notif_slide_len = strlen(notif_buf); notif_slide_pos = 0; notif_timeout = 250;
}

void ui_tick(void)
{
    uint8_t i;
    if (++blink_ticks == 25) {
        blink_ticks = 0; blink_on ^= 1;
        for (i = lobby_offset; i < MAX_CONTACTS && i < lobby_offset + LOBBY_ROWS; ++i) draw_envelope(i);
    }
    if (!notif_timeout || ui_menu_visible) return;
    if (notif_slide_pos < notif_slide_len) {
        notif_slide_pos += 6;
        if (notif_slide_pos > notif_slide_len) notif_slide_pos = notif_slide_len;
        draw_tabs();
    }
    if (!--notif_timeout) { notif_buf[0] = 0; draw_tabs(); }
}

void ui_key(uint8_t key) __z88dk_fastcall
{
    if (key >= '1' && key <= '4' && current_theme != key - '0') {
        current_theme = key - '0'; memcpy(theme_attrs, theme_raw + (current_theme - 1) * 25, 20);
        zx_border(theme_attrs[19]); ui_render(UI_ALL);
    }
}
