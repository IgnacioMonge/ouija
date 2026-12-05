/* OuijaZX v40 live UI; GPL-2.0-only. See THIRD_PARTY.md. */
#include "ui_internal.h"
#include "view.h"
#include "messages.h"
#include <string.h>
#include <arch/zx.h>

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

/* The accepted v40 screen uses the same geometry for all four palettes. */
#define NOTICE_COLS 36
#define INPUT_VIEW 118
OUIJA_STATIC_ASSERT(v40_chat_limits, CHAT_WIDTH == 40u && CHAT_ROWS == 12u);
OUIJA_STATIC_ASSERT(lobby_count_digits, MAX_CONTACTS < 200);
uint8_t current_theme = 1;
uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
static uint8_t input_from, input_to, dirty_row = 255;
static char dirty_mark;
static char input_cache[INPUT_VIEW], footer_cache[NOTICE_COLS], clock_cache[8];
static char context_cache[12], status_cache[8], count_cache[8];
static uint8_t input_window, input_break, blink_ticks, blink_on, ask_on, status_led;
static char notif_buf[NOTICE_COLS + 1];
static uint8_t notif_slide_len, notif_slide_pos, notif_timeout, idle_hint; /* 250 ticks per notice */
typedef struct { char name[12]; uint8_t state, attr, slot, names, bits, look; } LobbyRow;
static LobbyRow lobby_cache[LOBBY_ROWS];
static uint8_t lobby_top, lobby_last_top, lobby_arrows, lobby_pending, lobby_from, lobby_drawn_top, lobby_selected = 255, lobby_order;
#define LOBBY_NAMES 1u /* lobby names drawn per frame: one is about 30k T */
char ui_menu_labels[] = "STATUSONLINE AWAY  BUSY "
                        "USER  ADDFAVBLOCK FORGETCLOSE  FAVS "
                        "THEME SPCTNXTERMNLCOMNDRALTOX ";

static const Palette *palette;
#define S VIEW_APP /* the session facts, read-only */

static uint8_t inverse_attr(uint8_t attr) __z88dk_fastcall
{
    return (attr & 0xC0u) | ((attr & 7) << 3) | ((attr >> 3) & 7);
}

static uint8_t upper(uint8_t ch) __z88dk_fastcall { return ch >= 'a' && ch <= 'z' ? ch - 32 : ch; }

static void two_digits(char *out, uint8_t value) __z88dk_callee
{
    char tens = '0';
    if (value > 99) { out[0] = out[1] = '-'; return; }
    while (value >= 10) { value -= 10; ++tens; }
    out[0] = tens; out[1] = '0' + value;
}

static void icon(uint8_t row, uint8_t cell, const uint8_t *shape, uint8_t attr) __naked __z88dk_callee
{
    (void)row; (void)cell; (void)shape; (void)attr;
    __asm
        pop hl
        pop bc                  ; C = character row, B = byte column
        pop de                  ; six scanlines, or NULL to clear the cell
        dec sp
        ex (sp), hl             ; H = attr; return address above the packed arguments
        ld a, h
        push af

        ld a, c                 ; L = (row & 7) * 32 + column, shared by bitmap and attributes
        and 7
        rrca
        rrca
        rrca
        or b
        ld l, a
        ld a, c
        and 24
        or 0x40
        ld h, a
        xor a
        ld (hl), a              ; top border
        inc h
        ld b, 6
    icon_scan:
        ld a, d
        or e
        jr z, icon_store        ; A = 0, DE stays NULL for the remaining scanlines
        ld a, (de)
        inc de
    icon_store:
        ld (hl), a
        inc h
        djnz icon_scan
        xor a
        ld (hl), a              ; bottom border

        ld a, c                 ; attribute page = 0x58 + row / 8
        rrca
        rrca
        rrca
        and 3
        add a, 0x58
        ld h, a
        pop af
        ld (hl), a
        ret
    __endasm;
}

/* Chat and notice rendering never nest: both borrow these bytes synchronously. */
static char chat_text[42];
static const uint8_t question[] = {112, 8, 48, 0, 32, 0};

/* Prepare the visible suffix or the answer keys. A request reserves two
   half-cells for the glyph and its gap. The text always ends before the arrows. */
static uint8_t compose_notice(const char *keys) __naked __z88dk_fastcall
{
    (void)keys;
    __asm
        ld de,_chat_text
        ld a,(_ask_on)
        rrca
        ld bc,0x2201                ; at most 34 answer keys, with request glyph
        jr c,notice_prefix
        ld a,(_notif_timeout)
        or a
        jr nz,notice_message
        ld bc,0x2400                ; persistent contextual hint, without a glyph
        jr notice_count
    notice_message:
        ld a,(_notif_slide_pos)
        ld b,a
        ld a,(_notif_slide_len)
        sub b
        ld l,a
        ld h,0
        ld de,_notif_buf
        add hl,de
        ld de,_chat_text
        ld a,(_ask_on)
        and 2
        ld c,a
        jr z,notice_count
    notice_prefix:
        ld a,32
        ld (de),a
        inc de
        ld (de),a
        inc de
        ld a,b
        cp 35
        jr c,notice_count
        ld b,34
    notice_count:
        ld a,b
        or a
        jr z,notice_done
    notice_copy:
        ld a,(hl)
        or a
        jr z,notice_done
        inc hl
        call cf_upper
        ld (de),a
        inc de
        djnz notice_copy
    notice_done:
        xor a
        ld (de),a
        ld l,c
        ret
    __endasm;
}

