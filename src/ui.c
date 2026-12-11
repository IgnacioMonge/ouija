/* OuijaZX v40 live UI; GPL-2.0-only. See THIRD_PARTY.md. */
#include "ui_internal.h"
#include "view.h"
#include "messages.h"
#include <string.h>
#include <stddef.h>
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
        ret
    __endasm;
}

/* The accepted v40 screen uses the same geometry for all four palettes. */
#define NOTICE_COLS 40 /* footer columns 3..42: 4 px before the chat border */
#define INPUT_VIEW DRAFT_MAX
OUIJA_STATIC_ASSERT(v40_chat_limits, CHAT_WIDTH == 40u && CHAT_ROWS == 12u);
OUIJA_STATIC_ASSERT(lobby_count_digits, MAX_CONTACTS < 200);
uint8_t current_theme = 1;
uint8_t g_ps64_y, g_ps64_col, g_ps64_attr;
static uint8_t input_from, input_to, dirty_row = 255;
static char dirty_mark[2]; /* [1] stays 0: the marker is a one-character line */
typedef struct { char name[12]; uint8_t state, attr, slot, names, bits, look; } LobbyRow;
static LobbyRow lobby_cache[LOBBY_ROWS];
typedef struct {
    char input[INPUT_VIEW];
    char footer[NOTICE_COLS];
    char clock[8];
    char context[27]; /* Two 12-character names and the three-cell Spectrum ampersand. */
    char status[8];
    char count[8];
} UiCache;
static UiCache ui_c;
#define input_cache (ui_c.input)
#define footer_cache (ui_c.footer)
#define clock_cache (ui_c.clock)
#define context_cache (ui_c.context)
#define status_cache (ui_c.status)
#define count_cache (ui_c.count)
OUIJA_STATIC_ASSERT(ui_cache_layout, offsetof(UiCache, input) == 0 && offsetof(UiCache, footer) == 118 &&
    offsetof(UiCache, clock) == 158 && offsetof(UiCache, context) == 166 && offsetof(UiCache, status) == 193 &&
    offsetof(UiCache, count) == 201 && sizeof(UiCache) == 209u);
OUIJA_STATIC_ASSERT(lobby_name_len, sizeof(((LobbyRow *)0)->name) == 12u);
static uint8_t input_break, blink_ticks, blink_on, caret_ticks, ask_on, status_led;
static char notif_buf[NOTICE_COLS + 1];
static uint8_t notif_slide_len, notif_slide_pos, notif_timeout, idle_hint; /* 250 ticks per notice */
static uint8_t lobby_top, lobby_last_top, lobby_arrows, lobby_pending, lobby_from, lobby_drawn_top, lobby_selected = 255, lobby_order;
static uint8_t lobby_lead = 255; /* heading drawn in row 4 above the window; 0 = blank, 255 = unknown */
#define LOBBY_NAMES 1u /* lobby names drawn per frame: one is about 30k T */
char ui_menu_labels[] = "STATUSONLINE AWAY  BUSY "
                        "USER  ADDFAVBLOCK FORGETCLOSE "
                        " VIEW  ALL   FAVS "
                        "THEME SPCTNXTERMNLCOMNDRALTOX "
                        " INFO  HELP ABOUT ";

static const Palette *palette;
#define S VIEW_APP /* the session facts, read-only */

/* td_put, for the ASM callers: HL = out, A = value. HL ends after the two characters; BC and
   DE are kept. Above 99 it writes two dashes. */
