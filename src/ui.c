/* OuijaZX shared-screen UI, adapted from SpecTalkZX and the approved TAP study.
 * Copyright (C) 2026 M. Ignacio Monge Garcia; GPL-2.0-only.
 * Portions derived from BitchZX. See THIRD_PARTY.md and LICENSE. */
#include "ui.h"
#include "app.h"
#include "history.h"
#include <string.h>
#include <arch/zx.h>

#if MAX_CONTACTS > LOBBY_ROWS
#error "the lobby draws one page; add pagination before raising MAX_CONTACTS"
#endif
#define NOTICE_COLS 42 /* row 20 columns 22..63: the free line under the chat */

uint8_t current_theme = 1, theme_attrs[20];
uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
static char chat_cache[CHAT_ROWS][CHAT_WIDTH + 2], input_cache[TEXT_MAX];
static char name_cache[12], footer_cache[54], clock_cache[7], prompt_cache[2];
static struct { char name[13]; uint8_t attr, state, envelope; } lobby_cache[MAX_CONTACTS];
static uint8_t cached_count, cached_peer_state, cached_favorite, cached_scroll, cached_led;
static uint8_t blink_ticks, blink_on;
static char notif_buf[64];
static uint8_t notif_slide_len, notif_slide_pos;
static uint16_t notif_timeout;
static uint8_t ask_on;
static const char ask_text[] = "Accept chat request? Y/N";
static const uint8_t disc[] = {0,60,126,126,126,126,60,0};
static const uint8_t away[] = {0,60,78,78,78,78,60,0};
static const uint8_t offline[] = {0,60,66,66,66,66,60,0};
static const uint8_t envelope[] = {0,126,66,102,90,66,126,0};
static const char history_missing[] = "  History unavailable";
const char ui_menu_tabs[] = "CHAT \0STATE\0NET  \0THEME\0";
const char ui_menu_labels[] = "CHAT NEW  FAV  CLEARLIVE FORGTBLOCK"
                              "STATEAVAILAWAY BUSY "
                              "NET  CONN DISC UNBLK"
                              "THEMEONE  TWO  THREEHIGH ";