static void notice_text(void)
{
    uint8_t request, ref;
    if (ask_on & 1) ref = MESSAGE_ASK + 1;
    else if (notif_timeout) ref = 0;
    else {
        if (!S->connected) ref = S->lobby_phase ? MESSAGE_IDLE_WAIT + 1 : MESSAGE_IDLE_OFFLINE + 1;
        else if (S->selected >= MAX_CONTACTS) ref = S->lobby_phase == LOBBY_RETRYING ?
            MESSAGE_IDLE_WAIT + 1 : MESSAGE_IDLE_EMPTY + 1;
        else if (S->roster_focus) ref = MESSAGE_IDLE_SELECT + 1;
        else if (S->selected == S->open && !S->saved_list) ref = MESSAGE_IDLE_CHAT + 1;
        else ref = MESSAGE_IDLE_LOBBY + 1;
        if (idle_hint == ref) return;
    }
    idle_hint = ref;
    request = compose_notice(view_text((const char *)(uintptr_t)ref));
    /* Bit 2 remembers the icon actually drawn; clearing it must repaint the first half-cell. */
    if (!request && (ask_on & 4)) { icon(18, 1, 0, palette->chat_bar); footer_cache[0] = 255; }
    changed_ikkle(18, 3, chat_text, NOTICE_COLS, palette->chat_bar, footer_cache);
    if (request) icon(18, 1, question, palette->chat_bar);
    ask_on = (ask_on & 3) | (request ? 4 : 0);
}

void ui_ask(uint8_t on) __z88dk_fastcall
{
    if (on) taboption_hide();
    if ((ask_on & 1) != on) { ask_on = (ask_on & 6) | on; notice_text(); }
}

void spectrum_render_menu(void)
{
    uint8_t attrs[32], i, edge;
    uint8_t first = ui_menu_focus * 5;
    uint8_t normal = palette->chat_bar;
    uint8_t *rail = (uint8_t *)0x5AE0;

    /* Hide before restoring the labels. Reveal only the completed rail. */
    if (!ui_menu_visible) memset(rail, palette->ink[0], 32);
    view_menu(ui_menu_visible && current_theme == 1 ? attrs : 0);
    for (i = 0; i < 30; ++i) {
        edge = ui_menu_visible && (uint8_t)(i - first) < 5 ? 255 : 0;
        ((uint8_t *)0x50E1)[i] = edge;
        ((uint8_t *)0x57E1)[i] = edge;
    }
    if (!ui_menu_visible) return;
    if (current_theme == 1) {
        /* The reference has STATUS selected. Remove its focus in RAM. */
        if (first) memset(attrs + 1, normal, 5);
    } else {
        attrs[0] = attrs[31] = palette->ink[5];
        memset(attrs + 1, normal, 30);
    }
    memset(attrs + 1 + first, inverse_attr(normal), 5);
    v40_menu_action();
    memcpy(rail, attrs, 32);
}

/* taboption_key numbers options in tab order: STATUS 1..3, USER 4..8, THEME 9..12, then the
   direct CONFIG, HELP and ABOUT tabs. Only the four themes are resolved here. */
#define TAB_THEME_FIRST 9u
#define TAB_THEMES 4u
OUIJA_STATIC_ASSERT(menu_status, UI_ACTION_STATE_ONLINE == 1 && UI_ACTION_STATE_BUSY == 3);
OUIJA_STATIC_ASSERT(menu_user, UI_ACTION_FAVORITE == 4 && UI_ACTION_FILTER == TAB_THEME_FIRST - 1u);
OUIJA_STATIC_ASSERT(menu_direct, UI_ACTION_CONFIG == TAB_THEME_FIRST && UI_ACTION_ABOUT == 11);

uint8_t ui_menu_shown(void) { return ui_menu_visible; }
void ui_menu_hide(void) { taboption_hide(); }

uint8_t ui_menu_key(uint8_t key) __z88dk_fastcall
{
    uint8_t act;
    if (key == 7) {
        taboption_key(0x90); return UI_MENU_CONSUMED;
    }
    if (!ui_menu_visible) return UI_MENU_NONE;
    if (key == ' ') ui_consume_confirmation(key);
    if (key == 3 || key == 27) { taboption_hide(); return UI_MENU_CONSUMED; }
    if (key == 11 || key == '7') key = 0x81;
    else if (key == 10 || key == '6') key = 0x82;
    else if (key == 8 || key == '5') key = 0x83;
    else if (key == 9 || key == '8') key = 0x84;
    act = taboption_key(key);
    if (act >= TAB_THEME_FIRST && act < TAB_THEME_FIRST + TAB_THEMES) {
        ui_key((uint8_t)('1' + act - TAB_THEME_FIRST)); return UI_MENU_CONSUMED;
    }
    if (act >= TAB_THEME_FIRST + TAB_THEMES) act -= TAB_THEMES;
    return act ? act : UI_MENU_CONSUMED;
}

static void draw_context(void)
{
    const ContactProfile *c = !S->saved_list && S->open < MAX_CONTACTS ? view_peer(S->open) : 0;
    const char *s = S->saved_list ? (S->saved_list == 1 ? "FRIENDS" : "BLOCKED") : c ? (const char *)c->name : "";
    char name[13]; uint8_t i = 0;
    while (s[i] && i < 12) { name[i] = upper(s[i]); ++i; } name[i] = 0;
    changed_text(3, 3, name, 12, palette->chat_bar, context_cache);
}

static void draw_status(void)
{
    static const uint8_t led[] = {0x3C, 0x3C, 0x3C, 0x3C, 0, 0};
    static const uint8_t inks[] = {4, 6, 2, 7, 6, 6, 6, 6};
    uint8_t state = S->lobby_phase && S->lobby_phase < LOBBY_READY ? S->lobby_phase + 3u :
                    S->connected ? view_local_state() : 3;
    char clock[9] = "--:--:--";
    if (S->clock_valid) {
        two_digits(clock, S->clock_hour);
        two_digits(clock + 3, S->clock_minute);
        two_digits(clock + 6, S->clock_second);
    }
    if (state != status_led) {
        const char *labels = view_text(MSG_IF(state < 4, HEADER_PRESENCE, HEADER_PROGRESS));
        g_ps64_col = 52; g_ps64_y = 1; g_ps64_attr = palette->ink[5];
        v40_header_text(labels + (state & 3u) * 8u, status_cache);
        icon(1, 30, led, palette->ink[inks[state]]);
        status_led = state;
    }
    g_ps64_col = 54; g_ps64_y = 2; g_ps64_attr = palette->ink[7];
    v40_header_text(clock, clock_cache);
}