static void two_digits(void) __naked
{
    __asm
    td_put:
        cp 100
        jr c,td_tens
        ld (hl),0x2d
        inc hl
        ld (hl),0x2d
        inc hl
        ret
    td_tens:
        ld (hl),0x2f
    td_ten:
        inc (hl)
        sub 10
        jr nc,td_ten
        add a,0x3a
        inc hl
        ld (hl),a
        inc hl
        ret
    __endasm;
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
static const uint8_t bang[] = {0x60, 0x60, 0x60, 0x00, 0x60, 0};
static uint8_t notice_glyph; /* footer cell holding the request glyph; 0 = none */
static uint8_t question_ticks, notice_first_cell;
/* 40 columns end 4 px before the chat border (user decision 2026-12-07). A contextual hint
   ends in column 38 while the history arrows show in the last two cells; a notice or Y/N
   covers them. */
static uint8_t notice_width, arrow_bits;

/* Prepare the visible prefix or the answer keys, right-aligned to notice_width columns.
   A request reserves two half-cells for the glyph and its gap; return the whole cell
   holding the first of them, so only spaces share the glyph's cell (0: no glyph). */
static uint8_t compose_notice(const char *keys) __naked __z88dk_fastcall
{
    (void)keys;
    __asm
        call notice_select          ; DE = the NUL, C = request flag
        ld hl,_chat_text
        ld a,(_notice_width)
        add a,l
        ld l,a
        adc a,h
        sub l
        ld h,a                      ; HL = the right end
        push hl
        or a
        sbc hl,de
        ld b,l                      ; B = leading spaces
        ld a,(_notice_width)
        inc a
        sub l                       ; A = text and NUL
        ex de,hl
        pop de
        push bc
        ld c,a
        ld b,0
        lddr                        ; top down: the move is to the right
        pop bc
        ld a,b
        add a,3
        rra                         ; (3 + pad) / 2, the glyph cell
        ld (_notice_first_cell),a   ; on a question this is its first text cell
        dec c
        inc c
        jr nz,notice_cell
        xor a
    notice_cell:
        ld l,a
        ld a,b
        or a
        ret z
        ld a,32
    notice_pad:
        ld (de),a
        dec de
        djnz notice_pad
        ret
    notice_select:
        ld de,_chat_text
        ld a,(_ask_on)
        rrca
        ld bc,0x2800                ; questions use all 40 columns
        jr c,notice_count
        ld a,(_notif_timeout)
        or a
        jr nz,ns_active
        ld a,(_notice_width)
        ld b,a                      ; idle hints fit within notice_width
        jr notice_count
    ns_active:
        ld a,(_notif_slide_pos)
        ld b,a                      ; the slide grows the prefix shown
        ld hl,_notif_buf
        ld a,(_ask_on)
        and 2
        ld c,a
        jr z,notice_count
        ld a,32
        ld (de),a
        inc de
        ld (de),a
        inc de
        ld a,b
        cp 39
        jr c,notice_count
        ld b,38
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
        ret
    __endasm;
}

/* Copy at most 12 uppercase characters from src into chat_text (NUL-terminated). */
static void copy_upper12(const char *src) __naked __z88dk_fastcall
{
    (void)src;
    __asm
        ld de, _chat_text
        ld b, 12
        jr notice_copy
        defc _input_cache = _ui_c + 0
        defc _footer_cache = _ui_c + 118
        defc _clock_cache = _ui_c + 158
        defc _context_cache = _ui_c + 166
        defc _status_cache = _ui_c + 193
        defc _count_cache = _ui_c + 201
    __endasm;
}

static void paint_arrows(uint8_t col_up, uint8_t col_dn, uint8_t bits, uint8_t attr) __z88dk_callee;

OUIJA_STATIC_ASSERT(notice_refs, UI_ASK_DISCONNECT == 5 && MESSAGE_CONFIRM_DISCONNECT + 1u == 27 &&
    MESSAGE_ASK + 1u == 0x35 && MESSAGE_UNSAVED_SETTINGS + 1u == 0x44 &&
    MESSAGE_IDLE_OFFLINE + 1u == 0x53 && MESSAGE_IDLE_WAIT + 1u == 0x54 && MESSAGE_IDLE_EMPTY + 1u == 0x55 &&
    MESSAGE_IDLE_LOBBY + 1u == 0x56 && MESSAGE_IDLE_CHAT + 1u == 0x57 && MESSAGE_IDLE_SELECT + 1u == 0x58 &&
    PANEL_SETTINGS == 5 && LOBBY_RETRYING == 4 && offsetof(AppView, roster_focus) == 10 &&
    offsetof(AppView, cfg_dirty) == 15 && NOTICE_COLS == 40 && offsetof(UiCache, footer) == 118);
/* The footer line: the request question, the notice in flight (reference 0) or the hint for
   the current focus. A hint already shown returns at once. */
static void notice_text(void) __naked
{
    __asm
        ld a,(_ask_on)
        bit 2,a
        ld c,27                     ; the disconnect question
        jr nz,nt_show
        rrca
        ld c,0x35                   ; the request question
        jr c,nt_show
        ld a,(_notif_timeout)
        or a
        ld c,0
        jr nz,nt_show
        ld hl,_view_facts+3         ; panel
        ld a,(hl)
        cp 5
        jr c,nt_idle
        ld a,(_view_facts+15)
        or a
        ld c,0x44                   ; unsaved settings
        jr nz,nt_hint
    nt_idle:
        ld a,(_view_facts+9)
        ld b,a                      ; B = lobby phase
        ld a,(_view_facts)
        or a
        jr nz,nt_online
        ld c,0x53                   ; offline
        ld a,b
        or a
        jr z,nt_hint
        inc c                       ; connecting
        jr nt_hint
    nt_online:
        ld a,(_view_facts+1)
        cp 128
        jr c,nt_row
        ld c,0x55                   ; empty lobby
        ld a,b
        cp 4
        jr nz,nt_hint
        dec c                       ; retrying
        jr nt_hint
    nt_row:
        ld c,0x58                   ; choosing a row
        ld a,(_view_facts+10)
        or a
        jr nz,nt_hint
        ld c,0x56                   ; lobby
        ld a,(_view_facts+1)
        ld b,a
        ld a,(_view_facts+2)
        cp b
        jr nz,nt_hint
        ld a,(hl)
        or a
        jr nz,nt_hint
        inc c                       ; the open chat
    nt_hint:
        ld a,(_idle_hint)
        cp c
        ret z
    nt_show:
        ld a,c
        ld (_idle_hint),a
        push bc
        ld b,40
        ld a,(_arrow_bits)
        or a
        jr z,nt_width
        ld a,(_notif_timeout)
        or a
        jr nz,nt_width
        ld a,(_ask_on)
        rrca
        jr c,nt_width
        ld b,36                     ; a hint leaves two cells to the scroll arrows
    nt_width:
        ld hl,_notice_width
        ld a,b
        cp (hl)
        jr z,nt_text
        ld (hl),a
        ld b,20                     ; clear the arrow cells; the text there is drawn again
        call nt_blank
        ld b,21
        call nt_blank
        ld hl,0xffff
        ld (_ui_c+154),hl
        ld (_ui_c+156),hl
    nt_text:
        pop hl
        ld h,0
        call _view_text
        call _compose_notice
        push hl                     ; L = cell of the request glyph, 0 for none
        ld a,(_notice_width)
        ld e,a
        ld d,0
        ld hl,_chat_text
        add hl,de
        ld a,40
        sub e
        ld b,a
        ld a,0x20
        call rt_fill
        ld (hl),0
        pop bc
        ld a,(_notice_glyph)
        or a
        jr z,nt_draw
        cp c
        jr z,nt_draw
        push bc                     ; Ikkle spaces keep the top scanline of the glyph: clear its
        ld b,a                      ; old cell and force a repaint
        call nt_blank
        pop bc
        ld a,255
        ld (_ui_c+118),a
    nt_draw:
        push bc
        ld hl,_ui_c+118
        push hl
        ld a,8
        call rt_ink
        ld h,a
        ld l,40
        push hl
        ld hl,_chat_text
        push hl
        ld hl,0x0312                ; row 18, column 3
        push hl
        call _changed_ikkle
        pop bc
        ld a,c
        ld (_notice_glyph),a
        or a
        jr z,nt_arrows
        ld a,(_blink_on)
        or a
        jr z,nt_arrows
        ld b,c
        ld de,_bang
        call nt_icon
    nt_arrows:
        ld a,(_notice_width)
        cp 40
        jp nc,qs_light
        ld a,8
        call rt_ink
        push af
        inc sp
        ld a,(_arrow_bits)
        ld d,a
        ld e,21
        push de
        ld a,20
        push af
        inc sp
        call _paint_arrows
        ret
    nt_blank:
        ld de,0
    nt_icon:                        ; footer cell B takes shape DE in the chat bar colours
        ld a,8
        call rt_ink
        push af
        inc sp
        push de
        ld c,18
        push bc
        call _icon
        ret

    qs_light:
        ld a,(_ask_on)
        rrca
        ret nc
        ld a,(_current_theme)
        cp 4
        ld c,7                      ; white on SPCTNX, TERMNL and COMNDR
        jr nz,qs_ink
        ld c,0                      ; black on the white ALTOX lettering
    qs_ink:
        ld a,8
        call rt_ink
        and 0xf8                    ; keep paper and brightness
        or c
        jr qs_write
    qs_restore:
        ld a,8
        call rt_ink                 ; normal footer attribute
    qs_write:
        ld c,a
        call qs_position
        ret nc                      ; pause after the last letter
        ld l,a
        ld h,0x5a
        ld (hl),c
        ret
    qs_position:
        ld a,(_question_ticks)
        rrca
        and 63                      ; two frames per cell, 128 frames per cycle
        ld hl,_notice_first_cell
        add a,(hl)
        add a,0x40                  ; attribute row 18 at $5A40
        cp 0x56                     ; carry while the highlight is on the text
        ret
    __endasm;
}

/* Bit 0 pins a question, bit 2 selects DISCNT. Bit 1 belongs to the notice behind it. */
void ui_ask(uint8_t question) __naked __z88dk_fastcall
{
    (void)question;
    __asm
        ld a,l
        or a
        push hl
        call nz,_taboption_hide
        pop hl
        ld a,(_ask_on)
        ld h,a
        and 5
        cp l
        ret z
        push hl
        bit 0,h
        call nz,qs_restore          ; the next notice can contain exactly the same text
        pop hl
        ld a,h
        and 2
        or l
        ld (_ask_on),a
        xor a                       ; start at the first letter
        ld (_question_ticks),a
        call _draw_input
        jp _notice_text
    __endasm;
}

OUIJA_STATIC_ASSERT(menu_rail_inks, offsetof(Palette, ink) == 0 && offsetof(Palette, chat_bar) == 8);
/* The 32 attributes of the rail are composed on the stack. The focus ink is the bar's paper: its
   top and bottom lines keep the bar continuous (user decision 2026-12-07), so the focused label
   shares that colour. Hide before restoring the labels; reveal only the completed rail. */
void spectrum_render_menu(void) __naked
{
    __asm
        ld hl,-32
        add hl,sp
        ld sp,hl                    ; attrs
        ld a,(_ui_menu_visible)
        or a
        jr nz,sm_which
        ld hl,(_palette)
        ld a,(hl)                   ; ink 0 hides the rail
        ld hl,0x5AE0
        ld b,32
        call rt_fill
        jr sm_none
    sm_which:                       ; the reference attributes are theme 1 alone
        ld a,(_current_theme)
        dec a
        jr nz,sm_none
        ld h,a
        ld l,a
        add hl,sp
        jr sm_view
    sm_none:
        ld hl,0
    sm_view:
        call _view_menu
        xor a                       ; the old focus box lines: scans 0 and 7 of row 23
        ld hl,0x50E1
        ld b,30
        call rt_fill
        ld hl,0x57E1
        ld b,30
        call rt_fill
        ld a,(_ui_menu_visible)
        or a
        jr z,sm_out
        ld a,8
        call rt_ink
        ld e,a                      ; E = the bar
        ld a,(_ui_menu_focus)
        ld c,a
        add a,a
        add a,a
        add a,c
        ld c,a                      ; C = first cell of the focused label, less one
        ld hl,1
        add hl,sp
        ld a,(_current_theme)
        dec a
        jr nz,sm_plain
        or c                        ; the reference has STATUS selected: remove its focus
        jr z,sm_focus
        ld a,e
        ld b,5
        call rt_fill
        jr sm_focus
    sm_plain:
        push hl
        ld a,5
        call rt_ink
        pop hl
        dec hl
        ld (hl),a                   ; both ends take ink 5
        inc hl
        ld d,a
        ld a,e
        ld b,30
        call rt_fill
        ld (hl),d
    sm_focus:
        ld hl,1
        add hl,sp
        ld b,0
        add hl,bc
        ld a,e                      ; the bar with ink and paper exchanged
        and 0xC0
        ld d,a
        ld a,e
        and 7
        rlca
        rlca
        rlca
        or d
        ld d,a
        ld a,e
        rrca
        rrca
        rrca
        and 7
        or d
        ld b,5
        call rt_fill
        push bc
        call _v40_menu_action
        ld hl,2
        add hl,sp
        ld de,0x5AE0
        ld bc,32
        ldir
        pop bc
        ld hl,0x50E1
        add hl,bc                   ; B is 0 after rt_fill
        ld a,255
        ld b,5
        call rt_fill
        ld de,0x06FB                ; the same five cells of scan 7
        add hl,de
        ld b,5
        call rt_fill
    sm_out:
        ld hl,32
        add hl,sp
        ld sp,hl
        ret
    __endasm;
}

/* taboption_key numbers options in tab order: STATUS 1..3, USER 4..7, VIEW 8..9, THEME 10..13,
   the direct CONFIG tab and INFO's HELP and ABOUT. Only the four themes are resolved here. */
#define TAB_THEME_FIRST 10u
#define TAB_THEMES 4u
OUIJA_STATIC_ASSERT(menu_status, UI_ACTION_STATE_ONLINE == 1 && UI_ACTION_STATE_BUSY == 3);
OUIJA_STATIC_ASSERT(menu_user, UI_ACTION_FAVORITE == 4 && UI_ACTION_VIEW_FAVS == TAB_THEME_FIRST - 1u);
OUIJA_STATIC_ASSERT(menu_direct, UI_ACTION_CONFIG == TAB_THEME_FIRST && UI_ACTION_ABOUT == 12);

uint8_t ui_theme(void) { return current_theme; }
uint8_t ui_menu_shown(void) __naked
{
    __asm
        ld hl,(_ui_menu_visible)    ; L is the answer
        ret
    __endasm;
}
void ui_menu_hide(void) __naked
{
    __asm
        ld a,(_ui_menu_visible)
        or a
        ret z
        call _taboption_hide
        jp _draw_input
    __endasm;
}

/* The cursor keys and their digits, each with the code taboption_key takes: up, down, left, right. */
static const uint8_t menu_keys[] = {11, 0x81, '7', 0x81, 10, 0x82, '6', 0x82, 8, 0x83, '5', 0x83, 9, 0x84, '8', 0x84};
OUIJA_STATIC_ASSERT(menu_key_answers, UI_MENU_NONE == 0 && UI_MENU_CONSUMED == 255 && TAB_THEME_FIRST == 10 &&
    TAB_THEMES == 4 && sizeof menu_keys == 16);
uint8_t ui_menu_key(uint8_t key) __naked __z88dk_fastcall
{
    (void)key;
    __asm
        ld a,l
        cp 7
        jr nz,mk_other
        ld l,0x90
        call _taboption_key
    mk_input:
        call _draw_input
    mk_used:
        ld l,255
        ret
    mk_other:
        ld a,(_ui_menu_visible)
        or a
        jr nz,mk_open
        ld l,a
        ret
    mk_open:
        ld a,l
        cp 0x20
        push hl
        call z,_ui_consume_confirmation
        pop hl
        ld a,l
        cp 3
        jr z,mk_hide
        cp 27
        jr z,mk_hide
        ld hl,_menu_keys
        ld b,8
    mk_scan:
        cp (hl)
        inc hl
        jr z,mk_found
        inc hl
        djnz mk_scan
        jr mk_send
    mk_found:
        ld a,(hl)
    mk_send:
        ld l,a
        call _taboption_key
        ld a,l
        or a
        jr z,mk_used
        push af
        call _draw_input
        pop af
        cp 10
        jr c,mk_act
        cp 14
        jr c,mk_theme
        sub 4                       ; the actions after the themes
    mk_act:
        ld l,a
        ret
    mk_theme:
        add a,0x27                  ; 10..13 are the keys 1..4
        ld l,a
        call _ui_key
        jr mk_used
    mk_hide:
        call _taboption_hide
        jr mk_input
    __endasm;
}

static const char context_titles[6][9] = {"FRIENDS", "BLOCKED", "HELP", "ABOUT", "SETTINGS", "SOUNDS"};
OUIJA_STATIC_ASSERT(context_refs, PANEL_SOUNDS == 6 && sizeof context_titles == 54 && MAX_CONTACTS == 128 &&
    offsetof(AppView, open) == 2 && offsetof(AppView, saved_list) == 3 && offsetof(ContactProfile, name) == 2 &&
    offsetof(UiCache, context) == 166 && sizeof(((UiCache *)0)->context) == 27 && sizeof chat_text >= 28);
/* Panel title, local name in the lobby, or both names in the open chat. */
static void draw_context(void) __naked
{
    __asm
        ld a,(_view_facts+3)
        or a
        jr z,dx_names
        cp 7
        jr nc,dx_empty
        dec a
        ld l,a
        add a,a
        add a,a
        add a,a
        add a,l                     ; nine bytes a title
        ld l,a
        ld h,0
        ld de,_context_titles
        add hl,de
        jr dx_draw
    dx_empty:
        ld hl,_dirty_mark+1
    dx_draw:
        call _copy_upper12
        jr dx_paint
    dx_names:
        call _view_name
        call _copy_upper12          ; DE points at the terminating NUL
        ld a,(_view_facts+2)
        cp 128
        jr nc,dx_paint
        ld l,a
        ld a,131                    ; three adjacent cells form the ROM ampersand
        ld (de),a
        inc de
        inc a
        ld (de),a
        inc de
        inc a
        ld (de),a
        inc de
        push de
        call _view_peer_label
        pop de
        ld b,12
        call notice_copy
    dx_paint:
        ld hl,_context_cache
        push hl
        ld a,8
        call rt_ink
        ld h,a
        ld l,27
        push hl
        ld hl,_chat_text
        push hl
        ld hl,0x0203                ; row 3, column 2
        push hl
        call _changed_text
        ret
    __endasm;
}

OUIJA_STATIC_ASSERT(status_refs, MESSAGE_HEADER_PRESENCE + 1u == 0x59 &&
    offsetof(AppView, connected) == 0 && offsetof(AppView, clock_valid) == 5 &&
    offsetof(AppView, clock_hour) == 6 && offsetof(AppView, clock_minute) == 7 && offsetof(AppView, clock_second) == 8 && LOBBY_NAMES == 1);
/* State 0..2 presence, 3 offline; the connection steps are welcome lines, not states (user
   decision 2026-12-08). The LED is a solid square in the colour themes; the mono themes tell
   offline apart by its shape. */
static void draw_status(void) __naked
{
    __asm
        ld a,(_view_facts)
        or a
        ld a,3
        jr z,ds_state
        call _view_local_state
        ld a,l
    ds_state:
        ld hl,_status_led
        cp (hl)
        jr z,ds_clock
        ld (hl),a
        ld c,a                      ; C = state
        push bc
        ld hl,0x59                  ; presence labels
        call _view_text
        pop bc
        push bc
        ld a,c
        and 3
        add a,a
        add a,a
        add a,a
        ld e,a
        ld d,0
        add hl,de
        ex de,hl                    ; DE = this state among four 8-character labels
        ld a,52
        ld (_g_ps64_col),a
        ld a,1
        ld (_g_ps64_y),a
        ld a,5
        call rt_ink
        ld (_g_ps64_attr),a
        ld hl,_status_cache
        push hl
        push de
        call _v40_header_text
        pop bc
        ld b,0
        ld hl,ds_inks
        add hl,bc
        ld a,(hl)
        call rt_ink
        push af
        inc sp                      ; attribute
        ld hl,ds_leds
        ld a,(_current_theme)
        cp 2
        jr z,ds_mono
        cp 4
        jr nz,ds_led
    ds_mono:
        ld hl,ds_shape
        add hl,bc
        ld c,(hl)
        ld hl,ds_leds
        add hl,bc
    ds_led:
        push hl
        ld hl,0x1e01                ; row 1, cell 30
        push hl
        call _icon
    ds_clock:
        ld hl,_chat_text
        ld de,_view_facts+5
        ld b,3
    ds_field:
        inc de
        ld a,(_view_facts+5)        ; without a valid clock every field is two dashes
        or a
        ld a,255
        jr z,ds_digits
        ld a,(de)
    ds_digits:
        call td_put
        ld (hl),0x3a
        inc hl
        djnz ds_field
        ld a,54
        ld (_g_ps64_col),a
        ld a,2
        ld (_g_ps64_y),a
        ld a,7
        call rt_ink
        ld (_g_ps64_attr),a
        ld hl,_ui_c+158             ; clock cache
        push hl
        ld hl,_chat_text
        push hl
        call _v40_header_text
        ret
    ds_inks:
        defb 4,6,2,7                ; palette ink by state
    ds_shape:
        defb 0,0,0,6                ; mono LED by state, as an offset into ds_leds
    ds_leds:
        defb 0x3c,0x3c,0x3c,0x3c,0,0 ; connected, and every state in the colour themes
        defb 0x3c,0x24,0x24,0x3c,0,0 ; offline: hollow square
    __endasm;
}

static const char heading_labels[5][10] = {"CONNECTED", "FAVORITES", "LOBBY", "BLOCKED", "REQUESTS"};
/* Rule width in 4 px halves: it starts 4 px after the label, so even lengths end mid-cell. */
static const uint8_t heading_halves[] = {4, 4, 8, 6, 5};
OUIJA_STATIC_ASSERT(heading_tables, sizeof heading_labels == 50 && sizeof heading_halves == LOBBY_GROUPS);
static void draw_heading(uint8_t row, uint8_t group) __naked __z88dk_callee
{
    (void)row; (void)group;
    __asm
        pop hl
        pop bc                      ; C = row, B = group
        push hl
        push bc
        ld e,b
        ld d,0
        ld hl,_heading_halves
        add hl,de
        ld b,(hl)
        ld a,5
        call rt_ink
        push af                     ; the ink, for the label
        push af
        inc sp
        push bc                     ; row, halves
        call _lobby_heading_rule
        pop af
        pop de                      ; E = row, D = group
        push af
        inc sp
        ld a,d
        add a,a
        ld l,a
        add a,a
        add a,a
        add a,l                     ; ten bytes a label
        ld l,a
        ld h,0
        ld bc,_heading_labels
        add hl,bc
        push hl
        ld d,48
        push de
        call _ikkle_draw
        ret
    __endasm;
}

OUIJA_STATIC_ASSERT(lobby_name_refs, offsetof(LobbyRow, name) == 0 && offsetof(LobbyRow, attr) == 13 &&
    offsetof(LobbyRow, slot) == 14 && offsetof(LobbyRow, bits) == 16);
/* The name is consumed synchronously, like chat lines and notices. */
static void draw_lobby_name(uint8_t row, LobbyRow *cache) __naked __z88dk_callee
{
    (void)row; (void)cache;
    __asm
        pop hl
        dec sp
        pop af                      ; A = row
        pop de                      ; DE = cache: its name comes first
        push hl
        push de
        ld c,a
        ld hl,13
        add hl,de
        ld d,(hl)
        ld e,12
        push de                     ; twelve cells in the row ink
        inc hl
        ld e,(hl)                   ; slot
        inc hl
        inc hl
        ld a,(hl)                   ; a row without bits has no name
        ld hl,_chat_text
        push hl
        ld b,50
        push bc
        or a
        ld hl,_dirty_mark+1
        jr z,ln_copy
        ld l,e
        call _view_peer_label
    ln_copy:
        call _copy_upper12
        call _changed_text
        ret
    __endasm;
}

/* Marker byte: presence 0..2, 3 offline, 4 empty, 5 blocked, 6 request; +8 unread, +16 favourite. */
OUIJA_STATIC_ASSERT(marker_profile, offsetof(ContactProfile, online) == 15 && offsetof(ContactProfile, state) == 16 &&
    offsetof(ContactProfile, favorite) == 17 && offsetof(ContactProfile, trust) == 18 && TRUST_BLOCKED == 3);

/* IX = row cache. Returns the marker in A; draw_row is the only caller. */
static void lobby_marker(void) __naked
{
    __asm
        ld a,(ix+16)
        or a
        ld a,4
        ret z                   ; no contact: empty
        ld c,(ix+17)
        bit 3,c
        jr z,lm_status
        bit 0,c
        ret z                   ; still 4
        bit 2,c
        ld a,6
        ret z                   ; request
    lm_status:
        push bc
        ld l,(ix+14)
        call _view_status
        pop bc
        ld de,15
        add hl,de               ; online, state, favorite, trust
        ld a,(hl)
        inc hl
        or a
        ld a,3                  ; offline
        jr z,lm_presence
        ld a,(hl)
    lm_presence:
        bit 3,c
        jr z,lm_plain
        or 8                    ; unread
        ret
    lm_plain:
        inc hl
        ld b,(hl)               ; favorite
        inc hl
        ld e,a
        ld a,(hl)
        cp 3
        ld a,5                  ; blocked
        jr z,lm_favorite
        ld a,e
    lm_favorite:
        inc b
        dec b
        ret z
        or 16
        ret
    __endasm;
}

/* Overlay a 2x2 dot in the top-right corner of cell 24 (x 5..6, scans 0..1). */
static void fav_sparkle(uint8_t row) __naked __z88dk_fastcall
{
    (void)row;
    __asm
        ld a, l
        and 7
        rrca
        rrca
        rrca
        or 24
        ld e, a
        ld a, l
        and 24
        or 0x40
        ld d, a
        ld a, 0x06
        ld (de), a
        inc d
        ld a, (de)
        or 0x06
        ld (de), a
        ret
    __endasm;
}

/* IX = row cache holding the marker, E = screen row. Shapes are 5x5: solid circle, left half,
   minus the middle row, hollow circle, unread envelope, blocked cross. lobby_marker never
   yields state 7. */
static void draw_lobby_marker(void) __naked
{
    __asm
        push de
        ld b,(ix+12)            ; marker
        ld a,b
        and 7
        ld c,a                  ; state
        ld d,(ix+13)            ; row attribute
        ld hl,0
        cp 4
        jr z,dlm_icon           ; empty: clear the cell
        ld a,(_current_theme)
        cp 2
        jr z,dlm_shape          ; mono themes keep the row attribute
        cp 4
        jr z,dlm_shape
        ld hl,dlm_inks
        ld e,c
        ld d,0
        add hl,de
        ld e,(hl)
        ld hl,(_palette)
        add hl,de
        ld e,(hl)               ; E = ink attribute
        ld d,(ix+13)
        bit 1,(ix+17)
        jr z,dlm_ink
        ld a,(ix+16)
        or a
        jr z,dlm_ink
        ld a,d                  ; selected row: its paper stays
        rrca
        rrca
        rrca
        xor e
        and 7
        jr z,dlm_shape          ; an ink equal to the paper would vanish
        ld a,d
        xor e
        and 0xf8
        xor e
        ld d,a
        jr dlm_shape
    dlm_ink:
        ld d,e
    dlm_shape:
        ld a,c
        ld hl,_bang
        cp 6
        jr z,dlm_icon
        cp 5
        jr z,dlm_index          ; cross
        bit 3,b
        jr z,dlm_index          ; presence 0..3
        ld a,4                  ; unread
    dlm_index:
        ld l,a
        add a,a
        add a,l
        add a,a                 ; six scanlines each
        ld hl,dlm_shapes
        add a,l
        ld l,a
        jr nc,dlm_icon
        inc h
    dlm_icon:
        pop bc                  ; C = row
        push bc
        ld b,24
        push de
        inc sp                  ; attribute
        push hl
        push bc
        call _icon
        pop de
        ld a,(ix+12)
        bit 4,a
        ret z
        and 7
        cp 4
        ret nc
        ld l,e
        jp _fav_sparkle
    dlm_inks:
        defb 4,6,2,7,0,7,2      ; palette ink by state
    dlm_shapes:
        defb 0x70,0xf8,0xf8,0xf8,0x70,0
        defb 0x70,0xe8,0xe8,0xe8,0x70,0
        defb 0x70,0xf8,0x88,0xf8,0x70,0
        defb 0x70,0x88,0x88,0x88,0x70,0
        defb 0xf8,0xd8,0xa8,0x88,0xf8,0
        defb 136,80,32,80,136,0
    __endasm;
}

/* Keep the 18-byte row cache in IX across the read-only view calls. */
OUIJA_STATIC_ASSERT(row_cache_layout, sizeof(LobbyRow) == 18 && offsetof(LobbyRow, state) == 12 &&
    offsetof(LobbyRow, attr) == 13 && offsetof(LobbyRow, slot) == 14 && offsetof(LobbyRow, names) == 15 &&
    offsetof(LobbyRow, bits) == 16 && offsetof(LobbyRow, look) == 17 && offsetof(AppView, selected) == 1);
OUIJA_STATIC_ASSERT(row_selection_ink, offsetof(Palette, selection) == 10 && offsetof(Palette, ink) == 0);
OUIJA_STATIC_ASSERT(row_headings, LOBBY_CONNECTED == 128 && LOBBY_GROUPS == 5 && LOBBY_REQUESTS == 132);

OUIJA_STATIC_ASSERT(activity_unread, offsetof(ConversationState, unread) == 0);
/* 12 unread, 8 asking, plus the blink phase; 0 for neither. */
static uint8_t lobby_activity(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        push hl
        call _view_chat
        ld a,(hl)
        pop hl
        or a
        ld a,12
        jr nz,la_blink
        call _view_asking
        ld a,l
        or a
        ret z
        ld a,8
    la_blink:
        ld hl,_blink_on
        add a,(hl)
        ld l,a
        ret
    __endasm;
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
        cp 133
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
        res 7,d                 ; group number (128..132)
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
        call _lobby_marker
        pop de
        cp (ix+12)
        jr z,dr_done
        ld (ix+12),a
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

static void paint_arrows(uint8_t col_up, uint8_t col_dn, uint8_t bits, uint8_t attr) __naked __z88dk_callee
{
    (void)col_up; (void)col_dn; (void)bits; (void)attr;
    __asm
        pop hl
        pop bc                      ; C = cell of the up arrow, B = of the down arrow
        pop de                      ; E = bits, D = attribute
        push hl
        push bc
        push de
        ld b,c
        ld hl,0
        bit 0,e
        jr z,pa_up
        ld hl,_arrow_up
    pa_up:
        call pa_icon
        pop de
        pop bc
        ld hl,0
        bit 1,e
        jr z,pa_icon
        ld hl,_arrow_down
    pa_icon:                        ; cell B of row 18 takes shape HL in attribute D
        push de
        inc sp
        push hl
        ld c,18
        push bc
        call _icon
        ret
    __endasm;
}

/* A heading at the top of the window moves into the panel's empty row 4, so the twelve rows
   below hold the next items: the window never starts on a heading. */
static void draw_lead(void) __naked
{
    __asm
        ld a,(_lobby_top)
        or a
        jr z,dld_code
        dec a
        ld l,a
        call _view_at
        ld a,l
        sub 128
        cp 5
        ld a,l
        jr c,dld_code
        xor a                       ; not a heading: row 4 stays blank
    dld_code:
        ld hl,_lobby_lead
        cp (hl)
        ret z
        ld (hl),a
        or a
        jr z,dld_blank
        and 127
        ld h,a
        ld l,4
        push hl
        call _draw_heading
        ret
    dld_blank:
        ld b,24
    dld_cell:
        push bc
        ld a,7
        call rt_ink
        push af
        inc sp
        ld hl,0
        push hl
        ld c,4
        push bc
        call _icon
        pop bc
        inc b
        ld a,b
        cp 31
        jr nz,dld_cell
        ret
    __endasm;
}

static void draw_lobby_arrows(void) __naked
{
    __asm
        ld a,(_lobby_lead)
        or a
        jr z,dla_first
        ld a,1                      ; a heading in row 4 stands for row 0 of the list
    dla_first:
        ld hl,_lobby_top
        cp (hl)
        ld a,0
        rla                         ; bit 0: rows above the window
        ld b,a
        ld a,(hl)
        ld hl,_lobby_last_top
        cp (hl)
        jr nc,dla_bits
        set 1,b                     ; bit 1: rows below it
    dla_bits:
        ld a,b
        ld hl,_lobby_arrows
        cp (hl)
        ret z
        ld (hl),a
        ld d,a
        ld a,9                      ; contacts_bar
        call rt_ink
        push af
        inc sp
        ld e,30
        push de
        ld a,24
        push af
        inc sp
        call _paint_arrows
        ret
    __endasm;
}

/* "(12/64) " or, from 100 rows, "(12/128)": MAX_CONTACTS stays below 200. Both numbers count
   online contacts only, those in the window over all of them (user decision 2026-12-08). The
   text is built in chat_text, which every caller only uses as scratch. */
static void draw_lobby_count(void) __naked
{
    __asm
        call _view_count
        push hl                     ; L = online rows
        call _view_listed
        ld a,(_lobby_top)
        ld c,a
        ld a,l
        sub c
        cp 13
        jr c,dlc_visible
        ld a,12
    dlc_visible:
        ld b,a                      ; B = rows in the window
        ld a,l
        sub b
        ld (_lobby_last_top),a
        ld c,0                      ; C = contacts among them
        inc b
        jr dlc_more
    dlc_at:
        push bc
        ld a,(_lobby_top)
        add a,b
        dec a
        ld l,a
        call _view_at
        call _view_status           ; a heading is no contact: offline
        ld de,15
        add hl,de
        ld a,(hl)
        pop bc
        or a
        jr z,dlc_more
        inc c
    dlc_more:
        djnz dlc_at
        ld hl,_chat_text
        ld (hl),0x28
        inc hl
        ld a,c
        call td_put
        ld (hl),0x2f
        inc hl
        pop bc                      ; C = online rows
        ld a,c
        cp 100
        jr c,dlc_all
        ld (hl),0x31
        inc hl
        sub 100
    dlc_all:
        push af                     ; carry: two digits
        call td_put
        ld (hl),0x29
        inc hl
        pop af
        jr nc,dlc_end
        ld (hl),0x20
        inc hl
    dlc_end:
        ld (hl),0
        ld hl,_chat_text
        ld de,_count_cache
        ld b,8
    dlc_same:
        ld a,(de)
        cp (hl)
        jr nz,dlc_draw
        inc hl
        inc de
        djnz dlc_same
        jp _draw_lobby_arrows
    dlc_draw:
        push bc
        ld hl,_count_cache
        push hl
        ld a,9                      ; contacts_bar
        call rt_ink
        ld h,a
        ld l,8
        push hl
        ld hl,_chat_text
        push hl
        ld hl,0x3312                ; row 18, column 51
        push hl
        call _changed_ikkle
        pop bc
        ld a,c
        cp 100
        call c,_lobby_count_shift   ; Ikkle steps 4 px: the 28 px text needs 2 px to stay centred
        jp _draw_lobby_arrows
    __endasm;
}

static void draw_lobby(uint8_t names) __naked __z88dk_fastcall
{
    (void)names;
    __asm
        push hl                     ; L = names this frame may draw
        call _view_listed
        push hl
        ld a,(_view_facts+1)
        ld l,a
        call _view_rank
        ld e,l                      ; E = rank of the cursor
        pop bc                      ; C = listed rows
        ld hl,_lobby_top
        ld a,c
        cp 13
        jr nc,dl_long
        ld (hl),0
        jr dl_top
    dl_long:
        sub 12
        cp (hl)
        jr nc,dl_cursor
        ld (hl),a                   ; the last full window
    dl_cursor:
        ld a,e
        inc a
        jr z,dl_top
        dec a
        cp (hl)
        jr nc,dl_below
        ld (hl),a                   ; the cursor is above the window
        jr dl_top
    dl_below:
        sub (hl)
        cp 12
        jr c,dl_top
        ld a,e
        sub 11
        ld (hl),a                   ; the cursor is below it
    dl_top:
        ld l,(hl)
        call _view_at
        ld a,l
        sub 128
        cp 5
        ld hl,_lobby_top
        jr nc,dl_window
        inc (hl)                    ; the window never starts on a heading
    dl_window:
        ld a,(hl)
        ld hl,_lobby_drawn_top
        cp (hl)
        ld (hl),a
        jr z,dl_same
        xor a
        ld (_lobby_from),a
    dl_same:
        ld a,(_view_facts+1)
        ld (_lobby_selected),a
        call _view_order
        ld a,l
        ld (_lobby_order),a
        xor a
        ld (_lobby_pending),a
        pop de                      ; E = names left
        ld a,(_lobby_from)
        ld d,a                      ; D = window row
    dl_row:
        ld a,d
        cp 12
        jr nc,dl_done
        ld a,e
        or a
        jr z,dl_pending
        push de
        ld a,(_lobby_top)
        add a,d
        ld l,a
        call _view_at
        pop de
        push de
        ld h,l
        ld l,d
        push hl
        call _draw_row              ; L = 1 when it drew a name
        pop de
        ld a,e
        sub l
        ld e,a
        inc d
        jr dl_row
    dl_pending:
        inc a
        ld (_lobby_pending),a       ; ui_tick resumes at this row
        ld a,d
        jr dl_from
    dl_done:
        xor a
    dl_from:
        ld (_lobby_from),a
        call _draw_lead
        jp _draw_lobby_count
    __endasm;
}

/* The cursor moved and nothing else did: inside the same window only its old and new rows
   change paper. One row past either edge scrolls the panel's pixels by a row and draws the row
   that enters. Anything else (a page, a new order or names, rows still pending) takes the whole
   lobby. */
static void draw_cursor(void) __naked
{
    __asm
        ld a,(_view_facts+1)
        ld l,a
        call _view_rank
        ld a,l
        inc a
        jr z,dcu_whole              ; the cursor is on no listed row
        push hl                     ; L = rank
        ld a,(_lobby_pending)
        or a
        jr nz,dcu_checked
        call _view_order
        ld a,(_lobby_order)
        cp l
        jr nz,dcu_checked
        call _view_names
        ld a,(_lobby_cache+15)
        cp l
    dcu_checked:
        pop de                      ; E = rank
        jr nz,dcu_whole
        ld a,(_lobby_top)
        ld c,a
        ld a,e
        sub c
        jr c,dcu_above
        cp 12
        jr c,dcu_rows               ; inside the window
        sub 11                      ; rows below it
        ld d,1
        jr dcu_far
    dcu_above:
        neg
        ld d,0
    dcu_far:
        cp 3
        jr c,dcu_scroll
    dcu_whole:                      ; a page, a new order or names, rows still pending
        xor a
        ld (_lobby_from),a
        ld l,1                      ; LOBBY_NAMES
        jp _draw_lobby
    dcu_scroll:                     ; D = 1 towards the end of the list, E = rank
        push de
        ld l,d
        call _scroll_lobby_pixels
        pop de
        push de
        dec d
        ld hl,_lobby_cache+18
        ld de,_lobby_cache
        jr z,dcu_copy
        ex de,hl
    dcu_copy:
        ld bc,198                   ; eleven cached rows; the MATCH overlay links memmove from here
        push bc
        push hl
        push de
        call _memmove_callee
        pop de
        push de
        ld hl,_lobby_top
        ld c,0                      ; C = window row that enters
        dec d
        jr nz,dcu_down
        inc (hl)
        ld c,11
        jr dcu_enter
    dcu_down:
        dec (hl)
    dcu_enter:
        ld a,(hl)
        add a,c
        push bc
        ld l,a
        call _view_at
        pop bc
        ld b,l
        push bc
        call _draw_row
        pop de
        ld a,(_lobby_top)
        ld c,a
        ld a,e
        sub c
        jr c,dcu_scroll
        cp 12
        jr nc,dcu_scroll
        push de
        ld l,c
        call _view_at
        pop de
        ld a,l
        sub 128
        cp 5
        jr c,dcu_scroll             ; a heading at the top moves to row 4: one more row
        ld a,(_lobby_top)
        ld (_lobby_drawn_top),a
    dcu_rows:
        push de
        ld a,(_lobby_selected)
        ld l,a
        call _view_rank
        ld a,l
        inc a
        jr z,dcu_new
        ld a,(_lobby_top)
        ld c,a
        ld a,l
        sub c
        jr c,dcu_new
        cp 12
        jr nc,dcu_new
        ld l,a
        ld a,(_lobby_selected)
        ld h,a
        push hl
        call _draw_row
    dcu_new:
        pop de
        ld a,(_lobby_top)
        ld c,a
        ld a,e
        sub c
        ld l,a
        ld a,(_view_facts+1)
        ld h,a
        push hl
        call _draw_row
        ld a,(_view_facts+1)
        ld (_lobby_selected),a
        call _draw_lead
        jp _draw_lobby_count
    __endasm;
}

static void chat_arrows(void) __naked
{
    __asm
        ld c,0                      ; bit 0: older rows above the window, bit 1: newer below
        ld a,(_view_facts+3)
        or a
        jr nz,ca_bits
        ld a,(_view_facts+2)
        cp 128
        jr nc,ca_bits
        ld l,a
        call _view_chat
        inc hl
        inc hl
        inc hl
        ld a,(hl)                   ; history_count
        inc hl
        inc hl
        ld b,(hl)                   ; scroll
        ld c,0
        sub 12
        jr c,ca_newer
        ld d,a
        ld a,b
        cp d
        jr nc,ca_newer
        inc c
    ca_newer:
        ld a,b
        or a
        jr z,ca_bits
        set 1,c
    ca_bits:
        ld hl,_arrow_bits
        ld a,(_context_cache)       ; a full draw invalidated the context cache
        inc a
        jr z,ca_changed
        ld a,c
        cp (hl)
        ret z
    ca_changed:
        ld (hl),c
        xor a
        ld (_idle_hint),a           ; the footer paints the arrows beside a hint
        ld a,(_notif_timeout)
        or a
        ret nz
        ld a,(_ask_on)
        rrca
        ret c
        jp _notice_text
    __endasm;
}

/* One row is formatted and painted synchronously. A one-byte ACK marker reuses
   its cached body, so updating delivery status never reads the history file. */
OUIJA_STATIC_ASSERT(scroll_mark_layout, offsetof(ConversationState, history_count) == 3 &&
    offsetof(ConversationState, scroll) == 5 && CHAT_ROWS == 12 && HISTORY_ROWS - CHAT_ROWS <= 127);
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
        ld c,130                    ; upward chevron while waiting for the receipt
        cp 63                       ; ROW_OUT_PENDING in stored history
        jr z,cf_prefix
        ld c,a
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

OUIJA_STATIC_ASSERT(chat_row_layout, sizeof(chat_cache[0]) == 43 && offsetof(ContactProfile, name) == 2 &&
    offsetof(AppView, open) == 2 && MAX_CONTACTS == 128 && sizeof ROW_SELF == 4);
/* IX = the row's cache: 41 cells as drawn, the prefix length and the row kind. */
void ui_chat_row(uint8_t index, const char *row_text) __naked __z88dk_callee
{
    (void)index; (void)row_text;
    __asm
        pop hl
        dec sp
        pop af                      ; A = index
        ex (sp),hl                  ; HL = row text or message reference
        cp 12
        ret nc
        push ix
        push af
        call _view_text             ; HL = line
        pop af
        ld ix,_chat_cache
        ld de,43
        ld b,a
        inc b
        jr ucr_cache
    ucr_step:
        add ix,de
    ucr_cache:
        djnz ucr_step
        add a,5
        ld c,a                      ; C = screen row
        ld b,(hl)                   ; B = row kind
        push bc
        ld de,ucr_self
        ld a,b
        cp 0x3e                     ; received, first row: the name of the peer
        jr nz,ucr_format
        ld a,(_view_facts+2)
        cp 128
        jr nc,ucr_format
        push hl
        ld l,a
        call _view_peer
        inc hl
        inc hl
        ex de,hl
        pop hl
    ucr_format:
        push ix
        push de
        push hl
        call _format_chat           ; L = prefix length
        pop bc
        ld e,l
        ld a,(ix+42)
        cp b
        jr nz,ucr_paint
        push bc
        push de
        push ix
        pop hl
        ld de,_chat_text
        ld b,41
    ucr_same:
        ld a,(de)
        cp (hl)
        jr nz,ucr_compared
        inc hl
        inc de
        djnz ucr_same
    ucr_compared:
        pop de
        pop bc
        jp z,ucr_done               ; same kind and cells: nothing to draw
    ucr_paint:
        ld (ix+41),e
        ld (ix+42),b
        ld a,e
        cp 2
        ld a,0
        jr c,ucr_cells
        ld a,e
        add a,1
        rra                         ; (length + 1) / 2; the carry is bit 8 of the sum
    ucr_cells:
        ld d,a                      ; D = prefix cells
        ld hl,0x0705                ; H = text ink, L = prefix ink
        ld a,b
        cp 0x3e
        jr z,ucr_inks
        ld l,3
        cp 0x6f                     ; sent, continuation
        jr z,ucr_own
        inc d
        dec d
        jr z,ucr_inks
    ucr_own:
        dec h
    ucr_inks:
        ld a,l
        push hl
        call rt_ink
        pop hl
        ld e,a                      ; E = prefix attribute
        ld a,h
        call rt_ink
        ld b,a                      ; B = text attribute
        push bc
        push de
        ld a,c
        push af
        inc sp                      ; row
        push ix                     ; cache
        ld hl,_chat_text
        push hl
        call _chat_line             ; bitmap of the bytes that changed; cache = text
        pop de                      ; D = prefix cells, E = prefix attribute
        pop bc                      ; B = text attribute, C = row
        ld l,c
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        ld a,h
        or 0x58
        ld h,a
        inc l                       ; attribute cell 1 of the row
        ld a,21
        sub d
        ld c,a                      ; C = text cells
        ld a,b
        ld b,d                      ; B = prefix cells
        ld d,a                      ; D = text attribute
        ld a,e
        call ucr_run
        ld b,c
        ld a,d
        call ucr_run
    ucr_done:
        pop ix
        jp _chat_arrows
    ucr_run:                        ; B cells of attribute A from HL; writes only a change
        inc b
        jr ucr_next
    ucr_cell:
        cp (hl)
        jr z,ucr_kept
        ld (hl),a
    ucr_kept:
        inc l
    ucr_next:
        djnz ucr_cell
        ret
    ucr_self:
        defm "YOU"
        defb 0
    __endasm;
}

OUIJA_STATIC_ASSERT(welcome_refs, MESSAGE_WELCOME_CHECK + 1u - LOBBY_CHECKING == 0x4e &&
    MESSAGE_WELCOME_TITLE + 1u == 0x4c && offsetof(AppView, connected) == 0 && offsetof(AppView, lobby_phase) == 9);
/* The text of a welcome row while the lobby connects: rows 2..4 the title, row 7 the step. */
static const char *welcome_line(uint8_t row) __naked __z88dk_fastcall
{
    (void)row;
    __asm
        ld a,(_view_facts)
        or a
        jr nz,wl_none
        ld a,(_view_facts+9)
        or a
        jr z,wl_none
        ld e,a
        ld a,l
        cp 7
        jr nz,wl_title
        ld a,e
        add a,0x4e
        jr wl_ref
    wl_title:
        sub 2
        cp 3
        jr nc,wl_none
        add a,0x4c
    wl_ref:
        ld l,a
        ld h,0
        ret
    wl_none:
        ld hl,_dirty_mark+1
        ret
    __endasm;
}

OUIJA_STATIC_ASSERT(chat_window_refs, HISTORY_ROWS == 128 && MESSAGE_HISTORY_MISSING + 1u == 0x36 &&
    offsetof(AppView, saved_list) == 3);
/* Rows first..end of the chat window. With a dirty row set, only that history row is redrawn,
   from its one-byte marker; dirty_mark's second byte is always 0 and doubles as the empty line. */
static void draw_chat(uint8_t first, uint8_t end) __naked __z88dk_callee
{
    (void)first; (void)end;
    __asm
        pop hl
        pop bc                      ; C = row, B = end
        push hl
        ld a,(_view_facts+3)
        or a
        jp nz,_ui_draw_panel
        ld a,(_view_facts+2)
        cp 128
        jr nc,dc_empty
        push bc
        ld l,a
        call _view_chat
        pop bc
        inc hl
        inc hl
        inc hl
        ld a,(hl)                   ; history_count
        inc hl
        inc hl
        sub (hl)                    ; scroll
        jr nc,dc_count
    dc_empty:
        xor a
    dc_count:
        ld e,a                      ; E = rows up to the scroll position
        sub 12
        jr nc,dc_start
        xor a
    dc_start:
        ld d,a                      ; D = history row of window row 0
    dc_row:
        ld a,c
        cp b
        ret nc
        push bc
        push de
        add a,d
        cp e
        ld hl,_dirty_row
        jr nc,dc_blank
        bit 7,(hl)
        jr nz,dc_read
        cp (hl)
        jr nz,dc_next
        ld hl,_dirty_mark
        jr dc_draw
    dc_read:
        ld h,a
        ld a,(_view_facts+2)
        ld l,a
        push hl
        call _view_history
        jr dc_line
    dc_blank:
        bit 7,(hl)
        jr z,dc_next
        ld hl,_dirty_mark+1
        ld a,(_view_facts+2)
        cp 128
        jr c,dc_draw
        ld l,c
        call _welcome_line
    dc_line:
        ld a,h
        or l
        jr nz,dc_draw
        ld hl,0x0036                ; history unavailable
    dc_draw:
        pop de
        pop bc
        push bc
        push de
        push hl
        ld a,c
        push af
        inc sp
        call _ui_chat_row
    dc_next:
        pop de
        pop bc
        inc c
        jr dc_row
    __endasm;
}

/* Bits 0..6: the first cell to draw again; bit 7: only the two cells from there. */
void ui_input_dirty(uint8_t spec) __naked __z88dk_fastcall
{
    (void)spec;
    __asm
        ld a,l
        and 0x7F
        ld (_input_from),a
        add a,2
        bit 7,l
        jr nz,id_to
        xor a
    id_to:
        ld (_input_to),a
        xor a
        ld (_caret_ticks),a
        ret
    __endasm;
}

void ui_chat_mark(uint8_t row, char marker) __naked __z88dk_callee
{
    (void)row; (void)marker;
    __asm
        pop hl
        pop bc                      ; C = row, B = marker
        push hl
        ld a,c
        ld (_dirty_row),a
        ld a,b
        ld (_dirty_mark),a
        ld hl,0x0c00                ; rows 0..12
        push hl
        call _draw_chat
        ld a,255
        ld (_dirty_row),a
        ret
    __endasm;
}

/* Restore only the frame's attribute plane; text and the input cursor keep their pixels. */
OUIJA_STATIC_ASSERT(theme_repaint_layout, sizeof(chat_cache[0]) == 43 && offsetof(Palette, chat_bar) == 8 &&
    offsetof(LobbyRow, attr) == 13 && offsetof(LobbyRow, look) == 17 && offsetof(AppView, saved_list) == 3 &&
    LOBBY_ROWS == 12 && ROW_IN_FIRST == '>' && ROW_OUT_NEXT == 'o' && ROW_OUT_ACKED == '+' &&
    ROW_OUT_PENDING == '?' && ROW_OUT_FAILED == '!');
static void repaint_theme(void) __naked
{
    __asm
        ld a,(_current_theme)
        ld l,a
        call _view_theme
        call qs_light               ; the theme just restored the base attributes
        ld hl,_chat_cache+41
        ld de,0x58a1                ; chat row 0, cell 1
        ld b,12
    rt_row:
        push bc
        ld c,(hl)                   ; cached prefix length
        inc hl
        ld a,(hl)                   ; row kind
        inc hl
        push hl
        ld hl,0x0700                ; H = text ink, L = prefix ink (0 = no prefix)
        cp 0x3e                     ; received, first row
        jr nz,rt_sent
        ld l,5
        jr rt_text
    rt_sent:
        cp 0x6f                     ; sent, continuation
        jr z,rt_own
        cp 0x2b                     ; acked
        jr z,rt_mark
        cp 0x3f                     ; pending
        jr z,rt_mark
        cp 0x21                     ; failed
        jr nz,rt_text
    rt_mark:
        ld l,3
    rt_own:
        dec h
    rt_text:
        push hl
        ld a,h
        call rt_ink
        ld h,d
        ld l,e
        ld b,21
        call rt_fill
        pop hl
        inc l
        dec l
        jr z,rt_next
        ld a,c
        add a,1
        rra                         ; (length + 1) / 2 cells; the carry is bit 8 of the sum
        ld b,a
        ld a,l
        call rt_ink
        ld h,d
        ld l,e
        call rt_fill
    rt_next:
        ld hl,32
        add hl,de
        ex de,hl
        pop hl
        ld bc,41
        add hl,bc
        pop bc
        djnz rt_row
        ld hl,_lobby_cache+12
        ld de,13
        ld bc,0x0cff
    rt_lobby:
        ld (hl),c                   ; state
        inc hl
        ld (hl),c                   ; attr
        inc hl
        inc hl
        inc hl
        inc hl
        ld (hl),c                   ; look
        add hl,de
        djnz rt_lobby
        ld a,8                      ; chat_bar
        call rt_ink
        ld hl,0x5861                ; 27 title characters occupy 14 attribute cells
        ld b,14
        call rt_fill
        ld a,5
        call rt_ink
        ld hl,0x583a                ; status: columns 52..59
        ld b,4
        call rt_fill
        ld a,255
        ld (_status_led),a
        ld (_lobby_lead),a
        call _spectrum_render_menu
        xor a
        ld (_lobby_from),a
        ld l,12
        call _draw_lobby
        call _draw_status
        ld a,(_view_facts+3)        ; a panel covers the chat
        or a
        ret z
        ld hl,0x0c00                ; rows 0..12
        push hl
        call _draw_chat
        ret
    rt_ink:                         ; A = palette offset. Returns its attribute; HL lost
        ld hl,(_palette)
        add a,l
        ld l,a
        jr nc,rt_ink_read
        inc h
    rt_ink_read:
        ld a,(hl)
        ret
    rt_fill:                        ; B cells at HL take A; B may be 0
        inc b
        jr rt_fill_count
    rt_fill_cell:
        ld (hl),a
        inc hl
    rt_fill_count:
        djnz rt_fill_cell
        ret
    __endasm;
}

/* Wrap at a space when both lines fit, otherwise use all 58 + 60 text cells. */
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
        push hl
        pop ix                  ; draft begins in the first visible cell
        call ei_split
        ld d,a                  ; first row length
        ld a,b
        bit 7,b                 ; hidden caret
        jr nz,ei_caret
        call ei_cell_index
    ei_caret:
        ld hl,_input_caret
        ld b,(hl)
        ld (hl),a
        cp b
        jr z,ei_length
        cp DRAFT_MAX
        jr z,ei_edge
        ld a,b
        cp DRAFT_MAX
        jr nz,ei_length
    ei_edge:                    ; caret after the last cell, inside the editor frame
        ld hl,0x51bf            ; x=248, y=169: preserve the border at x=251
        ld b,6
    ei_edge_scan:
        ld a,(hl)
        xor 128
        ld (hl),a
        inc h
        djnz ei_edge_scan
    ei_length:
        ld hl,_input_length
        ld a,(hl)
        ld (hl),c
        cp c
        jr nc,ei_reach
        ld a,c
    ei_reach:
        ex af,af'               ; the longer of the drawn and the new text
        ld a,(_input_break)
        cp d
        jr nz,ei_all
        ld a,(_input_from)
        call ei_cell_index
        ld c,a
        ld a,(_input_to)
        or a
        jr z,ei_end
        cp d
        jr z,ei_bounds          ; exclusive end at the soft wrap
        call ei_cell_index
        cp 118
        jr c,ei_bounds
        jr ei_end
    ei_all:
        ld c,0
        jr ei_whole
    ei_end:
        ex af,af'               ; nothing changes past the longer text and its caret
        call ei_cell_index
        inc a
        cp 118
        jr c,ei_bounds
    ei_whole:
        ld a,118
    ei_bounds:
        ld b,a                  ; exclusive end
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

    ei_cell_index:              ; logical offset -> flat cell (58 cells before row 2)
        cp d
        ret c
        sub d
        add a,58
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
        ld d,a                  ; candidate word boundary
        ld a,c
        sub d
        cp 61                   ; more than 60 on row two would hide the tail
        ld a,d
        ret c
        ld a,58
        ret
    __endasm;
}

OUIJA_STATIC_ASSERT(input_refs, offsetof(ConversationState, draft_len) == 1 && offsetof(ConversationState, cursor) == 2 &&
    offsetof(AppView, roster_focus) == 10 && MAX_CONTACTS == 128);
/* The open chat's draft; bit 7 of the cursor hides the caret: in the list, in the dark half of
   its blink, and with no chat to write in. */
static void draw_input(void) __naked
{
    __asm
        ld a,7
        call rt_ink
        ld (_g_ps64_attr),a
        ld hl,_dirty_mark+1
        ld bc,0x8000                ; no draft, no caret
        ld a,(_view_facts+3)
        or a
        jr nz,di_paint
        ld a,(_view_facts+2)
        cp 128
        jr nc,di_paint
        ld l,a
        call _view_chat
        inc hl
        ld c,(hl)                   ; length
        inc hl
        ld b,(hl)                   ; cursor
        ld a,(_view_facts+10)
        ld hl,_ui_menu_visible
        or (hl)
        jr nz,di_off
        ld a,(_ask_on)
        rrca
        jr c,di_off
        ld a,(_caret_ticks)
        cp 25
        jr c,di_on
    di_off:
        set 7,b
    di_on:
        push bc
        ld a,(_view_facts+2)
        ld l,a
        call _view_draft
        pop bc
    di_paint:
        push bc
        push hl
        call _paint_input
        ret
    __endasm;
}

OUIJA_STATIC_ASSERT(render_flags, UI_LOBBY == 1 && UI_STATUS == 2 && UI_CHAT == 4 && UI_INPUT == 8 && UI_ALL == 16 &&
    UI_THEME == 32 && UI_CURSOR == 64 && sizeof chat_cache == 516 && sizeof lobby_cache == 216);
void ui_render(uint8_t flags) __naked __z88dk_fastcall
{
    (void)flags;
    __asm
        ld a,l
        and 0x30
        jr z,ur_flags
        push hl
        ld hl,(_palette)
        ld a,(hl)
        rrca
        rrca
        rrca
        and 7
        ld l,a
        call _zx_border_fastcall
        pop hl
        ld a,l
        and 0x30
    ur_flags:
        cp 0x20                     ; a theme change that is not a full draw
        push hl
        call z,_repaint_theme
        pop bc                      ; C = flags
        bit 4,c
        jr z,ur_lobby
        push bc
        call _view_frame
        ld a,(_current_theme)
        cp 1
        ld l,a
        call nz,_view_theme
        ld hl,_chat_cache
        ld bc,516
        call ur_stale
        ld hl,_lobby_cache
        ld bc,216
        call ur_stale
        ld hl,_ui_c
        ld bc,209
        call ur_stale
        xor a
        ld (_idle_hint),a
        ld (_input_from),a
        ld (_input_to),a
        ld (_input_break),a
        ld (_input_caret),a     ; the full frame restored the blank right margin
        dec a
        ld (_status_led),a
        ld (_lobby_arrows),a
        ld (_lobby_lead),a
        call _spectrum_render_menu
        call _chat_arrows
        call _notice_text
        pop bc
        ld a,c
        or 0x0b                     ; with the lobby, the input and the status
        ld c,a
    ur_lobby:
        push bc
        bit 0,c
        jr z,ur_cursor
        xor a
        ld (_lobby_from),a
        ld l,1                      ; a full draw takes every name at once; any other,
        bit 4,c                     ; LOBBY_NAMES a frame
        jr z,ur_names
        ld l,12
    ur_names:
        call _draw_lobby
        jr ur_context
    ur_cursor:
        bit 6,c
        call nz,_draw_cursor
    ur_context:
        pop bc
        push bc
        ld a,c
        and 6
        jr z,ur_chat
        call _chat_arrows
        call _draw_context
    ur_chat:
        pop bc
        push bc
        ld a,c
        and 0x14
        jr z,ur_input
        call _scroll_mark_off       ; new text is no scroll
        ld hl,0x0c00
        push hl
        call _draw_chat
    ur_input:
        pop bc
        push bc
        bit 3,c
        call nz,_draw_input
        pop bc
        push bc
        bit 1,c
        call nz,_draw_status
        pop bc
        ld a,c
        and 0x47
        ret z
        ld a,(_notif_timeout)
        or a
        ret nz
        ld a,(_ask_on)
        rrca
        ret c
        jp _notice_text
    ur_stale:                       ; BC bytes at HL read as never drawn
        ld (hl),255
        ld d,h
        ld e,l
        inc de
        dec bc
        ldir
        ret
    __endasm;
}

/* The chat window row of the first of `rows` new rows; the panel moves up if they do not fit. */
OUIJA_STATIC_ASSERT(chat_room_layout, offsetof(ConversationState, history_count) == 3 && CHAT_ROWS == 12 &&
    offsetof(AppView, open) == 2);
uint8_t ui_chat_room(uint8_t rows) __naked __z88dk_fastcall
{
    (void)rows;
    __asm
        push hl                     ; L = rows
        ld a,(_view_facts+2)
        ld l,a
        call _view_chat
        inc hl
        inc hl
        inc hl
        ld a,(hl)                   ; history_count
        pop bc                      ; C = rows
        cp 12
        jr c,ucm_count
        ld a,12
    ucm_count:
        add a,c                     ; n: the rows shown and the new ones
        cp 13
        jr c,ucm_room
        sub 12
        push bc
        ld l,a
        call _scroll_main_zone      ; up n - 12 rows
        pop bc
        ld a,12
    ucm_room:
        sub c
        ld l,a
        ret
    __endasm;
}

void ui_chat_scroll(uint8_t older) __naked __z88dk_fastcall
{
    (void)older;
    __asm
        ld a,l
        cp 1
        sbc a,a
        neg                         ; older: 0, one row down; else 1, one row up
        ld l,a
        call _scroll_main_zone      ; L = the entering row
        ld h,l
        inc h
        push hl                     ; rows L..L + 1
        call _draw_chat             ; ui_chat_row ends in chat_arrows
        call _draw_context
        ld a,(_view_facts+2)
        ld l,a
        call _view_chat
        jp _scroll_mark_chat
    __endasm;
}

void ui_boot_error(const char *reason) __naked __z88dk_fastcall
{
    (void)reason;
    __asm
        ld a,71
        push af
        inc sp
        push hl                     ; reason
        ld hl,0x5000                ; clear the lower third for the retry message
        ld de,0x5001
        ld bc,2047
        ld (hl),l
        ldir
        ld hl,22                    ; row 22, column 0
        push hl
        call _ikkle_draw
        ret
    __endasm;
}

void ui_init(void) __naked
{
    __asm
        ld hl,_v40_palettes
        ld (_palette),hl
        xor a
        ld (_blink_ticks),a
        ld (_caret_ticks),a
        ld (_input_caret),a
        ld (_input_break),a
        ld (_lobby_top),a
        ld (_input_from),a
        ld (_input_to),a
        ld (_notif_timeout),a
        ld (_notif_slide_len),a
        ld (_notif_slide_pos),a
        ld (_ask_on),a
        ld (_idle_hint),a
        ld (_notice_glyph),a
        ld (_notif_buf),a
        inc a
        ld (_current_theme),a
        ld (_blink_on),a
        ld a,255
        ld (_dirty_row),a
        call _taboption_init
        call _ui_reset_cache
        ld l,0
        jp _zx_border_fastcall
    __endasm;
}

OUIJA_STATIC_ASSERT(notice_buffer, NOTICE_COLS == 40 && sizeof notif_buf == 41);
OUIJA_STATIC_ASSERT(notice_hint_width, MESSAGE_BYTES <= 37);
/* The three notices share one body, entered with HL = message and A = flags: bit 1 marks a
   request, bit 0 makes a synchronous notice immediately readable. */
/* A synchronous cartridge operation can take several frames without a ui_tick. */
void ui_notify_now(const char *message) __naked __z88dk_fastcall
{
    (void)message;
    __asm
        ld a,1
        jr nf_enter
    __endasm;
}
void ui_request(const char *name) __naked __z88dk_fastcall
{
    (void)name;
    __asm
        ld a,2
        jr nf_enter
    __endasm;
}
void ui_notify(const char *message) __naked __z88dk_fastcall
{
    (void)message;
    __asm
        xor a
    nf_enter:
        push af
        call _view_text
        pop bc                      ; B = flags
        ld a,(_ask_on)
        xor b
        and 2
        jr nz,nf_new                ; a request replaces a notice, and a notice a request
        push hl
        ld de,_notif_buf
    nf_same:
        ld a,(de)
        cp (hl)
        jr nz,nf_other
        inc hl
        inc de
        or a
        jr nz,nf_same
        pop hl
        ld a,250
        ld (_notif_timeout),a
        bit 0,b                     ; the text on show: only a synchronous notice goes on
        ret z
        jr nf_now
    nf_other:
        pop hl
    nf_new:
        ld a,(_ask_on)
        and 5
        ld c,a
        ld a,b
        and 2
        or c
        ld (_ask_on),a
        push bc
        ld de,_notif_buf
        ld bc,0x2800                ; forty cells; C counts the text
    nf_copy:
        ld a,(hl)
        ld (de),a
        inc de
        or a
        jr z,nf_pad                 ; the end stays under HL and fills the rest
        inc hl
        inc c
    nf_pad:
        djnz nf_copy
        xor a
        ld (de),a
        ld (_notif_slide_pos),a
        ld a,c
        ld (_notif_slide_len),a
        ld a,250
        ld (_notif_timeout),a
        pop bc
    nf_now:
        bit 0,b
        jr z,nf_show
        ld a,(_notif_slide_len)
        ld (_notif_slide_pos),a
    nf_show:
        ld a,(_ask_on)
        rrca
        ret c
        jp _notice_text
    __endasm;
}

uint8_t ui_question_frame(void) __naked
{
    __asm
        ld a,(_ask_on)
        rrca
        ld l,0
        ret nc
        ld hl,_question_ticks
        inc (hl)
        bit 0,(hl)
        jr nz,qf_visible
        dec (hl)
        call qs_restore
        ld hl,_question_ticks
        inc (hl)
        call qs_light
    qf_visible:
        call qs_position
        ld l,0
        ret nc
        inc l
        ret
    __endasm;
}

void ui_tick(void) __naked
{
    __asm
        call _taboption_tick
        ld hl,_blink_ticks
        inc (hl)
        ld a,(hl)
        cp 25
        jr nz,ut_lobby
        ld (hl),0
        ld hl,_blink_on
        ld a,(hl)
        xor 1
        ld (hl),a
        ld c,a
        ld a,(_notice_glyph)        ; the footer glyph blinks in step with the request marks
        or a
        jr z,ut_rows
        ld b,a
        ld de,0
        dec c
        jr nz,ut_glyph
        ld de,_bang
    ut_glyph:
        call nt_icon
    ut_rows:
        ld hl,_lobby_cache+14
        ld b,0
    ut_row:
        ld a,(hl)                   ; slot
        cp 128
        jr nc,ut_next
        ld e,a
        inc hl
        inc hl
        inc hl
        ld a,(hl)                   ; look: 8 and up marks a request or unread row
        dec hl
        dec hl
        dec hl
        cp 8
        jr c,ut_next
        push bc
        push hl
        ld c,b
        ld b,e
        push bc
        call _draw_row
        pop hl
        pop bc
    ut_next:
        ld de,18
        add hl,de
        inc b
        ld a,b
        cp 12
        jr nz,ut_row
    ut_lobby:
        ld a,(_lobby_pending)
        or a
        ld l,1                      ; LOBBY_NAMES
        call nz,_draw_lobby
        call _scroll_mark_tick
        ld hl,_caret_ticks
        inc (hl)
        ld a,(hl)
        cp 50
        jr nz,ut_caret
        xor a
        ld (hl),a
    ut_caret:
        or a
        jr z,ut_input
        cp 25
        jr nz,ut_notice
    ut_input:
        ld a,(_ui_menu_visible)
        ld hl,_view_facts+3
        or (hl)
        ld hl,_view_facts+10
        or (hl)
        jr nz,ut_notice
        ld a,(_ask_on)
        rrca
        jr c,ut_notice
        ld a,(_view_facts+2)
        cp 128
        call c,_draw_input
    ut_notice:
        ld hl,_notif_timeout
        ld a,(hl)
        or a
        ret z
        dec (hl)
        jr nz,ut_slide
        xor a
        ld (_notif_buf),a
        ld hl,_ask_on
        res 1,(hl)                  ; expire the notice, keep the question
        jr ut_show
    ut_slide:
        ld hl,_notif_slide_pos
        ld a,(_notif_slide_len)
        ld c,a
        ld a,(hl)
        cp c
        ret nc
        add a,6
        cp c
        jr c,ut_pos
        ld a,c
    ut_pos:
        ld (hl),a
    ut_show:
        ld a,(_ask_on)              ; a selected request keeps Y/N while the notice ages
        rrca
        ret c
        jp _notice_text
    __endasm;
}

OUIJA_STATIC_ASSERT(theme_palettes, sizeof(Palette) == 11 && UI_THEME == 32);
/* Keys 1..4 choose a theme; the border takes the paper of its ink 0. */
void ui_key(uint8_t key) __naked __z88dk_fastcall
{
    (void)key;
    __asm
        ld a,l
        sub 0x31
        cp 4
        ret nc
        inc a
        ld hl,_current_theme
        cp (hl)
        ret z
        ld (hl),a
        ld b,a
        ld hl,_v40_palettes-11
        ld de,11
    uk_step:
        add hl,de
        djnz uk_step
        ld (_palette),hl
        ld l,32
        jp _ui_render
    __endasm;
}
