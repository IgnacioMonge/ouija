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
/* ui_render.asm: scroll_main_zone moves it. Each row: mark, text, then its first character,
   which sets the mark colour (a theme change recolours without reading the history). */
extern char chat_cache[CHAT_ROWS][CHAT_WIDTH + 3];
static char input_cache[TEXT_MAX];
/* Set by app_key just before ui_render(UI_INPUT), cleared by draw_input: the first changed
   position and, for a cursor move, one past the last. 0 means the whole line. */
uint8_t input_from, input_to;
static uint8_t input_end; /* one past the last drawn character or cursor; later ones are blank */
static char footer_cache[54], clock_cache[7];
/* Per lobby row; slot is the contact shown there (USERS > FAVS compacts the list). */
typedef struct { char name[11]; uint8_t attr, state, heart, envelope, slot; } LobbyRow;
static LobbyRow lobby_cache[MAX_CONTACTS];
/* Theme-coloured cells redrawn after a theme change, which sets these to 255: never a
   character or a state. */
static struct { char name[12], prompt[2]; uint8_t count, peer_state, scroll, led; } tc;
static uint8_t blink_ticks, blink_on;
static char notif_buf[NOTICE_COLS + 1];
static uint8_t notif_slide_len, notif_slide_pos;
static uint16_t notif_timeout;
static uint8_t ask_on;
static const char ask_text[] = "Accept chat request? Y/N";
static const uint8_t disc[] = {0,60,126,126,126,126,60,0};
static const uint8_t away[] = {0,60,78,78,78,78,60,0};
static const uint8_t offline[] = {0,60,66,66,66,66,60,0};
static const uint8_t barred[] = {0,60,70,74,82,98,60,0}; /* blocked: a slashed ring */
static const uint8_t *const shapes[] = {disc, away, disc, offline, 0, barred};
static const uint8_t envelope[] = {0,126,66,102,90,66,126,0};
static const uint8_t heart[] = {0,0,20,42,34,20,8,0}; /* favourite: the user's 5x5 outline */
static const char history_missing[] = "  History unavailable";
/* T-25: five 6-character tabs, as in NetChessZX; CONFIG and ABOUT act directly.
   Labels live in RAM: ui_menu_toggle() rewrites the binary options before each EDIT.
   Four-letter labels are centred with a space on each side. */
const char ui_menu_tabs[] = "STATUS\0USERS \0THEME \0CONFIG\0ABOUT \0";
char ui_menu_labels[] = "STATUSONLINE AWAY  BUSY "
                        "USERS ADDFAVBLOCK FORGETCLEAR  FAVS "
                        "THEME SPCTNXTERMNLCOMNDRALTOX ";

static uint8_t *bitmap(uint8_t row, uint8_t cell)
{
    return (uint8_t *)(0x4000u + ((uint16_t)(row & 24u) << 8) +
                       ((uint16_t)(row & 7u) << 5) + cell);
}

static void changed_text(uint8_t row, uint8_t col, const char *s, uint8_t width,
                         uint8_t attr, char *cache) __naked __z88dk_callee
{
    (void)row; (void)col; (void)s; (void)width; (void)attr; (void)cache;
    __asm
        pop hl
        pop bc
        ld a, c
        ld (_g_ps64_y), a
        ld c, b
        pop de
        ex (sp), hl
        ld a, h
        ld (_g_ps64_attr), a
        ld b, l
        pop hl
        ex (sp), hl
    ct_loop:
        ld a, (de)
        or a
        jr z, ct_pad
        inc de
        jr ct_cmp
    ct_pad:
        ld a, 0x20
    ct_cmp:
        cp (hl)
        jr z, ct_same
        ld (hl), a
        push bc
        push de
        push hl
        ld l, a
        ld a, c
        ld (_g_ps64_col), a
        call _print_str64_char
        pop hl
        pop de
        pop bc
    ct_same:
        inc hl
        inc c
        djnz ct_loop
        ret
    __endasm;
}