/* Light presence marks and an airy favourite sparkle; three columns stay clear
   before the name. Shape alone distinguishes each state in every palette. */
static const uint8_t mono_presence[2][4][6] = {
    {
        {0x70,0x88,0x88,0x88,0x70,0},
        {0x30,0x40,0x80,0x40,0x30,0},
        {0,0,0x70,0,0,0},
        {0,0x70,0x50,0x70,0,0}
    }, {
        {0x20,0x20,0xD8,0x20,0x20,0},
        {0x20,0,0xD8,0x20,0x20,0},
        {0x20,0,0xD8,0,0x20,0},
        {0x20,0,0x88,0,0x20,0}
    }
};

static void draw_heading(uint8_t row, uint8_t group) __z88dk_callee
{
    static const char *const labels[] = {"CONNECTED", "FAVORITES", "LOBBY", "BLOCKED"};
    static const uint8_t rule_cells[] = {2, 2, 4, 3};
    uint8_t attr = palette->ink[5];
    lobby_heading_rule(row, rule_cells[group], attr);
    ikkle_draw(row, 48, labels[group], attr);
}

/* The name is consumed synchronously, like chat lines and notices. */
static void draw_lobby_name(uint8_t row, LobbyRow *cache) __z88dk_callee
{
    const char *src = cache->bits ? view_peer(cache->slot)->name : "";
    char *out = chat_text;
    while (*src && out < chat_text + sizeof cache->name) *out++ = upper(*src++);
    *out = 0;
    changed_text(row, 50, chat_text, sizeof cache->name, cache->attr, cache->name);
}

enum { MARK_OFFLINE = 3, MARK_EMPTY, MARK_BLOCKED, MARK_REQUEST, MARK_UNREAD = 8, MARK_FAVORITE = 16 };

static uint8_t lobby_marker(const LobbyRow *cache) __z88dk_fastcall
{
    const ContactProfile *c;
    uint8_t state, favorite;
    if (!cache->bits) return MARK_EMPTY;
    c = view_status(cache->slot);
    favorite = c->favorite ? MARK_FAVORITE : 0;
    if ((cache->look & 1) && c->trust == TRUST_REQUEST) return favorite | MARK_REQUEST;
    state = c->trust == TRUST_BLOCKED ? MARK_BLOCKED : c->online ? c->state : MARK_OFFLINE;
    return favorite | state | ((cache->look & 5) == 5 ? MARK_UNREAD : 0);
}

static void draw_lobby_marker(uint8_t row, const LobbyRow *cache) __z88dk_callee
{
    static const uint8_t unread[] = {112, 168, 136, 112, 0, 0};
    static const uint8_t cross[] = {136, 80, 32, 80, 136, 0};
    static const uint8_t inks[] = {4, 6, 2, 7};
    uint8_t mark = cache->state, state = mark & 7, attr = cache->attr;
    uint8_t mono = current_theme == 2 || current_theme == 4;
    const uint8_t *shape = 0;
    if (state == MARK_BLOCKED) shape = cross;
    else if (state == MARK_REQUEST) shape = question;
    else if (state < MARK_EMPTY)
        shape = mono_presence[(mark & MARK_FAVORITE) != 0][state];
    if (state < MARK_EMPTY && (mark & MARK_UNREAD)) shape = unread;
    if (!mono) {
        const ContactProfile *c;
        uint8_t ink;
        /* A blinking request keeps the ink of the underlying presence. */
        if (state == MARK_REQUEST) {
            c = view_status(cache->slot);
            state = c->online ? c->state : MARK_OFFLINE;
        }
        ink = palette->ink[state < MARK_OFFLINE ? inks[state] : 7];
        if ((cache->look & 2) && cache->bits) {
            if ((ink & 7) != ((attr >> 3) & 7)) attr = (attr & 0xF8u) | (ink & 7);
        } else attr = ink;
    }
    icon(row, 24, shape, attr);
}

/* Keep the 18-byte row cache in IX across the read-only view calls. */
#include <stddef.h>
OUIJA_STATIC_ASSERT(row_cache_layout, sizeof(LobbyRow) == 18 && offsetof(LobbyRow, state) == 12 &&
    offsetof(LobbyRow, attr) == 13 && offsetof(LobbyRow, slot) == 14 && offsetof(LobbyRow, names) == 15 &&
    offsetof(LobbyRow, bits) == 16 && offsetof(LobbyRow, look) == 17 && offsetof(AppView, selected) == 1);
OUIJA_STATIC_ASSERT(row_selection_ink, offsetof(Palette, selection) == 10 && offsetof(Palette, ink) == 0);
OUIJA_STATIC_ASSERT(row_headings, LOBBY_CONNECTED == 128 && LOBBY_GROUPS == 4);

static uint8_t lobby_activity(uint8_t slot) __z88dk_fastcall
{
    if (view_chat(slot)->unread) return 12 + blink_on;
    if (view_asking(slot)) return 8 + blink_on;
    return 0;
}

/* Callee arguments pack index and slot into one word. Return one when the name
   used this frame's reading/painting budget, including an invalidated blank. */