static uint8_t *bitmap(uint8_t row, uint8_t cell)
{
    return (uint8_t *)(0x4000u + ((uint16_t)(row & 24u) << 8) +
                       ((uint16_t)(row & 7u) << 5) + cell);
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

/* One pixel right along n bytes of a scanline; the last byte's bit 0 must be blank. */
static void nudge(uint8_t *p, uint8_t n)
{
    uint8_t b, carry = 0;
    while (n--) { b = *p; *p++ = (uint8_t)((b >> 1) | carry); carry = (uint8_t)(b << 7); }
}

/* Moves n row-3 cells one scanline down, and one pixel right if asked. Callers redraw
   each cell whole or leave its other nibble blank, so nothing moves twice. */
static void lower(uint8_t first, uint8_t n, uint8_t right)
{
    uint8_t scan, *p;
    for (scan = 7; scan; --scan) {
        p = bitmap(3, first) + ((uint16_t)scan << 8);
        memcpy(p, p - 256, n);
        if (right) nudge(p, n);
    }
    memset(bitmap(3, first), 0, n);
}

/* Row-3 headers in the 64-column font, one scanline below the other text. */
static void header(uint8_t col, const char *s, uint8_t attr, uint8_t right)
{
    g_ps64_y = 3; g_ps64_col = col; g_ps64_attr = attr;
    while (*s) { print_str64_char(*s++); ++g_ps64_col; }
    lower(col >> 1, (uint8_t)(((g_ps64_col + 1) >> 1) - (col >> 1)), right);
}

/* Status bar: black ink unless the theme paper is black (theme 4). */
static uint8_t bar_attr(void)
{
    uint8_t attr = theme_attrs[1];
    return (attr & 56) ? attr & 0xF8 : attr;
}

static void icon(uint8_t row, uint8_t cell, const uint8_t *shape, uint8_t attr)
{
    uint8_t scan, *p = bitmap(row, cell);
    for (scan = 0; scan < 8; ++scan, p += 256) *p = shape ? shape[scan] : 0;
    *(uint8_t *)(0x5800u + (uint16_t)row * 32u + cell) = attr;
}

static uint8_t colour(uint8_t state, uint8_t paper)
{
    static const uint8_t ink[] = {4,6,2,7,0};
    if (state >= 4 || current_theme == 4) return paper;
    if (current_theme == 2) return (paper & 56u) ? paper : (paper | 64u);
    if ((paper & 56u) >= 16u)
        return (paper & 0xF8u) | (state == 2 ? 2u : state == 0 ? 4u : (paper & 7u));
    return (paper & 56u) ? ((paper & 0xF8u) | ink[state]) : (64u | ink[state]);
}

static void status_icon(uint8_t row, uint8_t cell, uint8_t state, uint8_t paper)
{
    icon(row, cell, state == 4 ? 0 : state == 3 ? offline : state == 1 ? away : disc, colour(state, paper));
}

static uint8_t top_attr(void)
{
    uint8_t attr = theme_attrs[1];
    /* White paper and black ink for tabs, notices and the menu cursor; theme 4 keeps white ink. */
    if ((attr & 7) != 7) attr = (attr & 0xC0) | 56;
    return attr;
}

/* SpecTalkZX banner_render_ovl, resident here: no overlay/RX ownership. */
static void draw_banner(void)
{
    const uint8_t *t = theme_raw + (current_theme - 1) * 25;
    uint8_t attr = theme_attrs[0], paper = (attr >> 3) & 7, scan;
    if (current_theme == 4) {
        clear_line(0, attr); clear_line(1, attr);
        draw_alto_stripes();
        print_big_str(0, (64 - 7) / 2, "OUI-JA!", attr);
    } else {
        clear_line(0, attr | 64); clear_line(1, attr & 191);
        print_big_str(0, 0, "OUI-JA! - ", attr);
        print_big_str(0, 10, "SPECTRANEXT MESSENGER", attr);
        /* One pixel in from the screen edge; the text ends in cell 15, whose right half is blank. */
        for (scan = 0; scan < 16; ++scan) nudge(bitmap(scan >> 3, 0) + ((uint16_t)(scan & 7) << 8), 16);
        if (t[21] != 0x40) draw_badge();
        else print_big_str(0, paper ? 58 : 61, paper ? "_ [] X" : "<<<", attr);
    }
}

static void draw_tabs(void)
{
    char label[6];
    uint8_t group, attr = top_attr();
    clear_line(2, attr);
    for (group = 0; group < 4; ++group) {
        memcpy(label, ui_menu_tabs + group * 6, 5); label[5] = 0;
        if (ui_menu_visible && group == ui_menu_focus)
            memcpy(label, ui_menu_labels + ui_menu_item * 5, 5);
        ikkle_draw(2, group * 6, label, attr);
    }
    if (ui_menu_visible) taboption_cursor(ui_menu_focus);
    /* SpecTalkZX switcher_close: keep the hairline outside the Ikkle glyphs. */
    memset((void *)0x4040, (attr & 7) == 7 ? 255 : 0, 32);
}

/* SpecTalkZX/NetChessZX notice line: row 20 under the chat; row 2 belongs to the menu. */
static void draw_notice(void)
{
    uint8_t scan, *p = bitmap(20, 11);
    for (scan = 0; scan < 8; ++scan, p += 256) memset(p, 0, 21);
    memset((void *)(0x5800u + 20 * 32 + 11), theme_attrs[5], 21);
    if (ask_on) ikkle_draw(20, 64 - (sizeof ask_text - 1), ask_text, theme_attrs[3]);
    else if (notif_timeout && notif_slide_pos)
        ikkle_draw(20, 64 - notif_slide_pos, notif_buf + notif_slide_len - notif_slide_pos, theme_attrs[3]);
}

/* The selected contact's pending request keeps its question on the notice line. */
void ui_ask(uint8_t on) __z88dk_fastcall
{
    if (ask_on != on) { ask_on = on; draw_notice(); }
}

void spectrum_render_menu(uint8_t mark) __z88dk_fastcall
{
    if (mark & 0x80u) {
        taboption_cursor((mark >> 3) & 7u);
        taboption_cursor(mark & 7u);
        return;
    }
    draw_tabs();
}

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
    uint8_t name_attr = (theme_attrs[5] & 56u) ? theme_attrs[5] : (theme_attrs[5] | 64u);
    char aligned[13];
    uint8_t len = c ? (uint8_t)strlen(c->name) : 0;
    if (len > 12) len = 12;
    memset(aligned, ' ', 12); aligned[12] = 0;
    if (len) memcpy(aligned + (12 - len), c->name, len);
    if (state != cached_peer_state) {
        status_icon(3, 31, state, theme_attrs[5]);
        lower(31, 1, 0); /* level with the peer name */
        cached_peer_state = state;
    }
    if (memcmp(name_cache, aligned, 12) != 0) {
        memcpy(name_cache, aligned, 12);
        header(50, aligned, name_attr, 0);
    }
    if (fav != cached_favorite) {
        ikkle_draw(3, 22, fav ? "*" : " ", theme_attrs[3]);
        cached_favorite = fav;
    }
    if (scroll != cached_scroll) {
        ikkle_draw(3, 24, scroll ? "^" : " ", theme_attrs[12]);
        cached_scroll = scroll;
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
    changed_text(21, 0, line, 54, bar_attr(), footer_cache);
    if (clock_valid) {
        clock[1] = '0' + clock_hour / 10; clock[2] = '0' + clock_hour % 10;
        clock[4] = '0' + clock_minute / 10; clock[5] = '0' + clock_minute % 10;
    }
    changed_text(21, 55, clock, 7, bar_attr(), clock_cache);
    if (state != cached_led) {
        status_icon(21, 31, state, theme_attrs[1]);
        cached_led = state;
    }
}

/* Blinking envelope: 1 = unread (yellow), 2 = pairing request (red), 0 = hidden. */
static uint8_t envelope_kind(uint8_t slot)
{
    if (!blink_on) return 0;
    return trust[slot] == TRUST_REQUEST ? 2 : contacts[slot].unread != 0;
}

static void draw_envelope(uint8_t slot)
{
    uint8_t kind = envelope_kind(slot);
    if (kind != lobby_cache[slot].envelope) {
        uint8_t attr = lobby_cache[slot].attr;
        icon(5 + slot, 8, kind ? envelope : 0, kind ? colour(kind, attr) : attr);
        lobby_cache[slot].envelope = kind;
    }
}

static void draw_lobby(void)
{
    uint8_t i, row, total = 0;
    uint8_t state, attr;
    char count[] = "(0/8)";
    Contact *c;
    for (i = 0; i < MAX_CONTACTS; ++i) {
        c = &contacts[i]; if (c->id) ++total;
        row = 5 + i;
        attr = c->id && i == selected ? theme_attrs[1] : theme_attrs[5];
        state = c->id ? (c->online ? c->state : 3) : 4;
        if (lobby_cache[i].attr != attr) {
            uint8_t *a = (uint8_t *)(0x5800u + (uint16_t)row * 32u);
            memset(a, attr, 9); a[0] = colour(state, attr);
            if (envelope_kind(i)) a[8] = colour(envelope_kind(i), attr);
            lobby_cache[i].attr = attr;
        }
        if (lobby_cache[i].state != state) {
            status_icon(row, 0, state, attr); lobby_cache[i].state = state;
        }
        changed_text(row, 3, c->id ? c->name : "", 13, attr, lobby_cache[i].name);
        draw_envelope(i);
    }
    if (total != cached_count) {
        count[1] = '0' + total;
        header(12, count, theme_attrs[3], 1);
        cached_count = total;
    }
}

static void draw_chat_row(uint8_t index, const char *line)
{
    char mark[] = "  ";
    uint8_t attr = theme_attrs[5], ink = 4;
    uint8_t *cell = (uint8_t *)(0x5800u + (uint16_t)(5 + index) * 32u + 11);
    if (line[0] == '>') { mark[0] = '>'; ink = 5; }
    else if (line[0] == '?' || line[0] == '!' || line[0] == '+') {
        mark[0] = '<';
        if (line[0] == '!') { mark[1] = '!'; ink = 2; }
        else if (line[0] == '?') ink = 6;
    }
    if (mark[0] != ' ' && current_theme != 4)
        attr = ((attr & 56u) ? (attr & 0xF8u) : 64u) | (current_theme == 2 ? 4u : ink);
    changed_text(5 + index, 22, mark, 2, attr, chat_cache[index]);
    /* Pending and confirmed rows share the "< " glyphs; only the colour differs. */
    if (*cell != attr) *cell = attr;
    if (!line[0] || line[1])
        changed_text(5 + index, 24, *line ? line + 2 : "", CHAT_WIDTH, theme_attrs[5], chat_cache[index] + 2);
}

static void draw_chat(void)
{
    Contact *c = view < MAX_CONTACTS ? &contacts[view] : 0;
    uint8_t count = c && c->scroll <= c->history_count ? c->history_count - c->scroll : 0;
    uint8_t start = count > CHAT_ROWS ? count - CHAT_ROWS : 0, i, r;
    const char *line;
    char dirty[2];
    dirty[0] = dirty_mark; dirty[1] = 0;
    for (i = 0; i < CHAT_ROWS; ++i) {
        if (start + i < count) {
            r = (c->history_head + start + i) % HISTORY_ROWS;
            if (dirty_row < HISTORY_ROWS) {
                if (r == dirty_row) draw_chat_row(i, dirty);
                continue;
            }
            line = history_read((uint16_t)view * HISTORY_ROWS + r);
        } else if (dirty_row < HISTORY_ROWS) continue;
        else line = "";
        draw_chat_row(i, line ? line : history_missing);
    }
}

static void draw_input(void)
{
    Contact *c = view < MAX_CONTACTS ? &contacts[view] : 0;
    uint8_t i, n = c ? c->draft_len : 0, cur = c ? draft_cursor[view] : 0;
    uint8_t pos, ch, prev;
    if (cur > n) cur = n;
    changed_text(22, 0, c ? "> " : "", 2, theme_attrs[6], prompt_cache);
    for (i = 0; i < TEXT_MAX; ++i) {
        ch = i < n ? (uint8_t)c->draft[i] : (c && i == cur ? '_' : ' ');
        if (c && i == cur && i < n) ch |= 0x80u;
        prev = (uint8_t)input_cache[i];
        if (prev != ch) {
            pos = i + 2;
            g_ps64_y = 22 + (pos >> 6); g_ps64_col = pos & 63; g_ps64_attr = theme_attrs[7];
            if ((prev & 0x7Fu) != (ch & 0x7Fu)) print_str64_char(ch & 0x7Fu);
            if ((ch & 0x80u) || (prev & 0x7Fu) == (ch & 0x7Fu)) {
                uint8_t *p7 = bitmap(g_ps64_y, g_ps64_col >> 1) + 0x700u;
                uint8_t mask = (g_ps64_col & 1) ? 0x0Eu : 0xE0u;
                if (ch & 0x80u) *p7 |= mask;
                else *p7 &= ~mask;
            }
            input_cache[i] = (char)ch;
        }
    }
}

void ui_render(uint8_t flags) __z88dk_fastcall
{
    uint8_t row, scan, div_attr;
    if (flags & UI_ALL) {
        memset(chat_cache, 0, sizeof(chat_cache)); memset(input_cache, 0, sizeof(input_cache));
        memset(name_cache, 0, sizeof(name_cache)); memset(footer_cache, 0, sizeof(footer_cache));
        memset(clock_cache, 0, sizeof(clock_cache)); memset(prompt_cache, 0, sizeof(prompt_cache));
        memset(lobby_cache, 255, sizeof(lobby_cache));
        cached_count = cached_peer_state = cached_favorite = cached_scroll = cached_led = 255;
        clear_zone(3, 18, theme_attrs[5]);
        clear_line(21, bar_attr());
        clear_zone(22, 2, theme_attrs[7]);
        header(0, "CONTACTS", theme_attrs[3], 1);
        div_attr = current_theme == 4 ? theme_attrs[5] : theme_attrs[14];
        memset((void *)0x4180, 255, 9);
        *(uint8_t *)0x418Au = 0x7Fu;
        memset((void *)0x418Bu, 255, 21);
        memset((void *)0x5880, div_attr, 32);
        for (row = 3; row < 21; ++row) {
            uint8_t *p = bitmap(row, 9);
            for (scan = 0; scan < 8; ++scan, p += 256)
                *p = (row == 3 && scan < 2) || (row == 20 && scan > 5) ? 0 : 8;
            *(uint8_t *)(0x5800u + (uint16_t)row * 32u + 9) = div_attr;
        }
        draw_banner(); draw_tabs(); draw_notice(); flags |= UI_LOBBY | UI_CHAT | UI_INPUT | UI_STATUS;
    }
    if (flags & UI_LOBBY) draw_lobby();
    if (flags & (UI_LOBBY | UI_CHAT | UI_STATUS)) draw_context();
    if (flags & UI_CHAT) draw_chat();
    if (flags & UI_INPUT) draw_input();
    if (flags & UI_STATUS) draw_status();
}

void ui_chat_append(const char *line) __z88dk_fastcall
{
    Contact *c = &contacts[view];
    if (c->history_count > CHAT_ROWS) {
        scroll_main_zone();
        memmove(chat_cache, chat_cache[1], (CHAT_ROWS - 1) * (CHAT_WIDTH + 2));
        memset(chat_cache[CHAT_ROWS - 1], ' ', CHAT_WIDTH + 2);
    }
    draw_chat_row(c->history_count < CHAT_ROWS ? c->history_count - 1 : CHAT_ROWS - 1,
                  line);
}

void ui_init(void)
{
    current_theme = 1; blink_ticks = 0; blink_on = 1;
    notif_timeout = notif_slide_len = notif_slide_pos = ask_on = 0; notif_buf[0] = 0;
    memcpy(theme_attrs, theme_raw, 20); taboption_init(); ui_reset_cache(); zx_border(theme_attrs[19]);
}

/* SpecTalkZX notification queue. */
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
        for (i = 0; i < MAX_CONTACTS; ++i) draw_envelope(i);
    }
    if (!notif_timeout) return;
    if (notif_slide_pos < notif_slide_len && notif_slide_pos < NOTICE_COLS) {
        notif_slide_pos += 6;
        if (notif_slide_pos > notif_slide_len) notif_slide_pos = notif_slide_len;
        if (notif_slide_pos > NOTICE_COLS) notif_slide_pos = NOTICE_COLS;
        draw_notice();
    }
    if (!--notif_timeout) { notif_buf[0] = 0; draw_notice(); }
}

void ui_key(uint8_t key) __z88dk_fastcall
{
    if (key >= '1' && key <= '4' && current_theme != key - '0') {
        current_theme = key - '0'; memcpy(theme_attrs, theme_raw + (current_theme - 1) * 25, 20);
        zx_border(theme_attrs[19]); ui_render(UI_ALL);
    }
}
