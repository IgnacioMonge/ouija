/* Executable layout study, not the network client. GPL-2.0-only.
 * Uses OuijaZX's SpecTalkZX/NetChessZX renderer, font, keyboard and taboption.
 * Banner and glyph patterns follow src/ui.c and src/ui_render.asm. */
#include "ui.h"
#include <arch/zx.h>
#include <string.h>

#define MOCK_CONTACTS 24
#define PAGE_ROWS 15

uint8_t current_theme = 1, theme_attrs[20];
uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
uint8_t connected = 1, local_state, mock_selected, mock_offset, mock_blink = 1;
static uint8_t blink_ticks, unread[MOCK_CONTACTS] = {0,1,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1};
static uint8_t favorite[MOCK_CONTACTS], draft_len[MOCK_CONTACTS], cleared[MOCK_CONTACTS], scroll_pos[MOCK_CONTACTS];
static char drafts[MOCK_CONTACTS][121], sent[MOCK_CONTACTS][121];
static char chat_cache[15][42], input_cache[120], name_cache[12], footer_cache[54];
static uint8_t painted, cached_peer_state, cached_scroll, cached_local_state, prev_selected;
static const char *names[MOCK_CONTACTS] = {"Ada_lab", "Bruno_lab", "Clara", "Mateo",
    "Lucia", "Alex", "Nerea", "Pablo", "Alba", "Berta", "Cesar", "Dani",
    "Elena", "Fabio", "Gema", "Hugo", "Irene", "Jorge", "Lara", "Mario",
    "Nico", "Olga", "Ruben", "Sara"};
static const uint8_t states[MOCK_CONTACTS] = {0,0,1,2,0,1,0,3,0,0,0,1,0,2,0,0,0,0,0,3,1,0,2,0};
static const uint8_t disc[] = {0,60,126,126,126,126,60,0};
static const uint8_t away[] = {0,60,78,78,78,78,60,0};
static const uint8_t offline[] = {0,60,66,66,66,66,60,0};
static const uint8_t envelope[] = {0,126,66,102,90,66,126,0};
static const uint8_t heart[] = {0,0,20,42,34,20,8,0}; /* same favourite mark as the client */
/* T-25: five 6-character tabs, as in the client; CONFIG and ABOUT act directly.
   ONLINE|DISCNT and ADDFAV|REMFAV follow the mock state; BLOCK and FAVS are client-only. */
const char ui_menu_tabs[] = "STATUS\0USERS \0THEME \0CONFIG\0ABOUT \0";
char ui_menu_labels[] = "STATUSONLINE AWAY  BUSY "
                        "USERS ADDFAVBLOCK FORGETCLOSE  FAVS "
                        "THEME SPCTNXTERMNLCOMNDRALTOX ";

/* One pixel right along n bytes of a scanline; the last byte's bit 0 must be blank. */
static void nudge(uint8_t *p, uint8_t n)
{
    uint8_t b, carry = 0;
    while (n--) { b = *p; *p++ = (uint8_t)((b >> 1) | carry); carry = (uint8_t)(b << 7); }
}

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
    while (*s && g_ps64_col < 64) {
        print_str64_char(*s++);
        ++g_ps64_col;
    }
}

/* Same character renderer as SpecTalkZX; leave unchanged glyphs in VRAM. */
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
    static const uint8_t ink[] = {4,6,2,7,0};
    if (state >= 4 || current_theme == 4) return paper;
    if (current_theme == 2) return (paper & 56u) ? paper : (paper | 64u);
    if ((paper & 56u) >= 16u)
        return (paper & 0xF8u) | (state == 2 ? 2u : state == 0 ? 4u : (paper & 7u));
    return (paper & 56u) ? ((paper & 0xF8u) | ink[state]) : (64u | ink[state]);
}

static void status_icon(uint8_t row, uint8_t cell, uint8_t state, uint8_t paper)
{
    icon(row, cell, state == 3 ? offline : state == 1 ? away : disc, colour(state, paper));
}

