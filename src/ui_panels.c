/* Help, About, Friends and Blocked panels inside the chat pane (OVL_PANELS); GPL-2.0-only. */
#include "ui_internal.h"
#include "view.h"
#include "messages.h"
#include <string.h>
#include <stddef.h>

OUIJA_STATIC_ASSERT(panel_palette_size, sizeof(Palette) == 11u && offsetof(Palette, ink) == 0u);
OUIJA_STATIC_ASSERT(panel_facts, offsetof(AppView, saved_list) == 3 && offsetof(AppView, saved_index) == 4 &&
    offsetof(AppView, cfg_tz) == 11 && offsetof(AppView, cfg_theme) == 12 && offsetof(AppView, cfg_startup) == 13 &&
    offsetof(AppView, cfg_filter) == 14 && offsetof(AppView, cfg_dirty) == 15 && offsetof(AppView, cfg_hide_logo) == 16 &&
    offsetof(AppView, cfg_name_edit) == 17);
OUIJA_STATIC_ASSERT(panel_numbers, PANEL_FRIENDS == 1 && PANEL_HELP == 3 && PANEL_ABOUT == 4 && PANEL_SETTINGS == 5 &&
    PANEL_SOUNDS == 6 && SAVED_LIMIT == 32u && sizeof(chat_cache[0]) == 43u);
OUIJA_STATIC_ASSERT(help_contiguous, MESSAGE_HELP_6 == MESSAGE_HELP_1 + 5u);

/* The ASM below reads these by name: catalogue references and the texts of the two forms. */
static const uint8_t help_first = MESSAGE_HELP_1;
static const uint8_t saved_refs[4] = {
    MESSAGE_SAVED_FRIENDS + 1u, MESSAGE_SAVED_BLOCKED + 1u, MESSAGE_SAVED_EMPTY + 1u, MESSAGE_SAVED_UNAVAILABLE + 1u
};
/* Rows 10 and 11 of each panel, by saved_list (7: any later value, drawn as help); 0 clears the row. */
static const uint8_t panel_foot[8][2] = {
    {MESSAGE_SAVED_KEYS_BLOCKED + 1u, MESSAGE_SAVED_TAB_FRIENDS + 1u},
    {MESSAGE_SAVED_KEYS_FRIENDS + 1u, MESSAGE_SAVED_TAB_BLOCKED + 1u},
    {MESSAGE_SAVED_KEYS_BLOCKED + 1u, MESSAGE_SAVED_TAB_FRIENDS + 1u},
    {0, MESSAGE_PANEL_TAB_ABOUT + 1u},
    {0, MESSAGE_PANEL_TAB_HELP + 1u},
    {MESSAGE_SETTINGS_KEYS + 1u, MESSAGE_SETTINGS_TAB + 1u},
    {MESSAGE_SOUNDS_KEYS + 1u, MESSAGE_SOUNDS_TAB + 1u},
    {0, MESSAGE_PANEL_TAB_ABOUT + 1u},
};
static const uint8_t about_spec[] = {
    1, 2, 6, MESSAGE_WELCOME_TITLE + 1u,
    2, 2, 7, MESSAGE_ABOUT_APP + 1u,
    4, 3, 7, MESSAGE_WELCOME_COPYRIGHT + 1u,
    5, 2, 7, MESSAGE_ABOUT_LICENSE + 1u,
    6, 0, 5, MESSAGE_ABOUT_URL + 1u,
    255
};
static const char *const settings_labels[6] = {"TIMEZONE", "THEME", "STARTUP", "FILTER", "LOGO", "NAME"};
static const char *const settings_themes[4] = {"SPCTNX", "TERMNL", "COMNDR", "ALTOX"};
static const char *const settings_startups[4] = {"ONLINE", "AWAY", "BUSY", "OFFLINE"};
static const char *const settings_filters[2] = {"ALL", "FAVS ONLY"};
static const char *const sound_labels[5] = {
    "SOUNDS", "CONNECT / DISCNT", "CHAT REQUESTS", "FAVOURITE ONLINE", "NEW MESSAGES"
};
static const char sound_on[] = "ON", sound_off[] = "OFF";
static const char save_label[] = "SAVE", service_label[] = "SERVICE";
static const uint8_t name_help[] = {MESSAGE_NAME_HINT + 1u, MESSAGE_NAME_ENTER + 1u};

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
        ld a, b
        add a, 5
        ld l, a
        ld b, 2
        ld a, (_view_facts+17)
        or a
        jr z, dh_position
        ld a, l                 ; Bring the two NAME hints closer: scans 3 and 1.
        and 1
        add a, a
        inc a
        ld b, a
    dh_position:
        push bc                 ; ink and first scanline
        push de
        push hl
        call _ikkle_draw_scan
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
        call cache_row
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

