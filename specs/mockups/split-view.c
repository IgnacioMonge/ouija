/* Executable layout study, not the network client. GPL-2.0-only.
 * Uses OuijaZX's SpecTalkZX/NetChessZX renderer, font, keyboard and taboption.
 * Banner and glyph patterns follow src/ui.c and src/ui_render.asm. */
#include "ui.h"
#include <arch/zx.h>
#include <string.h>

#define MOCK_CONTACTS 24
#define PAGE_ROWS 18
#define INPUT_ATTR 15 /* White ink, dark blue paper; no BRIGHT or FLASH. */

uint8_t current_theme = 1, theme_attrs[20];
uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
uint8_t connected = 1, local_state, mock_selected, mock_offset, mock_blink = 1;
static uint8_t blink_ticks, unread[MOCK_CONTACTS] = {0,1,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,1};
static uint8_t favorite[MOCK_CONTACTS], draft_len[MOCK_CONTACTS];
static char drafts[MOCK_CONTACTS][121], sent[MOCK_CONTACTS][121];
static char chat_cache[16][42], input_cache[120], name_cache[12], footer_cache[54];
static uint8_t painted, cached_peer_state, cached_favorite, cached_local_state;
static const char *names[MOCK_CONTACTS] = {"Ada_lab", "Bruno_lab", "Clara", "Mateo",
    "Lucia", "Alex", "Nerea", "Pablo", "Alba", "Berta", "Cesar", "Dani",
    "Elena", "Fabio", "Gema", "Hugo", "Irene", "Jorge", "Lara", "Mario",
    "Nico", "Olga", "Ruben", "Sara"};
static const uint8_t states[MOCK_CONTACTS] = {0,0,1,2,0,1,0,3,0,0,0,1,0,2,0,0,0,0,0,3,1,0,2,0};
static const uint8_t disc[] = {0,60,126,126,126,126,60,0};
static const uint8_t away[] = {0,60,78,78,78,78,60,0};
static const uint8_t offline[] = {0,60,66,66,66,66,60,0};
static const uint8_t envelope[] = {0,126,66,102,90,66,126,0};
static const uint8_t people[] = {36,90,36,0,126,126,126,0};
static const uint8_t arrow_up[] = {0,24,60,126,24,24,24,0};
static const uint8_t arrow_down[] = {0,24,24,24,126,60,24,0};
const char ui_menu_tabs[] = "CHAT \0YO   \0TEMA \0";
const char ui_menu_labels[] = "CHAT ANTERSIGUEABRIRARRIBABAJO"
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
    static const uint8_t ink[] = {4,6,2,7,7};
    return (paper & 56u) | 64u | ink[state];
}

static void status_icon(uint8_t row, uint8_t cell, uint8_t state, uint8_t paper)
{
    icon(row, cell, state == 3 ? offline : state == 1 ? away : disc, colour(state, paper));
}

/* Same banner, theme attributes and badge as the current client. */
static void banner(void)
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

static void menu(void)
{
    char label[6];
    uint8_t group, attr = ui_menu_visible ? theme_attrs[1] : 7;
    /* The separator shares row 2's attributes: retain a white ink or paper. */
    if ((attr & 7) != 7 && (attr & 56) != 56) attr = (attr & 199) | 56;
    clear_line(2, attr);
    if (ui_menu_visible) {
        for (group = 0; group < 3; ++group) {
            memcpy(label, ui_menu_tabs + group * 6, 5); label[5] = 0;
            if (group == ui_menu_focus) memcpy(label, ui_menu_labels + ui_menu_item * 5, 5);
            ikkle_draw(2, 1 + group * 6, label, attr);
        }
        taboption_cursor(ui_menu_focus);
    }
    /* SpecTalkZX switcher_close: restore the hairline after clearing the tabs. */
    memset((void *)0x4040, (attr & 7) == 7 ? 255 : 0, 32);
}