/* Status bar: black ink unless the theme paper is black (theme 4). */
static uint8_t bar_attr(void)
{
    uint8_t attr = theme_attrs[1];
    return (attr & 56) ? attr & 0xF8 : attr;
}

static uint8_t top_attr(void)
{
    uint8_t attr = theme_attrs[1];
    /* White paper and black ink for tabs, notices and the menu cursor; theme 4 keeps white ink. */
    if ((attr & 7) != 7) attr = (attr & 0xC0) | 56;
    return attr;
}

/* Same banner, theme attributes and badge as the current client. */
static void banner(void)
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

static void menu(void)
{
    char label[7];
    uint8_t group, attr = top_attr();
    clear_line(2, attr);
    for (group = 0; group < 5; ++group) {
        memcpy(label, ui_menu_tabs + group * 7, 7);
        if (ui_menu_visible && group == ui_menu_focus && ui_menu_counts[group])
            memcpy(label, ui_menu_labels + ui_menu_item * 6, 6);
        ikkle_draw(2, group * 8, label, attr);
        tab_shift(group);
    }
    if (ui_menu_visible) taboption_cursor(ui_menu_focus);
    /* SpecTalkZX switcher_close: restore the hairline after clearing the tabs. */
    memset((void *)0x4040, (attr & 7) == 7 ? 255 : 0, 32);
}

/* CONTACTS in Ikkle-4, white ink; white paper (HIGH) keeps its own ink. */
static uint8_t contacts_attr(void)
{
    uint8_t attr = theme_attrs[5];
    if ((attr & 56u) == 56u) return attr;
    return (attr & 56u) ? (attr & 0xF8u) | 7u : 0x47u;
}

/* Notice line under the chat (row 20, cells 11..31), right-aligned as in the client. */
static void notice(const char *s)
{
    rect(20, 11, 21, 1, theme_attrs[5]);
    ikkle_draw(20, 64 - (uint8_t)strlen(s), s, theme_attrs[3]);
}

static void header(void)
{
    uint8_t state = states[mock_selected], scroll = scroll_pos[mock_selected];
    uint8_t name_attr = (theme_attrs[5] & 56u) ? theme_attrs[5] : (theme_attrs[5] | 64u);
    char aligned[13];
    uint8_t len = (uint8_t)strlen(names[mock_selected]);
    if (len > 12) len = 12;
    memset(aligned, ' ', 12); aligned[12] = 0;
    memcpy(aligned + (12 - len), names[mock_selected], len);
    if (state != cached_peer_state) {
        status_icon(3, 31, state, theme_attrs[5]);
        cached_peer_state = state;
    }
    if (memcmp(name_cache, aligned, 12) != 0) {
        memcpy(name_cache, aligned, 12);
        text(3, 50, aligned, name_attr);
    }
    if (scroll != cached_scroll) {
        ikkle_draw(3, 24, scroll ? "^" : " ", theme_attrs[12]);
        cached_scroll = scroll;
    }
}

static void contact_attributes(uint8_t slot)
{
    uint8_t row = 5 + slot - mock_offset;
    uint8_t attr = slot == mock_selected ? theme_attrs[1] : theme_attrs[5];
    uint8_t *p = (uint8_t *)(0x5800u + (uint16_t)row * 32u);
    memset(p, attr, 9); p[0] = colour(states[slot], attr);
    if (favorite[slot]) p[7] = colour(2, attr);
    if (unread[slot] && mock_blink) p[8] = colour(1, attr);
}

static void contact(uint8_t slot)
{
    uint8_t row = 5 + slot - mock_offset;
    uint8_t attr = slot == mock_selected ? theme_attrs[1] : theme_attrs[5];
    uint8_t vis = unread[slot] && mock_blink;
    rect(row, 0, 9, 1, attr);
    status_icon(row, 0, states[slot], attr);
    text(row, 3, names[slot], attr);
    if (favorite[slot]) icon(row, 7, heart, colour(2, attr));
    icon(row, 8, vis ? envelope : 0, vis ? colour(1, attr) : attr);
}