/* help_row, for the ASM callers: A = row, HL = text reference. draw_help_line clears the row
   first, so it redraws only when the text or the theme ink changed. It marks the row cache
   with kind 111; bytes 39..40 keep the text reference. */
static void help_line(void) __naked
{
    __asm
    help_row:
        ld b, a
        push hl
        ld e, 6
        call pal_ink
        ld c, a                 ; the ink the row should have
        ld a, b
        call cache_row
        ld de, 39
        add hl, de
        pop de                  ; the text
        push hl                 ; where the cache keeps the text drawn
        push de
        ld a, (hl)
        cp e
        jr nz, hr_draw
        inc hl
        ld a, (hl)
        cp d
        jr nz, hr_draw
        inc hl
        inc hl
        ld a, (hl)
        cp 111
        jr nz, hr_draw
        ld l, b
        ld h, 0
        add hl, hl
        add hl, hl
        add hl, hl
        add hl, hl
        add hl, hl
        ld de, 0x58A1
        add hl, de
        ld a, (hl)
        cp c
        jr nz, hr_draw
        pop de
        pop hl
        ret
    hr_draw:
        pop hl
        push hl
        push hl
        push bc
        inc sp
        call _draw_help_line
        pop de
        pop hl
        ld (hl), e
        inc hl
        ld (hl), d
        ret
    cache_row:                  ; A = row: HL = its cache. Keeps BC.
        ld hl, _chat_cache
        or a
        ret z
        ld de, 43
    cw_next:
        add hl, de
        dec a
        jr nz, cw_next
        ret
    word_at:                    ; HL = table of words, A = index: HL = that word. Keeps BC and DE.
        add a, a
        add a, l
        ld l, a
        jr nc, wa_low
        inc h
    wa_low:
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        ret
    focus_at:                   ; A = entry: B = 1 when it is the selected one. Keeps A and DE.
        ld hl, _view_facts+4
        ld b, 0
        cp (hl)
        ret nz
        inc b
        ret
    __endasm;
}

/* cfg_row, for the ASM callers: A = row, B = nonzero when focused, C = value column,
   HL = label, DE = value or 0. The 45-character line is built on the stack. */
static void draw_cfg_row(void) __naked
{
    __asm
    cfg_row:
        push af
        push de
        ex de, hl               ; DE = label
        ld hl, -46
        add hl, sp
        ld sp, hl
        push hl                 ; the line
        ld a, 32
        ld (hl), a
        inc hl
        ld (hl), a
        inc hl
        ld (hl), a
        inc hl
        inc b
        dec b
        jr z, cg_mark
        ld a, 62
    cg_mark:
        ld (hl), a
        inc hl
        ld (hl), 32
        inc hl
        ld b, 5
        call cg_copy
        ex de, hl
        ld hl, 48
        add hl, sp
        ld a, (hl)
        inc hl
        ld h, (hl)
        ld l, a
        ex de, hl               ; DE = value, HL = the end of the label
        ld a, d
        or e
        jr z, cg_end
    cg_pad:
        ld a, b
        cp c
        jr nc, cg_value
        ld (hl), 32
        inc hl
        inc b
        jr cg_pad
    cg_value:
        call cg_copy
    cg_end:
        ld (hl), 0
        ld hl, 51
        add hl, sp
        ld a, (hl)              ; row
        pop hl
        push hl
        push af
        inc sp
        call _ui_chat_row
        ld hl, 50
        add hl, sp
        ld sp, hl
        ret
    cg_copy:                    ; DE = text, HL = its place in the line, B = that column: up to column 43
        ld a, (de)
        or a
        ret z
        ld a, b
        cp 43
        ret nc
        ld a, (de)
        ld (hl), a
        inc hl
        inc de
        inc b
        jr cg_copy
    __endasm;
}

/* save_row: A = row, B = nonzero when focused; SAVE shows only with changes to keep.
   paint_row: A = row, C = cells from cell 2, E = palette ink. */
static void draw_save_row(void) __naked
{
    __asm
    save_row:
        ld c, a
        ld a, (_view_facts+15)
        or a
        ld a, c
        jp z, clear_chat_row
        push af
        ld hl, _save_label
        ld de, 0
        ld c, 5
        call cfg_row
        pop af
        ld c, 2
        ld e, 4
    paint_row:
        push af
        call pal_ink
        ld b, a
        pop af
        ld e, 2
        jp fca_row
    __endasm;
}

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
        or 0x40                 ; first scanline of the rule row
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