static void header(void)
{
    uint8_t state = states[mock_selected], fav = favorite[mock_selected];
    if (state != cached_peer_state) {
        status_icon(3, 11, state, theme_attrs[1]); cached_peer_state = state;
    }
    changed_text(3, 24, names[mock_selected], 12, theme_attrs[1], name_cache);
    if (fav != cached_favorite) {
        text(3, 60, fav ? "*" : " ", theme_attrs[1]); cached_favorite = fav;
    }
}

static void contact_attributes(uint8_t slot)
{
    uint8_t row = 4 + slot - mock_offset;
    uint8_t attr = slot == mock_selected ? theme_attrs[1] : theme_attrs[5];
    uint8_t *p = (uint8_t *)(0x5800u + (uint16_t)row * 32u);
    memset(p, attr, 9); p[0] = colour(states[slot], attr); p[8] = colour(1, attr);
}

static void contact(uint8_t slot)
{
    uint8_t row = 4 + slot - mock_offset;
    uint8_t attr = slot == mock_selected ? theme_attrs[1] : theme_attrs[5];
    rect(row, 0, 9, 1, attr);
    status_icon(row, 0, states[slot], attr);
    text(row, 3, names[slot], attr);
    icon(row, 8, unread[slot] && mock_blink ? envelope : 0, colour(1, attr));
}

static void contacts_page(void)
{
    uint8_t i;
    char page[] = "0/0";
    for (i = 0; i < PAGE_ROWS; ++i) {
        if (mock_offset + i < MOCK_CONTACTS) contact(mock_offset + i);
        else rect(4 + i, 0, 9, 1, theme_attrs[5]);
    }
    rect(22, 0, 9, 1, theme_attrs[5]);
    /* NetManZX 95394d6, spectranext/ui.asm showScrollIndicators: only valid directions. */
    if (mock_offset + PAGE_ROWS < MOCK_CONTACTS) icon(22, 0, arrow_down, theme_attrs[9]);
    if (mock_offset) icon(22, 8, arrow_up, theme_attrs[9]);
    page[0] = '1' + mock_offset / PAGE_ROWS;
    page[2] = '0' + (MOCK_CONTACTS + PAGE_ROWS - 1) / PAGE_ROWS;
    if (MOCK_CONTACTS > PAGE_ROWS) text(22, 7, page, theme_attrs[9]);
}

static void footer(void)
{
    char line[55];
    strcpy(line, "[Ignacio] [@"); strcat(line, names[mock_selected]); strcat(line, "] [22 ON]");
    changed_text(23, 0, line, 54, theme_attrs[1], footer_cache);
    if (cached_local_state != (connected ? local_state : 3)) {
        cached_local_state = connected ? local_state : 3;
        status_icon(23, 31, cached_local_state, theme_attrs[1]);
    }
}

static void chat_line(uint8_t row, char prefix, const char *s)
{
    char mark[3];
    mark[0] = prefix; mark[1] = ' '; mark[2] = 0;
    changed_text(row, 22, mark, 2,
        prefix == ' ' ? theme_attrs[5] : (theme_attrs[5] & 56u) | 64u | (prefix == '>' ? 5u : 4u), chat_cache[row - 4]);
    changed_text(row, 24, s, 40, theme_attrs[5], chat_cache[row - 4] + 2);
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
    uint8_t row = message(4, 1, mock_selected ? "Hola, Ignacio. Este es nuestro chat." : "Hola, Ignacio. Ya estoy aqui. El lobby sigue a la vista.");
    row = message(row, 0, "Perfecto. Veo a Bruno conectado.");
    row = message(row, 1, "Su sobre avisa si te escribe.");
    row = message(row, 0, sent[mock_selected][0] ? sent[mock_selected] : "Si, ahora esta parpadeando.");
    while (row < 20) chat_line(row++, ' ', "");
}