static uint8_t draw_row(uint8_t index, uint8_t slot) __naked __z88dk_callee
{
    (void)index; (void)slot;
    __asm
        pop hl
        pop de                  ; D = slot; E = index, then screen row
        push hl
        push ix
        ld l,e
        ld h,0
        add hl,hl
        ld c,l
        ld b,h
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,bc               ; index * 18
        ld bc,_lobby_cache
        add hl,bc
        push hl
        pop ix
        ld a,e
        add a,5
        ld e,a
        push de
        call _view_names
        pop de
        ld b,l                  ; B = name generation, C = facts
        ld c,0
        ld a,d
        cp 128
        jr c,dr_contact
        cp 132
        jr nc,dr_plain

        ld hl,(_palette)
        ld a,l
        add a,5
        ld l,a
        jr nc,dr_heading_attr
        inc h
    dr_heading_attr:
        ld a,(hl)
        ld (ix+15),b
        ld (ix+16),c
        ld (ix+17),c
        ld b,a
        ld a,(ix+14)
        cp d
        jr nz,dr_heading_draw
        ld a,(ix+13)
        cp b
        jr nz,dr_heading_draw
        jr dr_empty_return
    dr_heading_draw:
        ld (ix+13),b
        ld (ix+14),d
        res 7,d                 ; group number (128..131)
        push de
        call _draw_heading
    dr_empty_return:
        ld l,0
        pop ix
        ret

    dr_contact:
        push de
        push bc
        ld l,d
        call _view_bits
        ld a,l
        pop bc
        pop de
        ld c,a
        or a
        jr z,dr_plain
        push de
        push bc
        ld l,d
        call _lobby_activity
        pop bc
        pop de
        jr dr_selection
    dr_plain:
        ld l,0
    dr_selection:
        ld a,(_view_facts+1)
        cp d
        jr nz,dr_look
        set 1,l
    dr_look:
        ld h,l                  ; H = appearance, L = whether to reread the name
        ld a,(ix+14)
        cp d
        jr nz,dr_new_slot
        ld a,(ix+15)
        cp b
        jr nz,dr_name_due
        ld l,0
        ld a,(ix+16)
        cp c
        jr nz,dr_check_name
        ld a,(ix+17)
        cp h
        jr z,dr_empty_return
    dr_check_name:
        ld a,(ix+0)
        inc a
        jr nz,dr_update
        jr dr_name_due
    dr_new_slot:
        ld (ix+12),255          ; marker invalid
        cp 128
        jr c,dr_name_due
        push hl                 ; headings have no cached name pixels
        push bc
        push ix
        pop hl
        ld b,12
    dr_invalidate:
        ld (hl),255
        inc hl
        djnz dr_invalidate
        pop bc
        pop hl
    dr_name_due:
        ld l,1
    dr_update:
        ld (ix+14),d
        ld (ix+15),b
        ld (ix+16),c
        ld (ix+17),h
        ld b,l                  ; frame budget result
        ld a,c
        or a
        ld c,7                  ; normal text
        jr z,dr_paper
        bit 1,h
        jr z,dr_paper
        ld c,10                 ; selected text
    dr_paper:
        ld hl,(_palette)
        ld a,l
        add a,c
        ld l,a
        jr nc,dr_paper_attr
        inc h
    dr_paper_attr:
        ld a,(hl)
        cp (ix+13)
        jr z,dr_paint
        ld (ix+13),a
        ld (ix+12),255
        ld a,e                  ; seven lobby attribute cells, starting at column 24
        rrca
        rrca
        rrca
        ld l,a
        and 3
        add a,0x58
        ld h,a
        ld a,l
        and 0xe0
        or 24
        ld l,a
        ld a,(ix+13)
        ld c,7
    dr_fill:
        ld (hl),a
        inc l
        dec c
        jr nz,dr_fill
    dr_paint:
        push bc
        push de
        ld a,b
        or a
        jr z,dr_marker
        push ix
        ld a,e
        push af
        inc sp
        call _draw_lobby_name
    dr_marker:
        push ix
        pop hl
        call _lobby_marker
        pop de
        ld a,l
        cp (ix+12)
        jr z,dr_done
        ld (ix+12),a
        push ix
        ld a,e
        push af
        inc sp
        call _draw_lobby_marker
    dr_done:
        pop bc
        ld l,b
        pop ix
        ret
    __endasm;
}


static const uint8_t arrow_up[] = {0, 0x10, 0x38, 0x7C, 0, 0};
static const uint8_t arrow_down[] = {0, 0x3E, 0x1C, 0x08, 0, 0};

static void draw_lobby_arrows(void)
{
    uint8_t arrows = (lobby_top != 0) | ((lobby_top < lobby_last_top) << 1);
    if (arrows != lobby_arrows) {
        icon(18, 24, arrows & 1 ? arrow_up : 0, palette->contacts_bar);
        icon(18, 30, arrows & 2 ? arrow_down : 0, palette->contacts_bar);
        lobby_arrows = arrows;
    }
}

static void draw_lobby_count(void)
{
    uint8_t all = view_count(), listed = view_listed(), index, cell;
    uint8_t visible = listed - lobby_top;
    char count[9] = "(00/00) ";
    if (visible > LOBBY_ROWS) visible = LOBBY_ROWS;
    /* "(12/64)" or, from 100 rows, "(12/128)": MAX_CONTACTS stays below 200. */
    cell = 0;
    for (index = 0; index < visible; ++index) if (view_at(lobby_top + index) < MAX_CONTACTS) ++cell;
    two_digits(count + 1, cell);
    if (all < 100) two_digits(count + 4, all);
    else { count[4] = '1'; two_digits(count + 5, all - 100); count[7] = ')'; }
    if (memcmp(count, count_cache, 8)) {
        changed_ikkle(18, 51, count, 8, palette->contacts_bar, count_cache);
        /* Ikkle advances in 4px steps: 32px start centred at column 51; 28px need a 2px shift. */
        if (all < 100) lobby_count_shift();
    }
    lobby_last_top = listed - visible;
    draw_lobby_arrows();
}