/* The list around the selected entry: eight rows, so the entries above it past seven are skipped. */
static void draw_saved(void) __naked
{
    __asm
        ld a, (_view_facts+3)
        dec a
        ld hl, (_saved_refs)    ; L = friends title, H = blocked title
        jr z, dv_title
        ld l, h
    dv_title:
        ld h, 0
        push hl
        xor a
        push af
        inc sp
        call _ui_chat_row
        ld a, (_view_facts+4)
        cp 32
        jr c, dv_above
        ld a, 32
    dv_above:
        ld c, a                 ; entries above the selected one
        ld b, 0
        ld d, b                 ; how many of them exist
    dv_count:
        ld a, b
        cp c
        jr nc, dv_counted
        push bc
        push de
        call dv_entry
        pop de
        pop bc
        ld a, h
        or l
        jr z, dv_none
        inc d
    dv_none:
        inc b
        jr dv_count
    dv_counted:
        ld a, d
        sub 7
        jr nc, dv_skip
        xor a
    dv_skip:
        ld d, a                 ; entries to skip
        ld bc, 0x0001           ; B = entry, C = row
    dv_row:
        ld a, c
        cp 9
        jr nc, dv_done
        ld a, b
        cp 32
        jr nc, dv_done
        push bc
        push de
        call dv_entry
        pop de
        pop bc
        ld a, h
        or l
        jr z, dv_next
        ld a, d
        or a
        jr z, dv_show
        dec d
        jr dv_next
    dv_show:
        push bc
        push de
        call dv_line
        pop de
        pop bc
        inc c
    dv_next:
        inc b
        jr dv_row
    dv_done:
        ld a, c
        dec a
        jr nz, dv_blank
        ld a, (_view_facts+3)
        dec a
        ld l, a
        call _view_saved_ready
        ld a, l
        or a
        ld hl, (_saved_refs+2)  ; L = no entries, H = list unavailable
        jr nz, dv_why
        ld l, h
    dv_why:
        ld h, 0
        push hl
        ld a, 1
        push af
        inc sp
        call _ui_chat_row
        ld c, 2
    dv_blank:
        ld a, c
    dv_clear:
        cp 9
        ret nc
        call clear_chat_row
        inc a
        jr dv_clear
    dv_entry:                   ; B = entry: HL = its serial text, or 0
        ld a, (_view_facts+3)
        dec a
        ld l, a
        ld h, b
        push hl
        call _view_saved_entry
        ret
    dv_line:                    ; HL = serial text, B = entry, C = row: the row, on the stack
        ex de, hl
        ld hl, -46
        add hl, sp
        ld sp, hl
        push bc
        push hl
        push de
        ld (hl), 32
        inc hl
        ld (hl), 32
        inc hl
        ld a, (_view_facts+4)
        cp b
        ld a, 32
        jr nz, dv_mark
        ld a, 62
    dv_mark:
        ld (hl), a
        inc hl
        ld (hl), 32
        inc hl
        call dv_copy
        pop hl
        call _view_saved_name   ; the name of a known contact follows its serial
        pop de                  ; the line
        ld a, h
        or l
        jr z, dv_put
        push de
        ex de, hl
        ld bc, 20
        add hl, bc
        ld (hl), 32
        inc hl
        call dv_copy
        pop de
    dv_put:
        pop bc
        push de
        ld b, c
        push bc
        inc sp
        call _ui_chat_row
        ld hl, 46
        add hl, sp
        ld sp, hl
        ret
    dv_copy:                    ; DE = text, HL = destination: the text and its NUL
        ld a, (de)
        ld (hl), a
        or a
        ret z
        inc hl
        inc de
        jr dv_copy
    __endasm;
}

/* Help: six key lines between two rules. About: the same card with its five lines over it. */
static void draw_card(void) __naked
{
    __asm
        ld l, 0
        call _draw_card_rule
        ld b, 1
    dk_row:
        push bc
        ld hl, card_empty
        ld a, b
        cp 7
        jr z, dk_text
        ld a, (_view_facts+3)
        cp 4
        jr z, dk_text
        ld a, (_help_first)
        add a, b                ; row 1 is the one-based reference to HELP_1
        ld l, a
        ld h, 0
    dk_text:
        push hl
        push bc
        inc sp
        call _ui_chat_row
        pop bc
        inc b
        ld a, b
        cp 8
        jr c, dk_row
        ld a, (_view_facts+3)
        cp 4
        ld hl, _about_spec
        call z, _draw_about_lines
        ld l, 8
        jp _draw_card_rule
    __endasm;
}