static void contacts_page(void)
{
    uint8_t i;
    for (i = 0; i < PAGE_ROWS; ++i) {
        if (mock_offset + i < MOCK_CONTACTS) contact(mock_offset + i);
        else rect(5 + i, 0, 9, 1, theme_attrs[5]);
    }
    rect(20, 0, 9, 1, theme_attrs[5]);
    /* NetManZX 95394d6, spectranext/ui.asm showScrollIndicators: only valid directions. */
    if (mock_offset + PAGE_ROWS < MOCK_CONTACTS) ikkle_draw(20, 0, "$", theme_attrs[9]);
    if (mock_offset) ikkle_draw(20, 16, "^", theme_attrs[9]);
    draw_divider();
}

static void footer(void)
{
    char line[55];
    uint8_t state = connected ? local_state : 3;
    strcpy(line, "[Ignacio] [@"); strcat(line, names[mock_selected]);
    strcat(line, connected ? "] [22 ON]" : "] [OFF]");
    changed_text(21, 0, line, 54, bar_attr(), footer_cache);
    if (cached_local_state != state) {
        cached_local_state = state;
        status_icon(21, 31, state, theme_attrs[1]);
    }
}

static void chat_line(uint8_t row, char prefix, const char *s)
{
    char mark[3];
    uint8_t attr = theme_attrs[5];
    mark[0] = prefix; mark[1] = ' '; mark[2] = 0;
    if (prefix != ' ' && current_theme != 4)
        attr = ((attr & 56u) ? (attr & 0xF8u) : 64u) | (current_theme == 2 ? 4u : (prefix == '>' ? 5u : 4u));
    changed_text(row, 22, mark, 2, attr, chat_cache[row - 5]);
    changed_text(row, 24, s, 40, theme_attrs[5], chat_cache[row - 5] + 2);
}

static uint8_t message(uint8_t row, uint8_t incoming, const char *s)
{
    char line[41];
    char prefix = incoming ? '>' : '<';
    while (*s && row < 20) {
        uint8_t n = 0, space = 0;
        while (s[n] && n < 40) { if (s[n] == ' ') space = n; ++n; }
        if (s[n] && space) n = space;
        memcpy(line, s, n); line[n] = 0;
        chat_line(row++, prefix, line); prefix = ' ';
        s += n; while (*s == ' ') ++s;
    }
    return row;
}

static void chat(void)
{
    uint8_t row = 5;
    if (!cleared[mock_selected]) {
        row = message(5, 1, mock_selected ? "Hi Ignacio. This is our chat." : "Hi Ignacio. I am here; the lobby stays in view.");
        row = message(row, 0, "Great. I can see Bruno online.");
        row = message(row, 1, "His envelope shows when he writes.");
        row = message(row, 0, sent[mock_selected][0] ? sent[mock_selected] : "Yes, it is blinking now.");
    } else if (sent[mock_selected][0]) {
        row = message(5, 0, sent[mock_selected]);
    }
    while (row < 20) chat_line(row++, ' ', ""); /* rows 5..19, as CHAT_ROWS; row 20 is notice()'s */
}

static void input(void)
{
    uint8_t i, n = draft_len[mock_selected], pos;
    char c;
    for (i = 0; i < 120; ++i) {
        c = i < n ? drafts[mock_selected][i] : i == n ? '_' : ' ';
        if (input_cache[i] != c) {
            pos = i + 2;
            g_ps64_y = 22 + (pos >> 6); g_ps64_col = pos & 63; g_ps64_attr = theme_attrs[7];
            print_str64_char(c); input_cache[i] = c;
        }
    }
}