static void draw_lobby(uint8_t names) __z88dk_fastcall
{
    uint8_t index, listed, rank;
    listed = view_listed();
    rank = view_rank(S->selected);
    if (listed <= LOBBY_ROWS) lobby_top = 0;
    else {
        if (lobby_top > listed - LOBBY_ROWS) lobby_top = listed - LOBBY_ROWS;
        if (rank != 255) {
            if (rank < lobby_top) lobby_top = rank;
            else if (rank >= lobby_top + LOBBY_ROWS) lobby_top = rank - LOBBY_ROWS + 1;
            if (rank == lobby_top && rank && view_at(rank - 1) >= MAX_CONTACTS) --lobby_top;
        }
    }
    /* At most LOBBY_NAMES names a frame: a page or a list that shifts finishes over the next
       frames from ui_tick, which resumes at the first row not drawn, and the keys keep their
       frame. */
    if (lobby_top != lobby_drawn_top) lobby_from = 0;
    lobby_drawn_top = lobby_top; lobby_selected = S->selected; lobby_order = view_order();
    lobby_pending = 0;
    for (index = lobby_from; index < LOBBY_ROWS; ++index) {
        if (!names) { lobby_pending = 1; break; }
        names -= draw_row(index, view_at(lobby_top + index));
    }
    lobby_from = lobby_pending ? index : 0;
    draw_lobby_count();
}

/* The cursor moved and nothing else did: inside the same window only its old and new rows
   change paper. One row past either edge scrolls the panel's pixels by a row and draws the row
   that enters. Anything else (a page, a new order or names, rows still pending) takes the whole
   lobby. */
static void draw_cursor(void)
{
    uint8_t old, up, rank = view_rank(S->selected), edge = rank;
    if (lobby_pending || view_order() != lobby_order || view_names() != lobby_cache[0].names || rank == 255)
        goto whole;
    if (rank && rank <= lobby_top && view_at(rank - 1) >= MAX_CONTACTS) --edge;
    if (edge < lobby_top || rank >= lobby_top + LOBBY_ROWS) {
        up = rank >= lobby_top + LOBBY_ROWS;
        if ((up ? rank - (lobby_top + LOBBY_ROWS - 1u) : lobby_top - edge) > 2u) goto whole;
        do {
            scroll_lobby_pixels(up);
            memmove(lobby_cache + !up, lobby_cache + up, (LOBBY_ROWS - 1) * sizeof *lobby_cache);
            lobby_top += up ? 1 : 255;
            draw_row(up ? LOBBY_ROWS - 1 : 0, view_at(lobby_top + (up ? LOBBY_ROWS - 1 : 0)));
        } while (edge < lobby_top || rank >= lobby_top + LOBBY_ROWS);
        lobby_drawn_top = lobby_top;
    }
    old = view_rank(lobby_selected);
    if (old != 255 && old >= lobby_top && old < lobby_top + LOBBY_ROWS) draw_row(old - lobby_top, lobby_selected);
    draw_row(rank - lobby_top, S->selected);
    lobby_selected = S->selected;
    draw_lobby_count();
    return;
whole:
    lobby_from = 0; draw_lobby(LOBBY_NAMES);
}

static void chat_arrows(void)
{
    static uint8_t arrows;
    const ConversationState *c = !S->saved_list && S->open < MAX_CONTACTS ? view_chat(S->open) : 0;
    uint8_t bits = c ? (c->history_count > CHAT_ROWS + c->scroll) | ((c->scroll != 0) << 1) : 0;
    /* The frame clears them; ui_render invalidates this cache on a full draw. */
    if (bits != arrows || context_cache[11] == (char)255) {
        icon(18, 20, bits & 1 ? arrow_up : 0, palette->chat_bar);
        icon(18, 21, bits & 2 ? arrow_down : 0, palette->chat_bar);
        arrows = bits;
    }
}

/* One row is formatted and painted synchronously. A one-byte ACK marker reuses
   its cached body, so updating delivery status never reads the history file. */
OUIJA_STATIC_ASSERT(chat_format_width, CHAT_WIDTH == 40 && ROW_FIRST_CELLS == 38 && ROW_LABEL_MAX == 12);
static uint8_t format_chat(const char *line, const char *name, const char *cache) __naked __z88dk_callee
{
    (void)line; (void)name; (void)cache;
    __asm
        pop af                      ; return
        pop hl                      ; stored row
        pop de                      ; label
        pop bc                      ; cache
        push af
        push bc
        push hl
        ld a,(hl)
        ld b,12
        ld c,60                     ; received '<'
        cp 62                       ; ROW_IN_FIRST
        jr nz,cf_outgoing
        inc hl
        ld a,(hl)
        or a
        jr z,cf_prefix
        inc hl
        ld b,38                     ; space left for name against a historical row
    cf_measure:
        ld a,(hl)
        or a
        jr z,cf_clip
        inc hl
        djnz cf_measure
    cf_clip:
        ld a,b
        cp 12
        jr c,cf_prefix
        ld b,12
        jr cf_prefix
    cf_outgoing:
        ld c,a
        cp 63                       ; pending '?'
        jr z,cf_prefix
        cp 33                       ; failed '!'
        jr z,cf_prefix
        ld c,62                     ; acknowledged '>'
        cp 43                       ; ROW_OUT_ACKED '+'
        jr z,cf_prefix
        ld de,_chat_text
        ld c,0
        cp 105                      ; incoming continuation 'i'
        jr z,cf_indent
        cp 111                      ; outgoing continuation 'o'
        jr nz,cf_body
    cf_indent:
        ld a,32
        ld (de),a
        inc de
        inc c
        jr cf_body
    cf_prefix:
        ld hl,_chat_text
        inc b
        jr cf_name_step
    cf_name:
        ld a,(de)
        or a
        jr z,cf_marker
        call cf_upper
        ld (hl),a
        inc hl
        inc de
    cf_name_step:
        djnz cf_name
    cf_marker:
        ld (hl),32
        inc hl
        ld (hl),c
        inc hl
        ld (hl),32
        inc hl
        ex de,hl                    ; DE = first body cell
        ld hl,_chat_text
        ld a,e
        sub l
        ld c,a                      ; body offset, <= 15
    cf_body:
        pop hl
        ld a,41
        sub c
        ld b,a                      ; body width
        ld a,(hl)
        or a
        jr z,cf_pad
        inc hl
        ld a,(hl)
        inc hl
        or a
        jr nz,cf_copy
        pop hl                      ; marker alone: keep previous body
        push bc
        ld b,0
        add hl,bc
        pop bc
        push bc
        ld c,b
        ld b,0
        ldir
        pop bc
        ld l,c
        ret
    cf_copy:
        ld a,(hl)
        or a
        jr z,cf_pad
        call cf_upper
        ld (de),a
        inc hl
        inc de
        djnz cf_copy
        jr cf_done
    cf_pad:
        ld a,32
    cf_space:
        ld (de),a
        inc de
        djnz cf_space
    cf_done:
        pop hl                      ; discard cached body pointer
        ld l,c
        ret
    cf_upper:
        cp 97
        ret c
        cp 123
        ret nc
        sub 32
        ret
    __endasm;
}