static void draw_settings(void) __naked
{
    __asm
        ld hl, -8
        add hl, sp
        ld sp, hl               ; the time zone text
        ld (hl), 85
        inc hl
        ld (hl), 84
        inc hl
        ld (hl), 67
        inc hl
        ld a, (_view_facts+11)
        ld c, 43
        or a
        jp p, dt_sign
        neg
        ld c, 45
    dt_sign:
        ld (hl), c
        inc hl
        ld c, 47
    dt_tens:
        inc c
        sub 10
        jr nc, dt_tens
        add a, 58
        ld (hl), c
        inc hl
        ld (hl), a
        inc hl
        ld (hl), 0
        xor a
    dt_row:
        push af
        or a
        jr nz, dt_theme
        ld hl, 2
        add hl, sp
        ex de, hl
        jr dt_draw
    dt_theme:
        dec a
        jr nz, dt_startup
        ld a, (_view_facts+12)
        dec a
        and 3
        ld hl, _settings_themes
        jr dt_pick
    dt_startup:
        dec a
        jr nz, dt_filter
        ld a, (_view_facts+13)
        and 3
        ld hl, _settings_startups
        jr dt_pick
    dt_filter:
        dec a
        jr nz, dt_logo
        ld a, (_view_facts+14)
        and 1
        ld hl, _settings_filters
        jr dt_pick
    dt_logo:
        ld a, (_view_facts+16)
        or a
        ld de, _sound_on
        jr z, dt_draw
        ld de, _sound_off
        jr dt_draw
    dt_pick:
        call word_at
        ex de, hl
    dt_draw:                    ; DE = the value of this row
        pop af
        push af
        call dt_setting
        pop af
        inc a
        cp 5
        jr c, dt_row
        call _ui_draw_name
        ld a, 6
        call focus_at
        ld a, 6
        call save_row
        ld a, 7
        call clear_chat_row
        call _view_service
        ex de, hl
        ld hl, _service_label
        ld a, 8
        call dt_fact
        ld hl, 8
        add hl, sp
        ld sp, hl
        ret
    dt_setting:                 ; A = setting row, DE = value
        push af
        call focus_at
        ld hl, _settings_labels
        call word_at
        pop af
        push af
        ld c, 15
        call cfg_row
        pop af
        ld c, 4
        ld e, 5
        jp paint_row
    dt_fact:                    ; A = row, HL = label, DE = value: a row that never takes the focus
        push af
        ld bc, 15
        call cfg_row
        pop af
        ld c, 4
        ld e, 5
        jp paint_row
    __endasm;
}

void ui_draw_name(void) __naked
{
    __asm
        ld a, (_view_facts+17)
        or a
        jr z, dt_current_name
        call _view_name_edit
        jr dt_name_value
    dt_current_name:
        call _view_name
    dt_name_value:
        ex de, hl
        ld a, 5
        jp dt_setting
    __endasm;
}

static void draw_sounds(void) __naked
{
    __asm
        call _view_sound_mask
        ld h, l                 ; one bit a row, from bit 0
        xor a
    dn_row:
        ld de, _sound_off
        srl h
        jr nc, dn_text
        ld de, _sound_on
    dn_text:
        push hl
        push af
        call focus_at
        ld hl, _sound_labels
        call word_at
        pop af
        push af
        ld c, 23
        call cfg_row
        pop af
        push af
        ld c, 8
        ld e, 5
        call paint_row
        pop af
        pop hl
        inc a
        cp 5
        jr c, dn_row
        call clear_chat_row
        call focus_at
        ld a, 6
        call save_row
        ld a, 7
        call clear_chat_row
        inc a
        jp clear_chat_row
    __endasm;
}

void ui_draw_panel(void) __naked
{
    __asm
        ld a, (_view_facts+3)
        cp 5
        jr z, dp_settings
        cp 6
        jr z, dp_sounds
        cp 3
        jr nc, dp_card
        call _draw_saved
        jr dp_foot
    dp_settings:
        call _draw_settings
        jr dp_foot
    dp_sounds:
        call _draw_sounds
        jr dp_foot
    dp_card:
        call _draw_card
    dp_foot:
        ld a, 9
        call clear_chat_row
        ld a, (_view_facts+17)
        or a
        jr z, dp_regular_foot
        ld hl, (_name_help)
        jr dp_foot_pair
    dp_regular_foot:
        ld a, (_view_facts+3)
        cp 7
        jr c, dp_known
        ld a, 7
    dp_known:
        ld hl, _panel_foot
        call word_at            ; L = row 10, H = row 11
    dp_foot_pair:
        push hl
        ld a, l
        or a
        ld a, 10
        jr nz, dp_keys
        call clear_chat_row
        jr dp_tab
    dp_keys:
        ld h, 0
        call help_row
    dp_tab:
        pop hl
        ld l, h
        ld h, 0
        ld a, 11
        jp help_row
    __endasm;
}