static void input(void)
{
    uint8_t i, n = draft_len[mock_selected];
    char c;
    for (i = 0; i < 120; ++i) {
        c = i < n ? drafts[mock_selected][i] : i == n ? '_' : ' ';
        if (input_cache[i] != c) {
            g_ps64_y = 20 + i / 40; g_ps64_col = 24 + i % 40; g_ps64_attr = INPUT_ATTR;
            print_str64_char(c); input_cache[i] = c;
        }
    }
}

static void redraw(void)
{
    uint8_t row, scan;
    memset(chat_cache, 0, sizeof(chat_cache)); memset(input_cache, 0, sizeof(input_cache));
    memset(name_cache, 0, sizeof(name_cache)); memset(footer_cache, 0, sizeof(footer_cache));
    cached_peer_state = cached_favorite = cached_local_state = 255;
    clear_zone(2, 22, theme_attrs[5]);
    clear_line(3, theme_attrs[1]); clear_line(23, theme_attrs[1]);
    icon(3, 0, people, theme_attrs[1]); text(3, 3, "24", theme_attrs[1]);
    text(23, 55, "[12:34]", theme_attrs[1]);
    rect(20, 10, 22, 3, INPUT_ATTR); text(20, 22, "< ", INPUT_ATTR);
    banner(); menu(); header(); contacts_page();
    chat(); input(); footer();
    for (row = 3; row < 23; ++row) {
        uint8_t *p = bitmap(row, 9);
        for (scan = 0; scan < 8; ++scan, p += 256) *p = 1;
    }
}

static void select_contact(uint8_t next)
{
    uint8_t previous = mock_selected, next_offset = next / PAGE_ROWS * PAGE_ROWS;
    uint8_t had_unread;
    if (next >= MOCK_CONTACTS || next == previous) return;
    had_unread = unread[next];
    mock_selected = next; unread[next] = 0;
    if (next_offset != mock_offset) { mock_offset = next_offset; contacts_page(); }
    else {
        contact_attributes(previous); contact_attributes(next);
        if (had_unread) icon(4 + next - mock_offset, 8, 0, colour(1, theme_attrs[1]));
    }
    header(); chat(); input(); footer();
}

/* NetManZX cursor/page boundary behavior, adapted to this 18-row C panel. */
static void move_contact(uint8_t down)
{
    if (down) { if (mock_selected + 1 < MOCK_CONTACTS) select_contact(mock_selected + 1); }
    else if (mock_selected) select_contact(mock_selected - 1);
}

static void page(uint8_t down)
{
    if (down) { if (mock_offset + PAGE_ROWS < MOCK_CONTACTS) select_contact(mock_offset + PAGE_ROWS); }
    else if (mock_offset) select_contact(mock_offset - PAGE_ROWS);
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
    strcpy(drafts[0], "De acuerdo, sigo aqui"); draft_len[0] = strlen(drafts[0]);
    taboption_init(); theme(1);
}

void mock_key(uint8_t key) __z88dk_fastcall
{
    uint8_t *length = &draft_len[mock_selected];
    if (key == 7) { taboption_key(0x90); return; }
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
    if (key == 13 && *length) {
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
        icon(4 + i - mock_offset, 8, mock_blink ? envelope : 0, colour(1, attr));
    }
}

/* The shared menu's pump has no transport in this standalone layout study. */
void net_poll(void) {}
void app_tick(void) {}
void spectrum_render_menu(uint8_t mark) __z88dk_fastcall { (void)mark; menu(); }
void app_menu_lobby(void) { move_contact(0); }
void app_menu_next(void) { move_contact(1); }
void app_menu_open(void) { taboption_hide(); }
void app_menu_up(void) { app_menu_lobby(); }
void app_menu_down(void) { app_menu_next(); }
void app_menu_state(void) { local_state = (local_state + 1) % 3; footer(); }
void app_menu_favorite(void) { favorite[mock_selected] ^= 1; header(); }
void app_menu_connect(void) { connected ^= 1; footer(); }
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