/* One pixel right along n bytes of a scanline; the last byte's bit 0 must be blank. */
static void nudge(uint8_t *p, uint8_t n)
{
    uint8_t b, carry = 0;
    while (n--) { b = *p; *p++ = (uint8_t)((b >> 1) | carry); carry = (uint8_t)(b << 7); }
}

/* Moves n row-3 cells one scanline down. Callers redraw each cell whole or leave its
   other nibble blank, so nothing moves twice. */
static void lower(uint8_t first, uint8_t n)
{
    uint8_t scan, *p;
    for (scan = 7; scan; --scan) {
        p = bitmap(3, first) + ((uint16_t)scan << 8);
        memcpy(p, p - 256, n);
    }
    memset(bitmap(3, first), 0, n);
}

/* The peer-name header in the 64-column font, one scanline below the other text. */
static void header(uint8_t col, const char *s, uint8_t attr)
{
    g_ps64_y = 3; g_ps64_col = col; g_ps64_attr = attr;
    while (*s) { print_str64_char(*s++); ++g_ps64_col; }
    lower(col >> 1, (uint8_t)(((g_ps64_col + 1) >> 1) - (col >> 1)));
}

/* Both headers, CONTACTS (n/8) and the peer name, in the theme's panel colour; BRIGHT on
   black paper. */
static uint8_t header_attr(void)
{
    uint8_t attr = theme_attrs[5];
    return (attr & 56u) ? attr : (attr | 64u);
}