static void redraw(void)
{
    uint8_t div_attr;
    memset(chat_cache, 0, sizeof(chat_cache)); memset(input_cache, 0, sizeof(input_cache));
    memset(name_cache, 0, sizeof(name_cache)); memset(footer_cache, 0, sizeof(footer_cache));
    cached_peer_state = cached_scroll = cached_local_state = 255;
    clear_zone(3, 18, theme_attrs[5]);
    clear_line(21, bar_attr());
    clear_zone(22, 2, theme_attrs[7]);
    ikkle_draw(3 | IKKLE_LOW, 0, "CONTACTS", contacts_attr());
    ikkle_draw(3 | IKKLE_LOW, 12, "(24)", contacts_attr());
    text(21, 55, "[12:34]", bar_attr());
    text(22, 0, "> ", theme_attrs[6]);
    div_attr = current_theme == 4 ? theme_attrs[5] : theme_attrs[14];
    memset((void *)0x4180, 255, 9);
    *(uint8_t *)0x418Au = 0x7Fu;
    memset((void *)0x418Bu, 255, 21);
    memset((void *)0x5880, div_attr, 32);
    banner(); menu(); header(); contacts_page();
    chat(); input(); footer();
}

/* SPX Browser 1.4 cursor: the list scrolls one entry once the cursor leaves the window. */
static uint8_t window_for(uint8_t next)
{
    if (next < mock_offset) return next;
    if (next >= mock_offset + PAGE_ROWS) return next - (PAGE_ROWS - 1);
    return mock_offset;
}

static void select_contact(uint8_t next, uint8_t top)
{
    uint8_t previous = mock_selected, had_unread;
    if (next >= MOCK_CONTACTS || next == previous) return;
    prev_selected = previous;
    had_unread = unread[next];
    mock_selected = next; unread[next] = 0;
    if (top != mock_offset) { mock_offset = top; contacts_page(); }
    else {
        contact_attributes(previous); contact_attributes(next);
        if (had_unread) icon(5 + next - mock_offset, 8, 0, colour(1, theme_attrs[1]));
    }
    header(); chat(); input(); footer();
}

static void move_contact(uint8_t down)
{
    uint8_t next = mock_selected + (down ? 1 : -1);  /* 255 above the first entry is rejected */
    select_contact(next, window_for(next));
}

/* Page keys move cursor and window by a full panel, clamped to the list ends. */
static void page(uint8_t down)
{
    uint8_t next, top;
    if (down) {
        next = mock_selected + PAGE_ROWS < MOCK_CONTACTS ? mock_selected + PAGE_ROWS : MOCK_CONTACTS - 1;
        top = mock_offset + PAGE_ROWS < MOCK_CONTACTS - PAGE_ROWS ? mock_offset + PAGE_ROWS : MOCK_CONTACTS - PAGE_ROWS;
    } else {
        next = mock_selected > PAGE_ROWS ? mock_selected - PAGE_ROWS : 0;
        top = mock_offset > PAGE_ROWS ? mock_offset - PAGE_ROWS : 0;
    }
    select_contact(next, top);
}

static void theme(uint8_t number)
{
    if (painted && current_theme == number) return;
    current_theme = number;
    memcpy(theme_attrs, theme_raw + (number - 1) * 25, 20);
    zx_border(theme_attrs[19]); ui_reset_cache(); redraw();
    painted = 1;
}

void mock_init(void)
{
    strcpy(drafts[0], "OK, still here"); draft_len[0] = strlen(drafts[0]);
    taboption_init(); theme(1);
}

static void next_unread(void)
{
    uint8_t i, slot = (mock_selected + 1) % MOCK_CONTACTS;
    for (i = 0; i < MOCK_CONTACTS; ++i, slot = (slot + 1) % MOCK_CONTACTS) {
        if (unread[slot] && slot != mock_selected) {
            select_contact(slot, window_for(slot));
            return;
        }
    }
    if (prev_selected < MOCK_CONTACTS && prev_selected != mock_selected)
        select_contact(prev_selected, window_for(prev_selected));
}

void app_menu_open(void)
{
    scroll_pos[mock_selected] = 0;
    header();
}