void ui_chat_row(uint8_t index, const char *row_text) __z88dk_callee
{
    const char *line, *name = ROW_SELF;
    char *cache;
    uint8_t kind, body, prefix, attr, prefix_attr, col, row, cells;
    uint8_t *attrs;
    if (index >= CHAT_ROWS) return;
    line = view_text(row_text);
    kind = line[0];
    if (kind == ROW_IN_FIRST && S->open < MAX_CONTACTS) name = view_peer(S->open)->name;
    cache = chat_cache[index];
    body = format_chat(line, name, cache);
    if (cache[42] != kind || memcmp(cache, chat_text, 41)) {
        row = 5 + index;
        cells = body > 1 ? (body + 1u) >> 1 : 0;
        attr = palette->ink[kind == ROW_OUT_NEXT || (cells && kind != ROW_IN_FIRST) ? 6 : 7];
        prefix_attr = palette->ink[kind == ROW_IN_FIRST ? 5 : 3];
        prefix = 0;
        if (cells) {
            prefix = cells * 2 - 1;
            changed_text(row, 3, chat_text, prefix, prefix_attr, cache);
        }
        changed_text(row, 3 + prefix, chat_text + prefix, 41 - prefix, attr, cache + prefix);
        attrs = (uint8_t *)(0x5801u + (uint16_t)row * 32u);
        for (col = 0; col < 21; ++col, ++attrs) {
            uint8_t desired = col < cells ? prefix_attr : attr;
            if (*attrs != desired) *attrs = desired;
        }
        cache[41] = body;
        cache[42] = kind;
    }
    chat_arrows();
}

#define SAVED_ROWS 8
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
    ui_chat_row(9, MSG_IF(S->saved_list == 1, SAVED_KEYS_FRIENDS, SAVED_KEYS_BLOCKED));
    ui_chat_row(10, MSG_IF(S->saved_list == 1, SAVED_TAB_BLOCKED, SAVED_TAB_FRIENDS));
    ui_chat_row(11, MSG(SAVED_BREAK));
}

static const char *welcome_line(uint8_t row) __z88dk_fastcall
{
    uint8_t ref;
    if (S->connected || !S->lobby_phase) return "";
    if (row == 7) ref = MESSAGE_WELCOME_CHECK + 1u - LOBBY_CHECKING + S->lobby_phase;
    else {
        row -= 2;
        if (row >= 3) return "";
        ref = MESSAGE_WELCOME_TITLE + 1u + row;
    }
    return (const char *)(uintptr_t)ref;
}

static void draw_chat(uint8_t first, uint8_t end) __z88dk_callee
{
    const ConversationState *c = S->open < MAX_CONTACTS ? view_chat(S->open) : 0;
    uint8_t count = c && c->scroll <= c->history_count ? c->history_count - c->scroll : 0;
    uint8_t start = count > CHAT_ROWS ? count - CHAT_ROWS : 0, i, r;
    const char *line;
    char dirty[2];
    if (S->saved_list) { draw_saved(); return; }
    dirty[0] = dirty_mark; dirty[1] = 0;
    for (i = first; i < end; ++i) {
        if (start + i < count) {
            r = start + i;
            if (dirty_row < HISTORY_ROWS) { if (r == dirty_row) ui_chat_row(i, dirty); continue; }
            line = view_history(S->open, r);
        } else if (dirty_row < HISTORY_ROWS) continue;
        else line = c ? "" : welcome_line(i);
        ui_chat_row(i, line ? line : MSG(HISTORY_MISSING));
    }
}

void ui_input_dirty(uint8_t spec) __z88dk_fastcall
{
    input_from = spec & 0x7Fu;
    input_to = (spec & 0x80u) ? (uint8_t)(input_from + 2u) : 0u;
}

void ui_chat_mark(uint8_t row, char marker) __z88dk_callee
{
    dirty_row = row;
    dirty_mark = marker;
    draw_chat(0, CHAT_ROWS);
    dirty_row = 255;
}