/* Status bar and tabs: black ink unless the paper is black (theme 4). */
static uint8_t black_ink(uint8_t attr) __z88dk_fastcall
{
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

/* States 0..2 presence, 3 offline, 4 empty row, 5 blocked. */
static void status_icon(uint8_t row, uint8_t cell, uint8_t state, uint8_t paper)
{
    icon(row, cell, shapes[state], colour(state, paper));
}

/* SpecTalkZX switcher_render_ovl paper (STATUS, INPUT in theme 3); the menu cursor inverts it. */
static uint8_t top_attr(void)
{
    return black_ink(theme_attrs[current_theme == 3 ? 6 : 1]);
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

/* Row 2 colours: the tab attributes and the hairline above the tabs. */
static void tab_colours(void)
{
    uint8_t attr = top_attr();
    memset((void *)0x5840, attr, 32);
    /* SpecTalkZX switcher_close: the white line at y=16 (white paper, or white ink in theme 4,
       where ALTOX also keeps its black separator inside the banner, y=15). */
    memset((void *)0x4040, (attr & 7) == 7 ? 255 : 0, 32);
    if (current_theme == 4) memset((void *)0x4720, 255, 32);
}

static void draw_tab(uint8_t group) __z88dk_fastcall
{
    ikkle_draw(2, group * 8, ui_menu_tabs + group * 7, top_attr());
    tab_shift(group);
}

/* Boot only, with the menu closed; afterwards the menu redraws one tab at a time. */
static void draw_tabs(void)
{
    uint8_t group;
    clear_line(2, 0);
    for (group = 0; group < 5; ++group) draw_tab(group);
}

/* SpecTalkZX/NetChessZX notice line: row 20 under the chat; row 2 belongs to the menu. */
static void notice_text(void)
{
    const char *s = notif_buf + notif_slide_len - notif_slide_pos;
    uint8_t n = notif_timeout ? notif_slide_pos : 0;
    if (ask_on) { s = ask_text; n = sizeof ask_text - 1; }
    if (n) ikkle_draw(20, 64 - n, s, theme_attrs[3]);
}

static void draw_notice(void)
{
    uint8_t scan, *p = bitmap(20, 11);
    for (scan = 0; scan < 8; ++scan, p += 256) memset(p, 0, 21);
    memset((void *)(0x5800u + 20 * 32 + 11), theme_attrs[5], 21);
    notice_text();
}

/* The selected contact's pending request keeps its question on the notice line. */
void ui_ask(uint8_t on) __z88dk_fastcall
{
    /* Only Y, N and BREAK answer: an open menu closes now, also inside its own roll. */
    if (on) taboption_hide();
    if (ask_on != on) { ask_on = on; draw_notice(); }
}

/* Moves swap the cursor. Opening only adds it: the focused tab still shows its name.
   Closing removes it and puts the name back over the option the roll left there. */
void spectrum_render_menu(uint8_t mark) __z88dk_fastcall
{
    if (mark & 0x80u) {
        taboption_cursor((mark >> 3) & 7u);
        taboption_cursor(mark & 7u);
        return;
    }
    taboption_cursor(ui_menu_focus);
    if (!mark) draw_tab(ui_menu_focus);
}

uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall
{
    uint8_t on;
    if (key == 7) { /* binary labels follow the live state of the session and target */
        on = (connected && !local_state) | favorites_only << 3;
        if (selected < MAX_CONTACTS) {
            if (contact_at(selected)->favorite) on |= 2;
            if (trust[selected] == TRUST_BLOCKED) on |= 4;
        }
        ui_menu_toggle(on); taboption_key(0x90); return 1;
    }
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
    Contact *c = !saved_list && view < MAX_CONTACTS ? contact_at(view) : 0;
    const char *name = saved_list ? (saved_list == 1 ? "FRIENDS" : "BLOCKED") : c ? (const char *)c->name : "";
    uint8_t state = c ? (c->online ? c->state : 3) : 4;
    uint8_t scroll = c && c->scroll;
    uint8_t name_attr = header_attr();
    char aligned[13];
    uint8_t len = (uint8_t)strlen(name);
    if (len > 12) len = 12;
    memset(aligned, ' ', 12); aligned[12] = 0;
    if (len) memcpy(aligned + (12 - len), name, len);
    if (state != tc.peer_state) {
        status_icon(3, 31, state, theme_attrs[5]);
        lower(31, 1); /* level with the peer name */
        tc.peer_state = state;
    }
    if (memcmp(tc.name, aligned, 12) != 0) {
        memcpy(tc.name, aligned, 12);
        header(50, aligned, name_attr);
    }
    if (scroll != tc.scroll) {
        ikkle_draw(3, 24, scroll ? "^" : " ", theme_attrs[12]);
        tc.scroll = scroll;
    }
}

/* File scope, as lobby_count: as locals they cost a 73 B frame and 16 stores per call. */
static char status_line[55], status_clock[] = "[--:--]", status_users[] = " [0 ON]";

/* Two digits by subtraction, "--" above 99: an 8-bit / and % would link three library routines. */
static void two_digits(char *out, uint8_t value) __z88dk_callee
{
    char tens = '0';
    if (value > 99) { out[0] = out[1] = '-'; return; }
    while (value >= 10) { value -= 10; ++tens; }
    out[0] = tens; out[1] = '0' + value;
}

/* NetChessZX status bar: Ikkle-4 on scanlines 2..5. Pads s with spaces to width in place
   (s holds width + 1 bytes), which clear the old text; redraws the field only if it changed. */
static void changed_ikkle(uint8_t row, uint8_t col, char *s, uint8_t width,
                          uint8_t attr, char *cache) __naked __z88dk_callee
{
    (void)row; (void)col; (void)s; (void)width; (void)attr; (void)cache;
    __asm
        pop hl
        pop bc                  ; C = row, B = col
        pop de                  ; DE = s
        ex (sp), hl             ; L = width, H = attr
        ld a, h
        ld (_g_ps64_attr), a    ; scratch until the draw
        ld a, l
        pop hl
        ex (sp), hl             ; HL = cache
        push bc
        push de
        ld b, a
        ld c, 0                 ; changed cells
    ci_loop:
        ld a, (de)
        or a
        jr nz, ci_cmp
        inc de
        ld (de), a              ; the terminator moves one cell on
        dec de
        ld a, 0x20
        ld (de), a
    ci_cmp:
        cp (hl)
        jr z, ci_same
        ld (hl), a
        inc c
    ci_same:
        inc hl
        inc de
        djnz ci_loop
        pop de
        pop hl                  ; L = row, H = col
        ld a, c
        or a
        ret z
        ld a, (_g_ps64_attr)
        push af
        inc sp
        push de
        push hl
        call _ikkle_draw
        pop af
        pop af
        inc sp
        ret
    __endasm;
}

static void draw_status(void)
{
    char *p = status_line;
    uint8_t i, online = 0, state = connected ? local_state : 3, attr = black_ink(theme_attrs[1]);
    Contact *c;
    for (i = 0; i < MAX_CONTACTS; ++i) { c = contact_at(i); if (c->id && c->online) ++online; }
    *p++ = '['; p = sb_append(p, self_name, status_line + 13);
    *p++ = ']'; *p++ = ' '; *p++ = '['; *p++ = '@';
    p = sb_append(p, view < MAX_CONTACTS ? (const char *)contact_at(view)->name : "--", status_line + 31);
    *p++ = ']'; status_users[2] = '0' + online;
    p = sb_append(p, connected ? (const char *)status_users : " [OFF]", status_line + 54); *p = 0;
    changed_ikkle(21, 0, status_line, 54, attr, footer_cache);
    two_digits(status_clock + 1, clock_valid ? clock_hour : 255);
    two_digits(status_clock + 4, clock_valid ? clock_minute : 255);
    changed_ikkle(21, 55, status_clock, 7, attr, clock_cache);
    if (state != tc.led) {
        status_icon(21, 31, state, theme_attrs[1]);
        tc.led = state;
    }
}

/* Blinking envelope: 1 = unread (yellow), 2 = pairing request (red), 0 = hidden. */
static uint8_t envelope_kind(uint8_t slot) __z88dk_fastcall
{
    if (!blink_on || slot >= MAX_CONTACTS) return 0;
    return trust[slot] == TRUST_REQUEST ? 2 : contact_at(slot)->unread != 0;
}

/* Cell 7 (heart) or 8 (envelope) of a lobby row: kind 0 blank, 1 yellow, 2 red.
   A blank cell shows only paper, so its ink is irrelevant. */
static void draw_mark(uint8_t index, uint8_t cell, uint8_t kind)
{
    uint8_t *cached = &lobby_cache[index].heart + (cell - 7);
    if (kind != *cached) {
        *cached = kind;
        icon(5 + index, cell, !kind ? 0 : cell == 7 ? heart : envelope, colour(kind, lobby_cache[index].attr));
    }
}

static void draw_envelope(uint8_t index) __z88dk_fastcall
{
    draw_mark(index, 8, envelope_kind(lobby_cache[index].slot));
}

/* Lobby row index shows contact slot, or a blank row when slot is MAX_CONTACTS.
   Names keep 11 columns (3..13): cell 7 holds the favourite heart, cell 8 the envelope. */
static void draw_row(uint8_t index, uint8_t slot)
{
    Contact *c = slot < MAX_CONTACTS ? contact_at(slot) : 0;
    LobbyRow *lc = lobby_cache + index;
    uint8_t row = 5 + index, state, attr;
    if (lc->slot != slot) {
        memset(lc, 255, sizeof *lc);
        lc->slot = slot;
    }
    attr = c && slot == selected ? theme_attrs[1] : theme_attrs[5];
    state = !c ? 4 : trust[slot] == TRUST_BLOCKED ? 5 : c->online ? c->state : 3;
    if (lc->attr != attr) {
        /* Cells 0, 7 and 8 take their cached kinds (state, heart, envelope); a stale kind
           (255) maps to paper and its cell is redrawn below. */
        uint8_t *a = (uint8_t *)(0x5800u + (uint16_t)row * 32u), i;
        memset(a, attr, 9);
        for (i = 0; i < 3; ++i) a[i ? 6 + i : 0] = colour((&lc->state)[i], attr);
        lc->attr = attr;
    }
    if (lc->state != state) {
        status_icon(row, 0, state, attr); lc->state = state;
    } else if (!c) return;
    draw_mark(index, 7, c && c->favorite && !favorites_only ? 2 : 0); /* FAVS: no hearts */
    changed_text(row, 3, c ? (const char *)c->name : "", 11, attr, lc->name);
    draw_envelope(index);
}

/* File scope: SDCC fills initialised local statics from code_crt_init (extra code; zeros
   where the CRT is skipped, as in tools/test_ui.py). */
static char lobby_count[] = "(0/8)";

/* Listed contacts fill the rows in slot order; the rest of the rows stay blank. */
static void draw_lobby(void)
{
    uint8_t index, slot = 0, total = 0, hidden = 0;
    for (index = 0; index < MAX_CONTACTS; ++index) {
        while (slot < MAX_CONTACTS && !contact_listed(slot)) hidden += contact_at(slot++)->id != 0;
        draw_row(index, slot);
        if (slot < MAX_CONTACTS) { ++total; ++slot; }
    }
    /* USERS > FAVS: FAVOURITES (listed/contacts) replaces CONTACTS (listed/8). The walk
       visits every slot, so listed plus hidden is every contact. */
    lobby_count[1] = '0' + total;
    lobby_count[3] = '8';
    if (favorites_only) {
        hidden += total;
        lobby_count[3] = '0' + hidden;
        total |= ++hidden << 4;
    }
    if (total != tc.count) {
        tc.count = total;
        ikkle_draw(3 | IKKLE_LOW, 0, favorites_only ? "FAVOURITES" : "CONTACTS  ", header_attr());
        ikkle_draw(3 | IKKLE_LOW, 12, lobby_count, header_attr());
    }
}

/* Cell 11 colour of a chat row from its first character: > received, ? pending, + sent,
   ! failed; any other row keeps the panel colour. */
static uint8_t mark_attr(uint8_t kind) __z88dk_fastcall
{
    uint8_t attr = theme_attrs[5], ink;
    if (kind == '>') ink = 5;
    else if (kind == '?') ink = 6;
    else if (kind == '!') ink = 2;
    else if (kind == '+') ink = 4;
    else return attr;
    if (current_theme == 4) return attr;
    return ((attr & 56u) ? (attr & 0xF8u) : 64u) | (current_theme == 2 ? 4u : ink);
}

void ui_chat_row(uint8_t index, const char *line)
{
    char mark[] = "  ";
    uint8_t attr = mark_attr(line[0]);
    uint8_t *cell = (uint8_t *)(0x5800u + (uint16_t)(5 + index) * 32u + 11);
    if (line[0] == '>') mark[0] = (char)128; /* solid triangles, after the 64-column font */
    else if (line[0] == '?' || line[0] == '!' || line[0] == '+') {
        mark[0] = (char)129;
        if (line[0] == '!') mark[1] = '!';
    }
    chat_cache[index][CHAT_WIDTH + 2] = line[0];
    changed_text(5 + index, 22, mark, 2, attr, chat_cache[index]);
    /* Pending and confirmed rows share the "< " glyphs; only the colour differs. */
    if (*cell != attr) *cell = attr;
    if (!line[0] || line[1])
        changed_text(5 + index, 24, *line ? line + 2 : "", CHAT_WIDTH, theme_attrs[5], chat_cache[index] + 2);
}

static void draw_saved(void)
{
    uint8_t i, slot, row = 1;
    const char *id;
    char line[43];
    ui_chat_row(0, saved_list == 1 ? "  Saved friends" : "  Saved blocked contacts");
    for (i = 0; i < MAX_CONTACTS; ++i) {
        id = net_saved_entry(saved_list - 1, i);
        if (!id) continue;
        line[0] = i == saved_index ? '>' : ' '; line[1] = ' ';
        strcpy(line + 2, id);
        for (slot = 0; slot < MAX_CONTACTS; ++slot) {
            Contact *c = contact_at(slot);
            if (c->id && !strcmp(c->serial, id)) {
                line[18] = ' '; strcpy(line + 19, c->name); break;
            }
        }
        ui_chat_row(row++, line);
    }
    if (row == 1) ui_chat_row(row++, net_saved_ready(saved_list - 1) ? "  No saved entries" : "  List unavailable; reconnect");
    while (row < 10) ui_chat_row(row++, "");
    ui_chat_row(10, "  CS+6/7: select");
    ui_chat_row(11, saved_list == 1 ? "  ENTER: remove friend" : "  ENTER: unblock");
    ui_chat_row(12, saved_list == 1 ? "  TAB: blocked contacts" : "  TAB: friends");
    ui_chat_row(13, "  BREAK: return to chat");
    ui_chat_row(14, "");
}

/* Chat rows first..end-1; the history is read only for those rows. */
static void draw_chat(uint8_t first, uint8_t end)
{
    Contact *c = view < MAX_CONTACTS ? contact_at(view) : 0;
    uint8_t count = c && c->scroll <= c->history_count ? c->history_count - c->scroll : 0;
    uint8_t start = count > CHAT_ROWS ? count - CHAT_ROWS : 0, i, r;
    const char *line;
    char dirty[2];
    if (saved_list) { draw_saved(); return; }
    dirty[0] = dirty_mark; dirty[1] = 0;
    for (i = first; i < end; ++i) {
        if (start + i < count) {
            r = (c->history_head + start + i) & (HISTORY_ROWS - 1);
            if (dirty_row < HISTORY_ROWS) {
                if (r == dirty_row) ui_chat_row(i, dirty);
                continue;
            }
            line = history_read((uint16_t)view * HISTORY_ROWS + r);
        } else if (dirty_row < HISTORY_ROWS) continue;
        else line = "";
        ui_chat_row(i, line ? line : history_missing);
    }
}

static void draw_input(void)
{
    Contact *c = !saved_list && view < MAX_CONTACTS ? contact_at(view) : 0;
    uint8_t i, n = c ? c->draft_len : 0, cur = c ? draft_cursor[view] : 0;
    uint8_t pos, ch, prev, last = input_end;
    const char *draft = c ? c->draft : 0;
    if (cur > n) cur = n;
    changed_text(22, 0, c ? "> " : "", 2, theme_attrs[6], tc.prompt);
    /* Past both the old and the new end every position stays blank: the scan stops there. */
    input_end = n < TEXT_MAX ? n + 1 : TEXT_MAX;
    if (last < input_end) last = input_end;
    if (input_to && last > input_to) last = input_to; /* a cursor move: old and new place only */
    for (i = input_from; i < last; ++i) {
        /* One expression: SDCC 4.5 dropped the store of a following ch |= 0x80u. */
        if (i >= n) ch = c && i == cur ? '_' : ' ';
        else ch = (uint8_t)draft[i] | (i == cur ? 0x80u : 0u);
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
    input_from = input_to = 0;
}

void ui_render(uint8_t flags) __z88dk_fastcall
{
    uint8_t i, *p;
    const char *k;
    if (flags & UI_ALL) { /* boot: blank rows 3..23, empty text caches */
        memset(chat_cache, ' ', sizeof(chat_cache)); memset(input_cache, ' ', sizeof(input_cache));
        input_end = 0;
        memset(footer_cache, 0, sizeof(footer_cache)); memset(clock_cache, 0, sizeof(clock_cache));
        memset(lobby_cache, 255, sizeof(lobby_cache));
        clear_zone(3, 21, 0);
        memset((void *)0x4180, 255, 32); /* one rule under both headers; draw_divider crosses it */
        draw_tabs();
    }
    /* UI_ALL implies UI_THEME. Test both: SDCC 4.5 dropped the store of flags |= UI_THEME. */
    if (flags & (UI_ALL | UI_THEME)) {
        /* Colours only: pixels and text caches stay; the banner and the hairline follow the
           theme. Rows recoloured by their own routines lose their cached colour. */
        for (p = &lobby_cache[0].attr, i = MAX_CONTACTS; i; --i, p += sizeof lobby_cache[0]) *p = 255;
        memset(&tc, 255, sizeof tc);
        memset((void *)0x5860, theme_attrs[5], 18 * 32);
        memset((void *)0x5880, theme_attrs[14], 32); /* theme 4 stores its paper in byte 14 */
        memset((void *)0x5AA0, black_ink(theme_attrs[1]), 32);
        memset((void *)0x5AC0, theme_attrs[7], 64);
        /* Chat marks (cell 11) from the kinds kept in the cache: no history reads. */
        for (p = (uint8_t *)0x58ABu, k = chat_cache[0] + CHAT_WIDTH + 2, i = CHAT_ROWS; i;
             --i, p += 32, k += CHAT_WIDTH + 3) *p = mark_attr(*k);
        draw_divider();
        draw_banner(); tab_colours(); notice_text();
        flags |= UI_LOBBY | UI_INPUT | UI_STATUS;
    }
    if (flags & UI_LOBBY) draw_lobby();
    if (flags & (UI_CHAT | UI_STATUS)) draw_context();
    if (flags & (UI_CHAT | UI_ALL)) draw_chat(0, CHAT_ROWS);
    if (flags & UI_INPUT) draw_input();
    if (flags & UI_STATUS) draw_status();
}

/* Before rows are appended to the open chat: one scroll makes room for all of them (T-36).
   Returns the chat row of the first; the caller draws each with ui_chat_row. */
uint8_t ui_chat_room(uint8_t rows) __z88dk_fastcall
{
    uint8_t n = contact_at(view)->history_count;
    if (n > CHAT_ROWS) n = CHAT_ROWS;
    n += rows; /* rows on the page after the append */
    if (n > CHAT_ROWS) {
        (void)scroll_main_zone(n - CHAT_ROWS);
        n = CHAT_ROWS;
    }
    return n - rows;
}

/* One row of scroll (CS+3/CS+4) after scroll changed: the panel and its cache move and
   only the entering row is read. */
void ui_chat_scroll(uint8_t older) __z88dk_fastcall
{
    uint8_t row = scroll_main_zone(older ? 0 : 1);
    draw_chat(row, row + 1);
    draw_context();
}

void ui_init(void)
{
    current_theme = 1; blink_ticks = 0; blink_on = 1;
    notif_timeout = notif_slide_len = notif_slide_pos = ask_on = 0; notif_buf[0] = 0;
    memcpy(theme_attrs, theme_raw, 20); taboption_init(); ui_reset_cache(); zx_border(theme_attrs[19]);
}

/* A new notice replaces the old one: the line shows one text, whole. */
void ui_notify(const char *message) __z88dk_fastcall
{
    if (!strcmp(notif_buf, message)) return;
    strncpy(notif_buf, message, NOTICE_COLS);
    notif_slide_len = strlen(notif_buf); notif_slide_pos = 0; notif_timeout = 250;
}

void ui_tick(void)
{
    uint8_t i;
    if (++blink_ticks == 25) {
        blink_ticks = 0; blink_on ^= 1;
        for (i = 0; i < MAX_CONTACTS; ++i) draw_envelope(i);
    }
    if (!notif_timeout) return;
    if (notif_slide_pos < notif_slide_len) {
        /* Characters keep their columns while the text slides in, so only a new text
           clears the line; later steps draw over it. */
        if (!notif_slide_pos) draw_notice();
        notif_slide_pos += 6;
        if (notif_slide_pos > notif_slide_len) notif_slide_pos = notif_slide_len;
        notice_text();
    }
    if (!--notif_timeout) { notif_buf[0] = 0; draw_notice(); }
}

void ui_key(uint8_t key) __z88dk_fastcall
{
    if (key >= '1' && key <= '4' && current_theme != key - '0') {
        current_theme = key - '0'; memcpy(theme_attrs, theme_raw + (current_theme - 1) * 25, 20);
        zx_border(theme_attrs[19]); ui_render(UI_THEME);
    }
}