void app_menu_clear(void)
{
    cleared[mock_selected] = 1;
    sent[mock_selected][0] = 0;
    scroll_pos[mock_selected] = 0;
    header();
    chat();
}

void app_menu_forget(void) { notice("Client only"); }
void app_menu_block(void) { app_menu_forget(); }
void app_menu_filter(void) { app_menu_forget(); }
void app_menu_config(void) { notice("Settings are not available yet"); }
void app_menu_about(void) { notice("OUI-JA! by M. Ignacio Monge - GPL-2.0"); }

void mock_key(uint8_t key) __z88dk_fastcall
{
    uint8_t *length = &draft_len[mock_selected];
    if (key == 7) {
        ui_menu_toggle((connected && !local_state) | favorite[mock_selected] << 1);
        taboption_key(0x90); return;
    }
    if (ui_menu_visible) {
        if (key == 3 || key == 27) taboption_hide();
        else {
            if (key == 11 || key == '7') key = 0x81;
            else if (key == 10 || key == '6') key = 0x82;
            else if (key == 8 || key == '5') key = 0x83;
            else if (key == 9 || key == '8') key = 0x84;
            taboption_key(key);
        }
        return;
    }
    if (key == 11 || key == 10) { move_contact(key == 10); return; }
    if (key == 8 || key == 9) { page(key == 9); return; }
    if (key == 6) { next_unread(); return; }
    if (key == 128 || key == 131) { scroll_pos[mock_selected] = 1; header(); return; }
    if (key == 129 || key == 132 || key == 130 || key == 133) { app_menu_open(); return; }
    if (key == 13 && *length) {
        cleared[mock_selected] = 0;
        strcpy(sent[mock_selected], drafts[mock_selected]);
        *length = 0; drafts[mock_selected][0] = 0; chat(); input();
    } else if (key == 12) {
        if (*length) { drafts[mock_selected][--*length] = 0; input(); }
    } else if (key >= 32 && key <= 126 && *length < 120) {
        drafts[mock_selected][(*length)++] = key;
        drafts[mock_selected][*length] = 0; input();
    }
}

void ui_tick(void)
{
    uint8_t i;
    if (++blink_ticks != 25) return;
    blink_ticks = 0; mock_blink ^= 1;
    for (i = mock_offset; i < MOCK_CONTACTS && i < mock_offset + PAGE_ROWS; ++i) if (unread[i]) {
        uint8_t attr = i == mock_selected ? theme_attrs[1] : theme_attrs[5];
        icon(5 + i - mock_offset, 8, mock_blink ? envelope : 0, mock_blink ? colour(1, attr) : attr);
    }
}

/* The shared menu's pump has no transport in this standalone layout study. */
void net_poll(void) {}
void app_tick(void) {}
void spectrum_render_menu(uint8_t mark) __z88dk_fastcall
{
    if (mark & 0x80u) {
        taboption_cursor((mark >> 3) & 7u);
        taboption_cursor(mark & 7u);
        return;
    }
    menu();
}
void app_menu_favorite(void)
{
    uint8_t on = favorite[mock_selected] ^= 1;
    icon(5 + mock_selected - mock_offset, 7, on ? heart : 0, on ? colour(2, theme_attrs[1]) : theme_attrs[1]);
}
/* As in the client, STATUS owns the connection: DISCNT only when connected and online. */
static void mock_state(uint8_t state) { local_state = state; connected = 1; footer(); }
void app_menu_state_online(void)
{
    if (connected && !local_state) { connected = 0; footer(); }
    else mock_state(0);
}
void app_menu_state_away(void) { mock_state(1); }
void app_menu_state_busy(void) { mock_state(2); }
void app_menu_theme1(void) { theme(1); }
void app_menu_theme2(void) { theme(2); }
void app_menu_theme3(void) { theme(3); }
void app_menu_theme4(void) { theme(4); }

int main(void)
{
    __asm di __endasm;
    mock_init();
    while (1) { frame_wait(); ui_tick(); mock_key(read_key()); }
    return 0;
}