/* Restore only the frame's attribute plane; text and the input cursor keep their pixels. */
static void repaint_theme(void)
{
    uint8_t *cell;
    uint8_t attr, i, kind, prefix_cells;
    view_theme(current_theme);
    for (i = 0; i < CHAT_ROWS; ++i) {
        kind = chat_cache[i][42];
        attr = palette->ink[kind == ROW_OUT_ACKED || kind == ROW_OUT_PENDING ||
                            kind == ROW_OUT_FAILED || kind == ROW_OUT_NEXT ? 6 : 7];
        cell = (uint8_t *)(0x58A1u + (uint16_t)i * 32u);
        memset(cell, attr, 21);
        if (kind == ROW_IN_FIRST || kind == ROW_OUT_ACKED ||
            kind == ROW_OUT_PENDING || kind == ROW_OUT_FAILED) {
            prefix_cells = ((uint8_t)chat_cache[i][41] + 1u) >> 1;
            memset(cell, palette->ink[kind == ROW_IN_FIRST ? 5 : 3], prefix_cells);
        }
        lobby_cache[i].attr = lobby_cache[i].state = lobby_cache[i].look = 255;
    }
    memset((void *)0x5861, palette->chat_bar, 7); /* context: columns 3..14 */
    memset((void *)0x583A, palette->ink[5], 4);   /* status: columns 52..59 */
    status_led = 255;
    spectrum_render_menu();
    lobby_from = 0; draw_lobby(LOBBY_ROWS); draw_status();
}

/* The two editor rows have 58 and 60 cells. Derive their contents solely from the
   chat's draft and cursor, so returning to it reproduces the same viewport. */
static uint8_t input_length, input_caret;
static void paint_input(const char *draft, uint8_t length, uint8_t cursor) __naked __z88dk_callee
{
    (void)draft; (void)length; (void)cursor;
    __asm
        pop de
        pop hl                  ; draft
        pop bc                  ; C = length, B = cursor (bit 7 hides the caret)
        push de
        push ix
        ld a,b
        ld (_input_caret),a
        and 127
        cp c
        jr c,ei_cursor_ok
        ld a,c
    ei_cursor_ok:
        ld b,a
        ld e,0                  ; start index
        call ei_split
        ld d,a                  ; first row length
        call ei_fits
        jr c,ei_viewport
        push hl
        push bc
        ld a,c
        sub d
        sub 59
        call ei_shift
        call ei_fits
        jr nc,ei_tail
        pop af
        pop af
        jr ei_viewport
    ei_tail:
        pop bc
        pop hl
        ld a,c
        sub 59
        call ei_shift
    ei_viewport:
        push hl
        pop ix                  ; first visible byte of the draft
        ld a,c
        ld (_input_length),a
        ld a,(_input_caret)
        bit 7,a
        jr nz,ei_hidden
        ld a,b
        sub e
        call ei_cell_index
    ei_hidden:
        ld (_input_caret),a
        ld a,(_input_window)
        cp e
        jr nz,ei_all
        ld a,(_input_break)
        cp d
        jr nz,ei_all
        ld a,(_input_from)
        call ei_relative
        call ei_cell_index
        ld c,a
        ld a,(_input_to)
        or a
        jr z,ei_end
        call ei_relative
        cp d
        jr z,ei_bounds          ; exclusive end at the soft wrap
        call ei_cell_index
        cp 118
        jr c,ei_bounds
        jr ei_end
    ei_all:
        ld c,0
    ei_end:
        ld a,118
    ei_bounds:
        ld b,a                  ; exclusive end
        ld a,e
        ld (_input_window),a
        ld a,d
        ld (_input_break),a
        xor a
        ld (_input_from),a
        ld (_input_to),a
        ld a,b
        sub c
        jr z,ei_done
        jr c,ei_done
        ld b,a
        ld e,c
        ld d,0
        ld hl,_input_cache
        add hl,de
        ex de,hl                ; DE = next rendered cell in cache
    ei_cell:
        ld hl,_input_break
        ld a,c
        cp 58
        jr nc,ei_second
        cp (hl)
        jr nc,ei_blank          ; unused cells at the end of a word-wrapped row
        jr ei_glyph
    ei_second:
        sub 58
        add a,(hl)
    ei_glyph:
        ld l,a
        ld a,(_input_length)
        cp l
        jr z,ei_blank
        jr c,ei_blank
        ld h,0
        push de
        push ix
        pop de
        add hl,de
        ld a,(hl)
        pop de
        call cf_upper
        jr ei_mark
    ei_blank:
        ld a,32
    ei_mark:
        ld h,a
        ld a,(_input_caret)
        cp c
        ld a,h
        jr nz,ei_compare
        or 128
    ei_compare:
        ex de,hl
        cp (hl)
        jr z,ei_same
        ld (hl),a
        push hl
        push bc
        ld l,a
        ld a,c
        cp 58
        ld b,20
        jr c,ei_column
        sub 60                  ; cell 58 starts at column 2 on the second row
        inc b
    ei_column:
        add a,4
        ld (_g_ps64_col),a
        ld a,b
        ld (_g_ps64_y),a
        call _v40_editor_char
        pop bc
        pop hl
    ei_same:
        inc hl
        ex de,hl
        inc c
        djnz ei_cell
    ei_done:
        pop ix
        ret

    ei_relative:                ; clamp a logical draft offset to the viewport start
        sub e
        ret nc
        xor a
        ret
    ei_cell_index:              ; logical offset -> flat cell (58 cells before row 2)
        cp d
        ret c
        sub d
        add a,58
        ret
    ei_fits:
        ld a,b
        sub e
        sub d
        ret c
        cp 60
        ret
    ei_shift:                   ; move the viewport to offset A and wrap again
        ld e,a
        ld d,0
        add hl,de
        ld a,c
        sub e
        ld c,a
        call ei_split
        ld d,a
        ret
    ei_split:
        ld a,c
        cp 59
        ld a,58
        ret c
        push hl
        push bc
        ld bc,57
        add hl,bc
        ld a,32
        cpdr                    ; last separator at offsets 57..1
        ld a,58
        jr nz,ei_split_done
        ld a,c
        add a,2
    ei_split_done:
        pop bc
        pop hl
        ret
    __endasm;
}

static void draw_input(void)
{
    const ConversationState *c;
    g_ps64_attr = palette->ink[7];
    if (S->saved_list || S->open >= MAX_CONTACTS) { paint_input("", 0, 128); return; }
    c = view_chat(S->open);
    paint_input(view_draft(S->open), c->draft_len, c->cursor | (S->roster_focus ? 128u : 0u));
}

void ui_render(uint8_t flags) __z88dk_fastcall
{
    if ((flags & UI_THEME) && !(flags & UI_ALL)) repaint_theme();
    if (flags & UI_ALL) {
        view_frame();
        if (current_theme != 1) view_theme(current_theme);
        memset(chat_cache, 255, sizeof(chat_cache));
        memset(input_cache, 255, sizeof(input_cache));
        memset(lobby_cache, 255, sizeof(lobby_cache)); memset(context_cache, 255, sizeof(context_cache));
        memset(footer_cache, 255, sizeof(footer_cache)); memset(clock_cache, 255, sizeof(clock_cache));
        memset(status_cache, 255, sizeof(status_cache)); memset(count_cache, 255, sizeof(count_cache));
        idle_hint = 0;
        status_led = lobby_arrows = 255; input_from = input_to = input_break = 0;
        spectrum_render_menu();
        chat_arrows(); notice_text();
        flags |= UI_LOBBY | UI_INPUT | UI_STATUS;
    }
    /* A full redraw draws every name at once; any other at most LOBBY_NAMES a frame. */
    if (flags & UI_LOBBY) { lobby_from = 0; draw_lobby(flags & UI_ALL ? LOBBY_ROWS : LOBBY_NAMES); }
    else if (flags & UI_CURSOR) draw_cursor();
    if (flags & (UI_CHAT | UI_STATUS)) { chat_arrows(); draw_context(); }
    if (flags & (UI_CHAT | UI_ALL)) draw_chat(0, CHAT_ROWS);
    if (flags & UI_INPUT) draw_input();
    if (flags & UI_STATUS) draw_status();
    if ((flags & (UI_STATUS | UI_CHAT | UI_CURSOR | UI_LOBBY)) && !notif_timeout && !(ask_on & 1)) notice_text();
}

uint8_t ui_chat_room(uint8_t rows) __z88dk_fastcall
{
    uint8_t n = view_chat(S->open)->history_count;
    if (n > CHAT_ROWS) n = CHAT_ROWS;
    n += rows;
    if (n > CHAT_ROWS) { (void)scroll_main_zone(n - CHAT_ROWS); n = CHAT_ROWS; }
    return n - rows;
}

void ui_chat_scroll(uint8_t older) __z88dk_fastcall
{
    uint8_t row = scroll_main_zone(older ? 0 : 1);
    draw_chat(row, row + 1); chat_arrows(); draw_context();
}

void ui_boot_error(const char *reason) __z88dk_fastcall
{
    memset((void *)0x5000, 0, 2048); /* clear errors without overwriting the cold block */
    ikkle_draw(22, 0, reason, 71);
}

void ui_init(void)
{
    palette = v40_palettes; current_theme = 1; blink_ticks = input_window = input_break = lobby_top = 0; blink_on = 1;
    dirty_row = 255; input_from = input_to = 0;
    notif_timeout = notif_slide_len = notif_slide_pos = ask_on = idle_hint = 0; notif_buf[0] = 0;
    taboption_init(); ui_reset_cache(); zx_border(0);
}

/* Bit 1 marks a request, bit 0 makes a synchronous notice immediately readable. */
static void notify(const char *message, uint8_t flags) __z88dk_callee
{
    uint8_t request = flags & 2;
    message = view_text(message);
    if ((ask_on & 2) != request || strcmp(notif_buf, message)) {
        ask_on = (ask_on & 5) | request;
        strncpy(notif_buf, message, NOTICE_COLS); notif_buf[NOTICE_COLS] = 0;
        notif_slide_len = strlen(notif_buf); notif_slide_pos = 0; notif_timeout = 250;
    } else if (!(flags & 1)) return;
    if (flags & 1) notif_slide_pos = notif_slide_len;
    if (!(ask_on & 1)) notice_text();
}
void ui_notify(const char *message) __z88dk_fastcall { notify(message, 0); }
/* A synchronous cartridge operation can take several frames without a ui_tick. */
void ui_notify_now(const char *message) __z88dk_fastcall { notify(message, 1); }
void ui_request(const char *name) __z88dk_fastcall { notify(name, 2); }

void ui_tick(void)
{
    uint8_t i;
    taboption_tick();
    if (++blink_ticks == 25) {
        blink_ticks = 0; blink_on ^= 1;
        for (i = 0; i < LOBBY_ROWS; ++i) {
            uint8_t slot = lobby_cache[i].slot;
            /* look >= 8 marks a request or unread row in the displayed frame. */
            if (slot < MAX_CONTACTS && lobby_cache[i].look >= 8)
                draw_row(i, slot);
        }
    }
    if (lobby_pending) draw_lobby(LOBBY_NAMES);
    if (!notif_timeout) return;
    if (!--notif_timeout) {
        notif_buf[0] = 0; ask_on &= 5;
    } else if (notif_slide_pos < notif_slide_len) {
        notif_slide_pos += 6;
        if (notif_slide_pos > notif_slide_len) notif_slide_pos = notif_slide_len;
    } else return;
    /* A selected request keeps Y/N visible while the underlying notice ages. */
    if (!(ask_on & 1)) notice_text();
}

void ui_key(uint8_t key) __z88dk_fastcall
{
    if (key >= '1' && key <= '4' && current_theme != key - '0') {
        current_theme = key - '0'; palette = &v40_palettes[current_theme - 1];
        zx_border((palette->ink[0] >> 3) & 7); ui_render(UI_THEME);
    }
}
