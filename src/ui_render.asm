; Adapted from SpecTalkZX, GPL-2.0-only. See THIRD_PARTY.md.
; Rendering instructions retained; font/theme data now embedded and scratch is BSS.
SECTION code_user
PUBLIC _clear_line, _clear_zone, _print_str64_char, _print_big_str
PUBLIC _ikkle_draw, _draw_badge, _draw_logo, _draw_divider, _frame_wait
PUBLIC _ui_reset_cache
PUBLIC _scroll_main_zone, _chat_cache
PUBLIC _rom_frames
defc _rom_frames = 0x5C78  ; FRAMES: the ROM ISR counts each frame_wait
EXTERN _g_ps64_y, _g_ps64_col, _g_ps64_attr, _current_theme, _theme_attrs
EXTERN ___sdcc_enter_ix
defc TA_MAIN_BG = 5
defc CHAT_CACHE_ROWS = 12     ; app.h CHAT_ROWS
defc CHAT_CACHE_WIDTH = 43    ; app.h CHAT_WIDTH + 3: marker, text and its kind
defc _frame_wait = frame_wait_plain
_ui_reset_cache:
    ld a, 255
    ld (cache_row_y), a
    ret

PUBLIC _v40_frame, _v40_menu_root, _v40_clock_char
EXTERN asm_dzx0_standard
; Expand the empty reference frame into the ULA display file once on full redraw.
_v40_frame:
    ld hl,v40_frame_data
    ld de,0x4000
    jp asm_dzx0_standard

; Restore the six exact root labels and highlight one 40px slot by attributes.
_v40_menu_root:
    push hl
    ld hl,v40_menu_strip
    ld de,0x52e1            ; row 23, scanline 2, cell 1
    ld a,4
v40_menu_scan:
    ld bc,30
    ldir
    ld e,0xe1
    inc d
    dec a
    jr nz,v40_menu_scan
    ld a,(_ui_menu_visible)
    or a
    jr nz,v40_menu_visible
    pop hl
    ret
v40_menu_visible:
    ld a,(_current_theme)
    dec a
    jr z,v40_menu_reference_attrs
    pop hl                  ; alternate palettes paint their own rail and focus
    jr v40_menu_action
v40_menu_reference_attrs:
    ld de,0x5ae0
    ld bc,32                ; include the cyan rounded ends
    ldir
    pop hl
    ld a,l
    or a
    jr z,v40_menu_action
    add a,a
    add a,a
    add a,l
    add a,0xe1
    ld e,a
    ld d,0x5a
    ld hl,0x5ae1
    ld b,5
v40_menu_focus:
    ld (hl),0x69
    ld a,0x4d
    ld (de),a
    inc hl
    inc de
    djnz v40_menu_focus
v40_menu_action:
    call taboption_focus_info
    ld a,c
    or a
    ret z
    ld a,(taboption_item_addr)
    cp d
    ret z
    ld l,a
    ld h,4                  ; final phase restores the action on a full redraw
    jp _netchesszx_asm_menu_roll

; Clock/status use the same BOWL glyph, one scanline higher than body text.
; Move only this half-cell so an adjacent character can be updated independently.
_v40_clock_char:
    call _print_str64_char
    call p64_get_scr_base
    call dbc_add_col
    ld c,0xf0
    bit 0,b
    jr z,v40_clock_move
    ld c,0x0f
v40_clock_move:
    ld b,7
v40_clock_scan:
    ld e,(hl)
    inc h
    ld a,(hl)
    xor e
    and c
    xor e
    dec h
    ld (hl),a
    inc h
    djnz v40_clock_scan
    ret

SECTION rodata_user
v40_frame_data:
    BINARY "v40-frame.zx0"
v40_menu_strip:
    BINARY "v40-menu.bin"
SECTION code_user

_compute_screen_base:
    ld h, a             ; save y
    and 0x07            ; y & 7
    rrca                ; *32
    rrca
    rrca
    ld l, a             ; L = (y&7) * 32
    ld a, h             ; restore y
    and 0x18            ; y & 0x18 (third select)
    or 0x40             ; | 0x40 (screen base high byte)
    ld h, a
    ret

; Compute attribute row base: HL = 0x5800 + A*32
; Input: A = row (0-23). Output: HL. Clobbers: DE.
_compute_attr_base:
    ld l, a
    call _l_mul32           ; HL = A * 32
    ld de, 0x5800
    add hl, de
    ret

; =============================================================================
; GLYPH DECOMPRESSOR
; Input: A = char (ASCII 32-127).
; Output: HL = glyph_buffer, containing 6 rows
;         with each 4px pattern copied into both nibbles.
; Preserves: BC, IX, IY.
; Destroys: AF, DE, HL.
; =============================================================================
unpack_glyph:
    ld de, glyph_buffer
unpack_glyph_de:
    push bc
    push de
    call packed_glyph_addr
    ld b, 3

ug_unpack_loop:
    ; byte = U:L. With t = byte ^ swapped(byte), both nibbles of t are U^L.
    ld a, (hl)
    rrca
    rrca
    rrca
    rrca
    xor (hl)
    ld c, a
    and 0x0F
    xor (hl)            ; U:U
    ld (de), a
    inc de
    ld a, c
    and 0xF0
    xor (hl)            ; L:L
    ld (de), a
    inc de
    inc hl
    djnz ug_unpack_loop

    pop hl
    pop bc
    ret

; A=ASCII32..127, HL=three packed row pairs. Clobbers BC, preserves DE/IX/IY.
packed_glyph_addr:
    ld l, a
    ld h, 0
    ld c, l
    ld b, h
    add hl, hl
    add hl, bc
    ld bc, font64_packed - 96
    add hl, bc
    ret

; =============================================================================
; GRAPHICS SYSTEM - FUNCTIONS
; =============================================================================

; -----------------------------------------------------------------------------
; Internal routine for clear_line/clear_zone
; input: A = line Y, C = attribute
; Preserves: IX, IY (already preserved by the caller)
; -----------------------------------------------------------------------------
cli_internal:
    push bc
    push de
    push hl
    push af

    ; Compute the screen address
    call _compute_screen_base
    ld d, h
    ld e, l

    ; Borrar 8 scanlines
    ld b, 8
cli_px_loop:
    push de
    push bc
    ld h, d
    ld l, e
    ld (hl), 0
    inc e
    ld bc, 31
    ldir
    pop bc
    pop de
    inc d
    djnz cli_px_loop

    ; Attributes via lookup table (keeps A for the clear_zone caller)
    pop af
    call _compute_attr_base

    ld (hl), c
    ld d, h
    ld e, l
    inc de
    ld bc, 31
    ldir

    pop hl
    pop de
    pop bc
    ret

; -----------------------------------------------------------------------------
; void clear_line(uint8_t y, uint8_t attr) __z88dk_callee
; Stack: [ret][y][attr]
; -----------------------------------------------------------------------------
_clear_line:
    pop de              ; return
    pop hl              ; L = y, H = attr
    push de             ; restore return address
    ld a, l
    ld c, h
    jp cli_internal

; -----------------------------------------------------------------------------
; void clear_zone(uint8_t start, uint8_t lines, uint8_t attr) __z88dk_callee
; Stack: [ret][start][lines][attr] (sdcc_iy byte-packed)
; -----------------------------------------------------------------------------
_clear_zone:
    pop de              ; return
    pop bc              ; C = start, B = lines
    pop hl              ; L = attr (1B param, reads one byte past args)
    dec sp              ; compensate the byte over-read
    push de             ; restore return address
    ld a, c             ; start
    ld c, l             ; attr

    ; If lines == 0, leave. inc/dec keeps B and sets Z without touching A.
    inc b
    dec b
    ret z

cz_loop:
    call cli_internal
    inc a
    djnz cz_loop
    ret

; =============================================================================
; 64-COLUMN PRINTING
; =============================================================================

; -----------------------------------------------------------------------------
; Cache helper: returns the screen row base from the cache and refreshes attr on a miss.
; Input: (none, uses _g_ps64_y and cache_row_y)
; Output: HL = base addr
; Destroys: AF, DE (only on a cache miss)
; -----------------------------------------------------------------------------
p64_get_scr_base:
    ld a, (_g_ps64_y)
    ld hl, cache_row_y
    cp (hl)
    jr nz, p64_scr_miss
    ld hl, (cache_scr_base)
    ret
p64_scr_miss:
    ld (hl), a             ; A = g_ps64_y, HL = &cache_row_y
    ld b, a
    call _compute_screen_base
    ld (cache_scr_base), hl
    ld a, b
    push hl                ; Guardar screen base
    call _compute_attr_base
    ld (cache_atr_base), hl
    pop hl                 ; Devolver screen base
    ret

; -----------------------------------------------------------------------------
; void print_str64_char(uint8_t ch) __z88dk_fastcall
; Draw a 4-pixel character with the 64-column font
; Input: L = ASCII character
; No preserva: AF, BC, DE, HL
; Preserves: IY (unused)
; -----------------------------------------------------------------------------
_print_str64_char:
    ; Validate character. Space/control/high bytes use direct clear path.
    ld a, l
    cp 33
    jr c, p64_space_path
    cp 130                  ; 128..129: chat-mark triangles after the font
    jr nc, p64_space_path

p64_not_space:
    ; Locate the packed glyph (3 bytes = 6 scanlines).
    call packed_glyph_addr  ; Input: A = char, Output: HL = packed glyph
    push hl                 ; Save the packed font pointer

    ; Obtener screen base (cache o lookup)
    call p64_get_scr_base   ; HL = screen row base
    call dbc_add_col        ; HL += col/2, B = col (for parity)

    pop de                  ; DE = packed font pointer

    ; Decidir lado izquierdo o derecho
    bit 0, b
    jr nz, p64_right

    ; === LEFT SIDE (even column) ===
    ld a, (hl)
    and 0x0F                ; Conservar nibble derecho
    ld (hl), a
    inc h

    ld b, 3
p64_left_loop:
    ld a, (de)
    xor (hl)
    and 0xF0                ; Take the font's upper nibble (U_g:0)
    xor (hl)                ; Merge with the screen's right nibble
    ld (hl), a
    inc h
    ld a, (de)
    rlca
    rlca
    rlca
    rlca
    xor (hl)
    and 0xF0                ; Take the font's lower nibble (L_g:0)
    xor (hl)
    ld (hl), a
    inc de
    inc h
    djnz p64_left_loop
    ld a, (hl)
    and 0x0F                ; Bottom padding: clear left nibble only
    ld (hl), a
    jr p64_set_attr

p64_right:
    ; === RIGHT SIDE (odd column) ===
    ld a, (hl)
    and 0xF0                ; Keep the left nibble
    ld (hl), a
    inc h

    ld b, 3
p64_right_loop:
    ld a, (de)
    rrca
    rrca
    rrca
    rrca
    xor (hl)
    and 0x0F                ; Take the font's upper nibble (0:U_g)
    xor (hl)                ; Merge with the screen's left nibble
    ld (hl), a
    inc h
    ld a, (de)
    xor (hl)
    and 0x0F                ; Take the font's lower nibble (0:L_g)
    xor (hl)
    ld (hl), a
    inc de
    inc h
    djnz p64_right_loop
    ld a, (hl)
    and 0xF0                ; Bottom padding: clear right nibble only
    ld (hl), a

p64_set_attr:
    ; cache_atr_base stays valid after p64_get_scr_base
    ld hl, (cache_atr_base)

    ld a, (_g_ps64_col)
    srl a
    add a, l
    ld l, a

    ; Write the attribute only if it changes (avoids a redundant store)
    ld a, (_g_ps64_attr)
    cp (hl)
    ret z
    ld (hl), a
    ret

p64_space_path:
    ; Obtener screen base (cache o lookup)
    call p64_get_scr_base   ; HL = screen row base
    call dbc_add_col        ; HL += col/2, B = col (for parity)

    ; Space clear (8 scanlines): C = nibble preserve mask
    ; Even col (bit0=0) -> AND 0x0F ; odd col (bit0=1) -> AND 0xF0
    bit 0, b
    ld c, 0xF0
    jr nz, p64_space_clear
    ld c, 0x0F
p64_space_clear:
    ld b, 8
p64_space_loop:
    ld a, (hl)
    and c
    ld (hl), a
    inc h
    djnz p64_space_loop
    jr p64_set_attr

; -----------------------------------------------------------------------------
; -----------------------------------------------------------------------------
; void draw_big_char(uint8_t ch) __z88dk_fastcall
; Double-height 4px character renderer for banner.
; Input: L = char. Uses: _g_ps64_y (top row), _g_ps64_col, _g_ps64_attr
; Destroys: AF, BC, DE, HL. Preserves: IY
_draw_big_char:
    ld a, l
    cp 32
    jr c, dbc_force_space
    cp 128
    jr c, dbc_valid
dbc_force_space:
    ld a, 32
dbc_valid:
    call unpack_glyph
    ex de, hl
    ld a, (_g_ps64_y)
    push af
    call _compute_screen_base
    call dbc_add_col
    call dbc_render_top
    pop af
    inc a
    call _compute_screen_base
    call dbc_add_col
    call dbc_render_bot
    ; Attribute cells cover both 4px halves, so set the touched physical cell
    ; for both rows after the bitmap write.
    ld a, (_g_ps64_y)
    call _compute_attr_base
    call dbc_add_col
    ld a, (_g_ps64_attr)
    call banner_top_attr
    ld (hl), a
    and 0xBF
    ld de, 32
    add hl, de
    ld (hl), a
    ret

; HIGH keeps both halves at normal brightness; other themes retain the gradient.
banner_top_attr:
    push bc
    ld b, a
    ld a, (_current_theme)
    cp 4
    ld a, b
    pop bc
    jr z, bta_alto
    or 0x40
    ret
bta_alto:
    and 0xBF
    ret

; Six open stripes and an inset square, confined to the existing 16px banner.
PUBLIC _draw_alto_stripes
_draw_alto_stripes:
    ld hl, 0x4200          ; y=2
    ld b, 11              ; y=2..12
alto_scanline:
    push bc
    push hl
    bit 0, h
    jr nz, alto_vertical
    ex de, hl
    ld hl, alto_stripe
    ld bc, 32
    ldir
    jr alto_next
alto_vertical:
    ld (hl), 0x04         ; x=5
    inc l
    ld (hl), 0x01         ; x=15
alto_next:
    pop hl
    pop bc
    inc h
    ld a, h
    cp 0x48
    jr nz, alto_row_ready
    ld h, 0x40
    ld l, 32              ; y=8
alto_row_ready:
    djnz alto_scanline
    ld hl, 0xFFE7         ; square top/bottom, x=5..15
    ld (0x4200), hl
    ld (0x4420), hl
    ret
; The 74px gap x=91..164 fits the centered logo.
alto_stripe:
    defb 0xE4,0x01,0x3F,0xFF,0xFF,0xFF,0xFF,0xFF
    defb 0xFF,0xFF,0xFF,0xE0,0,0,0,0
    defb 0,0,0,0,0x07,0xFF,0xFF,0xFF
    defb 0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF

; Shared: HL += col/2, and B = col (for parity test by caller).
; Caller draw_big_char ignores B post-call (dbc_render_top/bot reload `ld b, 3`).
; Caller _print_str64_char needs B = col for `bit 0, b`.
dbc_add_col:
    ld a, (_g_ps64_col)
    ld b, a
    srl a
    ; screen row base L is a multiple of 32; col/2 0..31 never carries into H
    add a, l
    ld l, a
    ret

; Copy B glyph bytes, each to two scanlines, keeping only the C nibble of each.
dbc_core:
    ld a, (de)
    xor (hl)
    and c
    xor (hl)
    ld (hl), a
    inc h
    ld a, (de)
    xor (hl)
    and c
    xor (hl)
    ld (hl), a
    inc h
    inc de
    djnz dbc_core
    ret

; Clear the C nibble on 2 scanlines, advance HL.
; Trailing inc h is harmless for bot callers (HL not used after ret).
dbc_mask_2sc:
    ld a, c
    cpl
    and (hl)
    ld (hl), a
    inc h
    ld a, c
    cpl
    and (hl)
    ld (hl), a
    inc h
    ret

; C = nibble owned by the current column: high for even, low for odd.
dbc_take_mask:
    ld a, (_g_ps64_col)
    rra
    ld c, 0xF0
    ret nc
    ld c, 0x0F
    ret

dbc_render_top:
    call dbc_take_mask
    call dbc_mask_2sc
    ld b, 3
    jr dbc_core

dbc_render_bot:
    call dbc_take_mask
    ld b, 3
    call dbc_core
    jr dbc_mask_2sc

; =============================================================================
; IKKLE-4 FONT DATA (nibble-packed, 128 bytes, uppercase only)
; =============================================================================
; Jack Oatley's "Ikkle-4" font (public domain), 4px wide x 4px tall.
; OuijaZX keeps each glyph in the right three pixels of its cell, so text at
; column 0 starts one pixel from the screen edge; # % & are 3px boxes.
; Only chars 32-95 stored (64 entries). Chars >= 96 folded by renderer.
; Each byte packs 2 scanlines: high nibble = scanline N, low = scanline N+1.
; -----------------------------------------------------------------------------
_ikkle_packed:
ikkle_packed:
    DEFB 0x00,0x00,0x44,0x04,0x04,0x00,0x75,0x70,0x22,0x72,0x75,0x70,0x75,0x70,0x04,0x00
    DEFB 0x24,0x42,0x42,0x24,0x52,0x50,0x02,0x72,0x00,0x06,0x00,0x60,0x00,0x04,0x12,0x24
    DEFB 0x75,0x57,0x62,0x27,0x71,0x27,0x73,0x17,0x45,0x71,0x76,0x16,0x76,0x57,0x71,0x24
    DEFB 0x77,0x57,0x75,0x37,0x04,0x04,0x02,0x06,0x03,0x43,0x06,0x06,0x06,0x16,0x73,0x02
    DEFB 0x27,0x25,0x75,0x75,0x77,0x57,0x64,0x46,0x65,0x57,0x76,0x47,0x74,0x64,0x74,0x57
    DEFB 0x57,0x55,0x22,0x22,0x22,0x26,0x56,0x55,0x44,0x46,0x57,0x75,0x65,0x55,0x75,0x57
    DEFB 0x75,0x74,0x75,0x71,0x75,0x65,0x76,0x17,0x72,0x22,0x55,0x57,0x55,0x52,0x55,0x77
    DEFB 0x52,0x25,0x57,0x22,0x73,0x47,0x64,0x46,0x42,0x21,0x62,0x26,0x27,0x22,0x00,0x06

; void ikkle_draw(uint8_t y, uint8_t start_col, const char *str, uint8_t attr)
; Stack: [IX+4]=y, [IX+5]=start_col, [IX+6,7]=str, [IX+8]=attr.
; Draws Ikkle-4 glyphs at scanlines 2..5 of the chosen 8px text row; y | 0x80 (IKKLE_LOW)
; draws them at 3..6.
_ikkle_draw:
    call ___sdcc_enter_ix

    ; T-36: the row's scanline and attribute bases once, not per character.
    ld a, (ix+4)
    call _compute_screen_base   ; ignores bit 7
    inc h
    inc h                       ; scanline 2
    bit 7, (ix+4)
    jr z, id_scan2
    inc h                       ; IKKLE_LOW: scanline 3
id_scan2:
    ld (ikkle_screen), hl
    ld a, (ix+4)
    and 0x1F                    ; drop IKKLE_LOW
    call _compute_attr_base
    ld (ikkle_attr), hl

    ld l, (ix+6)
    ld h, (ix+7)                ; HL = str
    ld c, (ix+5)                ; C = current 64-col column

id_char_loop:
    ld a, c
    cp 64
    jr nc, id_done

    ld a, (hl)
    or a
    jr z, id_done

    push hl

    ld a, c
    srl a
    ld b, a                     ; B = physical x byte

    ld a, (hl)
    cp 32
    jr c, id_set_attr_space
    cp 128
    jr nc, id_set_attr_space
    cp 96
    jr c, id_no_fold
    sub 32                      ; lowercase -> uppercase
id_no_fold:
    sub 32
    add a, a
    ld e, a
    ld d, 0
    ld hl, ikkle_packed
    add hl, de
    ld d, (hl)
    inc hl
    ld e, (hl)

    ld hl, (ikkle_screen)
    ld a, b
    add a, l
    ld l, a

    call ikkle_blit_de_hl

id_set_attr_space:
id_set_attr_drawn:
    ld hl, (ikkle_attr)
    ld a, b
    add a, l
    ld l, a
    ld a, (ix+8)
    ld (hl), a

    pop hl
    inc hl
    inc c
    jp id_char_loop

id_done:
    pop ix
    ret

; Draw one packed Ikkle-4 glyph.
; Input: HL = screen byte for scanline 2, DE = packed glyph, C = 64-col x.
ikkle_blit_de_hl:
    bit 0, c
    jr nz, ib_odd_col
    call ib_even_pair
    ld d, e
ib_even_pair:
    ld a, d
    xor (hl)
    and 0xF0
    xor (hl)
    ld (hl), a
    inc h
    ld a, d
    rlca \ rlca \ rlca \ rlca
    xor (hl)
    and 0xF0
    xor (hl)
    ld (hl), a
    inc h
    ret

ib_odd_col:
    call ib_odd_pair
    ld d, e
ib_odd_pair:
    ld a, d
    rrca \ rrca \ rrca \ rrca
    xor (hl)
    and 0x0F
    xor (hl)
    ld (hl), a
    inc h
    ld a, d
    xor (hl)
    and 0x0F
    xor (hl)
    ld (hl), a
    inc h
    ret

; =============================================================================
; void draw_logo(void): 80x16 mask, left-aligned or centered in ALTOX's gap.
; OR preserves the stripes in the outer three pixels; attributes come from clear_line.
; Clobbers AF, BC, DE, HL; preserves IX/IY and interrupt state.
_draw_logo:
    ld hl, logo_bitmap
    ld de, 0x4000
    ld a, (_current_theme)
    cp 4
    jr nz, logo_start
    ld e, 11
logo_start:
    ld c, 16
logo_scan:
    push de
    ld b, 10
logo_byte:
    ld a, (de)
    or (hl)
    ld (de), a
    inc hl
    inc e
    djnz logo_byte
    pop de
    inc d
    ld a, d
    cp 0x48
    jr nz, logo_next
    ld d, 0x40
    ld a, e
    add a, 32
    ld e, a
logo_next:
    dec c
    jr nz, logo_scan
    ret
logo_bitmap:
    BINARY "../assets/logo.bin"

; void draw_badge(void)
; Spectranext stripe badge from assets/badge-spectranext.scr (T-21): ten cells
; alternate two bitmaps under fixed attributes; banner row 1 repeats row 0 one
; cell to the left. T-25 moves it one cell right: row 0 uses cells 23..31 and
; loses its tenth cell at the screen edge, row 1 uses cells 22..31.
; Clobbers AF, BC, DE, HL.
; =============================================================================
_draw_badge:
    ld hl, 0x4017
    call badge_row
    ld hl, 0x4036
badge_row:
    ld de, badge_attrs
    ld b, 10
badge_cell:
    ld a, l
    and 0x1F
    ret z                   ; past cell 31: clip without changing B's bitmap parity
    push bc
    push hl
    ld a, (de)
    inc de
    push de
    ld h, 0x58              ; banner rows 0..1: attribute low byte = bitmap low byte
    ld (hl), a
    ld h, 0x40
    ld de, badge_bitmap
    bit 0, b                ; B = 10, 8, ... selects the first bitmap
    jr z, badge_scan_start
    ld de, badge_bitmap + 8
badge_scan_start:
    ld b, 8
badge_scan:
    ld a, (de)
    ld (hl), a
    inc de
    inc h
    djnz badge_scan
    pop de
    pop hl
    inc l
    pop bc
    djnz badge_cell
    ret

badge_bitmap:
    defb 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFD, 0xFE, 0xF5
    defb 0x05, 0x2B, 0x17, 0xAF, 0x5F, 0xBF, 0x7F, 0xFF
badge_attrs:
    defb 0x50, 0x42, 0x72, 0x56, 0x66, 0x74, 0x6C, 0x65, 0x45, 0x68

; void draw_divider(void)
; Vertical rule x=76, y=26..167, in cell 9 of rows 3..20, down to the status bar; it
; crosses the full-width rule at y=33 (row 4, scanline 1), whose cell 9 it restores.
_draw_divider:
    ld a, (_current_theme)
    cp 4
    ld a, (_theme_attrs + 14)
    jr nz, divider_base
    ld a, (_theme_attrs + TA_MAIN_BG)
divider_base:
    ld hl, 0x5869           ; row 3, cell 9
    ld de, 32
    ld b, 18
divider_attr_row:
    ld (hl), a
    add hl, de
    djnz divider_attr_row
    ld hl, 0x4069           ; y=24, cell 9
    ld b, 24
divider_line:
    ld a, b
    sub 26
    cp 168 - 26
    ld a, 0
    jr nc, divider_put      ; y=24..25 stay clear
    ld a, 0x08              ; x=76
divider_put:
    ld (hl), a
    inc h
    ld a, h
    and 7
    jr nz, divider_next
    ld a, l
    add a, 32
    ld l, a
    jr c, divider_next
    ld a, h
    sub 8
    ld h, a
divider_next:
    inc b
    ld a, b
    cp 168
    jr nz, divider_line
    ld a, 0xFF
    ld (0x4189), a          ; the crossing: y=33, cell 9
    ret

; void print_big_str(uint8_t y, uint8_t col, const char *s, uint8_t attr) __z88dk_callee
; Sets g_ps64_y, g_ps64_col, g_ps64_attr, then loops calling draw_big_char per char.
; Stack: [ret 2B] [y 1B] [col 1B] [s 2B] [attr 1B] = 7 bytes
_print_big_str:
    pop de              ; DE = return addr
    pop bc              ; C = y, B = col (two uint8_t, byte-packed in one pop)
    pop hl              ; HL = s (pointer, 2B)
    ld a, c
    ld (_g_ps64_y), a
    ld a, b
    ld (_g_ps64_col), a
    ; attr is 1 byte remaining on stack
    pop bc              ; C = attr (1B param, reads 1B extra from caller)
    dec sp              ; FIX: compensate extra byte consumed by pop
    push de             ; push return addr back
    ld a, c
    ld (_g_ps64_attr), a
pbs_loop:
    ld a, (hl)
    or a
    ret z               ; null -> done, ret to caller
    push hl             ; save string pointer
    ld l, a             ; fastcall arg for draw_big_char
    call _draw_big_char
    ld hl, _g_ps64_col
    inc (hl)            ; g_ps64_col++
    pop hl              ; restore string pointer
    inc hl              ; next char
    jr pbs_loop

; SpecTalkZX bounded status string helper.
PUBLIC _sb_append
_sb_append:
    pop af                  ; return
    pop hl                  ; dst
    pop de                  ; src
    pop bc                  ; limit
    push af                 ; callee-cleaned stack now has only return

sba_loop:
    ; 1. Check the limit: if (dst >= limit) exit
    ; Compare HL with BC through a temporary subtraction
    push hl
    or a                    ; Clear carry
    sbc hl, bc              ; HL = dst - limit
    pop hl
    ret nc                  ; No carry: dst >= limit, leave

    ; 2. Read the source
    ld a, (de)
    or a
    ret z                   ; NULL: end of the string

    ; 3. Copiar
    ld (hl), a
    inc hl
    inc de
    jr sba_loop

; HL = L * 32.
_l_mul32:
    ld h, 0x00
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ret

; Move only the 21 interior chat cells on rows 5..16, bitmap and attributes.
; L > 0 scrolls up by L display rows; L = 0 scrolls down by one.
; The matching row cache moves too. Return the first newly exposed row.
_scroll_main_zone:
    ld c, l                 ; source = destination + L
    ld a, CHAT_CACHE_ROWS
    sub l
    ld b, a                 ; 12 - L rows move
    ld a, l
    or a
    ld a, 5
    jr nz, smz_row_loop
    ld bc, ((CHAT_CACHE_ROWS - 1) << 8) | 255           ; 11 rows; source = destination - 1
    ld a, 5 + CHAT_CACHE_ROWS - 1
smz_row_loop:
    push bc
    push af                 ; A = destination row
    call _compute_screen_base
    ld a, l
    or 1
    ld e, a
    ld d, h
    pop af
    push af
    add a, c
    call _compute_screen_base
    ld a, l
    or 1
    ld l, a
    ld b, 8
smz_scanline_loop:
    push bc
    push hl
    push de
    ld bc, 21
    ldir
    pop de
    pop hl
    pop bc
    inc d
    inc h
    djnz smz_scanline_loop
    ld a, h                 ; H = $48/$50/$58 past the third's 8 scanlines
    rrca
    rrca
    rrca
    and 3
    add a, 0x57             ; attribute row $58 + third; L keeps row & 7 and cell 1
    ld h, a
    ld a, d
    rrca
    rrca
    rrca
    and 3
    add a, 0x57
    ld d, a
    ld c, 21                ; B = 0 after DJNZ
    ldir
    pop af
    pop bc
    inc a                   ; next destination: up
    bit 7, c
    jr z, smz_next
    sub 2                   ; down
smz_next:
    djnz smz_row_loop
    sub 5                   ; A = the first entering chat row: 12 - L up, 0 down
    jr z, smz_cache_down
    ld b, c                 ; C = L: the cache keeps rows L..11
    ld hl, _chat_cache
    ld de, CHAT_CACHE_WIDTH
smz_cache_skip:
    add hl, de
    djnz smz_cache_skip
    ex de, hl               ; DE = first row kept
    ld hl, _chat_cache + CHAT_CACHE_ROWS * CHAT_CACHE_WIDTH
    or a
    sbc hl, de
    ld b, h
    ld c, l                 ; BC = (12 - L) rows
    ex de, hl
    ld de, _chat_cache
    ldir
    ld l, a
    ret
smz_cache_down:
    ld bc, (CHAT_CACHE_ROWS - 1) * CHAT_CACHE_WIDTH
    ld hl, _chat_cache + (CHAT_CACHE_ROWS - 1) * CHAT_CACHE_WIDTH - 1
    ld de, _chat_cache + CHAT_CACHE_ROWS * CHAT_CACHE_WIDTH - 1
    lddr
    ld l, a
    ret


; NetChessZX 66150ddd taboption.asm + timer_roll.asm, GPL-2.0-only.
; Original descriptor, callback dispatch, focus and four-phase Ikkle rolling.
; Adaptations: resident BSS/font, five Ouija tabs with 6-character labels (T-25;
; CONFIG and ABOUT are direct tabs; the C side rewrites binary labels in RAM before
; each EDIT), tabs every eight columns, row-2 renderer, cooperative Ouija network
; pump; omit chess/about dependencies and clock entries.
PUBLIC _taboption_init, _taboption_key, _taboption_hide, _taboption_cursor, _ui_menu_counts
PUBLIC _tab_shift
PUBLIC _ui_menu_toggle
EXTERN _spectrum_render_menu, _ui_menu_tabs, _ui_menu_labels
EXTERN _net_poll, _app_tick, _ui_tick
EXTERN _app_menu_state_online, _app_menu_state_away, _app_menu_state_busy
EXTERN _app_menu_favorite, _app_menu_block, _app_menu_forget, _app_menu_clear, _app_menu_filter
EXTERN _app_menu_theme1, _app_menu_theme2, _app_menu_theme3, _app_menu_theme4
EXTERN _app_menu_config, _app_menu_help, _app_menu_about
DEFC TABOPTION_WIDTH = 6
DEFC taboption_cache = timer_roll_buffer + 5
DEFC timer_roll_strip = taboption_cache + TABOPTION_WIDTH
DEFC timer_roll_font = ikkle_packed
DEFC NETCHESSZX_MENU_FILE_TEXT_COL = 0
DEFC _spectrum_frame_wait = _frame_wait
_taboption_init:
    xor a
    ld (_ui_menu_visible), a
    ld (_ui_menu_focus), a
    ld (_ui_menu_item), a
    ret
_spectrum_uart_background_pump:
    call _net_poll
    call _app_tick
    jp _ui_tick

; NetChessZX panel_draw.inc draw_menu_cursor: preserve attributes.
_taboption_cursor:
    ld a, l
    call taboption_find_tab
    ret nc
    ; Tabs start on even columns (text column 0, eight per tab). Invert
    ; x = 4*col .. 4*col + 4*len + 2: T-27 draws the glyphs one pixel right of their
    ; cells, so two blank pixels before them and two after.
    srl c
    srl b
    sbc a, a
    and 0x1e
    or 0xe0
    ld e, a
    set 6, c
    ld h, 0x41
dmc_scan_loop:
    ld l, c
    push bc
dmc_mid_loop:
    ld a, (hl)
    cpl
    ld (hl), a
    inc l
    djnz dmc_mid_loop
    pop bc
    ld a, (hl)
    xor e
    ld (hl), a
    inc h
    ld a, h
    cp 0x47
    jr nz, dmc_scan_loop
    ret

; T-27: moves a tab name drawn by ikkle_draw (row 2, scanlines 2..5, bytes 4*L..+2)
; one pixel right; the last glyph's edge pixel becomes bit 7 of the blank gap byte.
_tab_shift:
    ld a, l
    add a, a
    add a, a
    or 0x40
    ld l, a
    ld h, 0x42
    ld b, 4
ts_scan:
    ld e, l
    srl (hl)
    inc l
    rr (hl)
    inc l
    rr (hl)
    inc l
    sbc a, a
    and 0x80
    ld (hl), a
    ld l, e
    inc h
    djnz ts_scan
    ret

_taboption_hide:
_spectrum_gui_hide_menu:
    ld hl,taboption_visible_addr
    ld a,(hl)
    or a
    ret z
    xor a
    ld (hl),a
    ld l,a
    jp _spectrum_render_menu

_netchesszx_asm_menu_roll:
    push ix
    ld a,h
    or 0x20
    ld (timer_roll_buffer),a
    push hl
    ld a,(taboption_item_addr)
    call taboption_label_ptr
    ld de,taboption_cache
    ld bc,TABOPTION_WIDTH
    ldir
    pop bc
    ld a,c
    call taboption_label_ptr
    push hl
    ld a,(taboption_focus_addr)
    call taboption_find_tab
    pop hl
    ld ix,timer_roll_buffer
    ld de,taboption_cache
    ld a,0x52              ; menu row 23, scanline 2
    jp tr_start

; T-25: binary labels show the action they will take. L = flags, bit 0 first; each
; ui_menu_toggles entry is the label offset (id * 6), the off text and the on text.
_ui_menu_toggle:
    ld c,l
    ld hl,ui_menu_toggles
umt_entry:
    ld a,(hl)
    or a
    ret z
    inc hl
    ld de,_ui_menu_labels
    add a,e
    ld e,a
    adc a,d
    sub e
    ld d,a
    push hl
    rr c
    jr nc,umt_copy
    ld a,l
    add a,TABOPTION_WIDTH
    ld l,a
    jr nc,umt_copy
    inc h
umt_copy:
    push bc
    ld bc,TABOPTION_WIDTH
    ldir
    pop bc
    pop hl
    ld de,2 * TABOPTION_WIDTH
    add hl,de
    jr umt_entry

taboption_label_ptr:                ; HL = labels + 6 * A (A <= 42)
    ld e,a
    add a,a
    add a,e
    add a,a
    ld hl,taboption_menu
    inc hl
    inc hl
    inc hl
    ld c,(hl)
    inc hl
    ld h,(hl)
    add a,c
    ld l,a
    adc a,h
    sub l
    ld h,a
    ret

_taboption_key:
    ld a,l
    cp 0x90
    jr nz,taboption_key_visible
    jr taboption_key_toggle
taboption_key_visible:
    ld a,(taboption_visible_addr)
    or a
    ret z
    ld a,l
    cp 0x81
    jr c,taboption_key_enter_test
    sub 0x81
    cp 4
    jr nc,taboption_key_zero
    cp 2
    jr c,taboption_key_roll
    sub 2
    jr taboption_key_move
taboption_key_enter_test:
    cp 13
    jp z,taboption_key_enter
    cp 32
    jp z,taboption_key_enter
    jr taboption_key_zero

taboption_key_toggle:
    ld a,(taboption_visible_addr)
    xor 1
    ld (taboption_visible_addr),a
    jr z,taboption_key_render
    xor a
    ld (taboption_focus_addr),a
    ld (taboption_item_addr),a
taboption_key_render:
    call _spectrum_render_menu
    jr taboption_key_zero

taboption_key_move:
    push af
    ld a,2
    call taboption_key_roll
    pop de                          ; direction and flags saved before the roll
    ld a,(taboption_visible_addr)   ; the network pump can close the menu mid-roll
    or a
    jr z,taboption_key_zero         ; keep the focus already painted by hide
    push de
    call taboption_focus_info
    pop af
    ld a,(taboption_focus_addr)
    jr nz,taboption_key_move_right
    dec a
    jp p,taboption_key_moved
    ld a,b
    dec a
    jr taboption_key_moved
taboption_key_move_right:
    inc a
    cp b
    jr c,taboption_key_moved
    xor a
taboption_key_moved:
    ld (taboption_focus_addr),a
    call taboption_select_root
    jr taboption_key_render

taboption_key_zero:
    ld l,0
    ret

taboption_key_roll:
    push af
    call taboption_focus_info
    pop hl
    inc c
    dec c
    jr z,taboption_key_zero
    ld a,(taboption_item_addr)
    ld b,a
    bit 1,h
    jr z,taboption_key_roll_ud
    cp d
    jr z,taboption_key_zero
    ld a,d
    ld h,0x41
    jr taboption_key_roll_next
taboption_key_roll_ud:
    sub d
    dec h
    ld h,1
    jr z,taboption_key_roll_down
    ld h,0x41
    or a
    jr z,taboption_key_roll_last  ; up from the group name goes to its last action
    dec a
    jr nz,taboption_key_roll_add
taboption_key_roll_last:
    ld a,c
    jr taboption_key_roll_add
taboption_key_roll_down:
    cp c
    jr c,taboption_key_roll_inc
    xor a
taboption_key_roll_inc:
    inc a
taboption_key_roll_add:
    add a,d
taboption_key_roll_next:
    ld l,a
taboption_key_roll_phase:
    push hl
    call _netchesszx_asm_menu_roll
    pop hl
    inc h
    ld a,h
    and 7
    cp 5
    jr z,taboption_key_roll_done
    push hl
    call _spectrum_frame_wait
    call _spectrum_uart_background_pump
    pop hl
    ld a,(taboption_visible_addr)   ; a request under the cursor closed the menu
    or a                            ; inside the pump: paint and store nothing more
    jr z,taboption_key_zero
    jr taboption_key_roll_phase
taboption_key_roll_done:
    ld a,l
    ld (taboption_item_addr),a
    jr taboption_key_zero

taboption_key_enter:
    call taboption_focus_info
    ld a,c
    or a
    jr z,tke_idx
    ld a,(taboption_item_addr)
    sub d
    jr nz,tke_action
    ld a,1                    ; ENTER on a group reveals its first action
    jp taboption_key_roll
tke_action:
    dec a
tke_idx:
    add a,e
    add a,a
    add a,b
    add a,5
    ld e,a
    ld d,0
    ld hl,taboption_menu
    add hl,de
    ld e,(hl)
    inc hl
    ld d,(hl)
    push de
    call _spectrum_gui_hide_menu
    ld hl,taboption_key_zero
    ex (sp),hl
    jp (hl)

taboption_select_root:
    call taboption_focus_info
    ld a,c
    or a
    jr z,tsr_set
    ld a,d
tsr_set:
    ld (taboption_item_addr),a
    ret

; Output:
;   B = tab_count
;   C = sub_count of focused tab
;   D = root_label_id of focused tab
;   E = base callback index of focused tab
taboption_focus_info:
    ld hl,taboption_menu
    ld b,(hl)
    ld de,5
    add hl,de
    ld e,d
    ld a,(taboption_focus_addr)
    cp b
    jr c,tfi_focus_ok
    xor a
    ld (taboption_focus_addr),a
tfi_focus_ok:
    ld c,a
    inc c
    jr tfi_next
tfi_loop:
    ld a,(hl)
    or a
    jr z,tfi_direct
    add a,d
    inc a
    ld d,a
    ld a,(hl)
    DEFB 0xfe
tfi_direct:
    inc a
    add a,e
    ld e,a
    inc hl
tfi_next:
    dec c
    jr nz,tfi_loop
    ld c,(hl)
    ret

; Input: A = tab index
; Output: Carry = 1 if A < tab_count, B = len, C = start_col
taboption_find_tab:
    cp 6
    ret nc
    add a,a                 ; BOWL/Ikkle columns: 4 + tab*10
    ld c,a
    add a,a
    add a,a
    add a,c
    add a,4
    ld c,a
    ld b,TABOPTION_WIDTH
    scf
    ret

tr_start:
    ld (timer_roll_buffer+4),a
tr_compare:
    ld a,(de)
    bit 5,(ix+0)
    jr nz,tr_changed
    cp (hl)
    jr z,tr_unchanged
tr_changed:
    ex af,af'
    push bc
    push de
    push hl
    ld a,(ix+0)
    or 0x80
    ld (ix+0),a
    and 7
    jr z,tr_skip
    cp 4
    jr nz,tr_keep_old
    ld a,(hl)
    ld (de),a
tr_keep_old:
    ld a,c
    srl a
    ld l,a
    ld a,0xe0                ; row 23 starts at low address $e0
    or l
    ld (timer_roll_buffer+3),a
    srl c
    sbc a,a
    xor 0xf0                 ; glyph mask for an aligned half-cell
    ld (timer_roll_buffer+2),a
    ld de,timer_roll_strip
    bit 6,(ix+0)
    jr nz,tr_pack_reverse
    ex af,af'
    call tr_pack_glyph
    pop hl
    push hl
    ld a,(hl)
    call tr_pack_glyph
    jr tr_packed
tr_pack_reverse:
    pop hl
    push hl
    ld a,(hl)
    call tr_pack_glyph
    ex af,af'
    call tr_pack_glyph
tr_packed:
    ld a,(ix+0)
    and 7
    bit 6,(ix+0)
    jr z,tr_paint_phase
    cpl
    add a,5
tr_paint_phase:
    call tr_paint
    pop hl
    pop de
    pop bc
    jr tr_unchanged
tr_skip:
    pop hl
    pop de
    pop bc
tr_unchanged:
    inc hl
    inc de
    inc c
    djnz tr_compare
    pop ix
    ret

; A=q (1..4). Source is strip+q; mask at +2, dest at +3. Each row rotates one pixel
; right; a right-nibble glyph (mask bit 0) ends in bit 7 of the next byte.
tr_paint:
    ld c,a
    ld b,0
    ld hl,timer_roll_strip
    add hl,bc
    ex de,hl
    ld hl,(timer_roll_buffer+3)
    ld a,(timer_roll_buffer+2)
    ld c,a
    ld b,4
tr_paint_row:
    ld a,(de)
    xor (hl)
    and c
    xor (hl)
    ld (hl),a
    inc de
    inc h
    djnz tr_paint_row
    ret

; Existing packed font -> four repeated-nibble rows. Caller owns rendering.
tr_pack_glyph:
    cp 33
    jr c,tr_space
    cp 128
    jr nc,tr_space
    cp 96
    jr c,tr_upper
    sub 32
tr_upper:
    sub 32
    add a,a
    ld l,a
    ld h,0
    ld bc,timer_roll_font
    add hl,bc
    ld b,2
tr_pack_pair:
    ld a,(hl)
    ld c,a
    rrca
    rrca
    rrca
    rrca
    xor c
    ld c,a
    and 15
    xor (hl)
    ld (de),a
    inc de
    xor c
    ld (de),a
    inc de
    inc hl
    djnz tr_pack_pair
    ret
tr_space:
    xor a
    ld b,4
tr_blank_row:
    ld (de),a
    inc de
    djnz tr_blank_row
    ret

taboption_menu:
    defb 6
    defw _ui_menu_tabs
    defw _ui_menu_labels
_ui_menu_counts:                    ; options per tab; 0 = direct tab, one callback
    defb 3, 5, 4, 0, 0, 0
    defw _app_menu_state_online, _app_menu_state_away, _app_menu_state_busy
    defw _app_menu_favorite, _app_menu_block, _app_menu_forget, _app_menu_clear, _app_menu_filter
    defw _app_menu_theme1, _app_menu_theme2, _app_menu_theme3, _app_menu_theme4
    defw _app_menu_config, _app_menu_help, _app_menu_about
; Label ids: STATUS 0, ONLINE 1, AWAY 2, BUSY 3; USERS 4, ADDFAV 5, BLOCK 6, FORGET 7,
; CLEAR 8, FAVS 9; THEME 10..14. Flag bits: 0 ONLINE|DISCNT, 1 ADDFAV|REMFAV,
; 2 BLOCK|UNBLCK, 3 FAVS|ALL. Short labels are centred with spaces.
ui_menu_toggles:
    defb 1 * TABOPTION_WIDTH
    defm "ONLINEDISCNT"
    defb 5 * TABOPTION_WIDTH
    defm "ADDFAVREMFAV"
    defb 6 * TABOPTION_WIDTH
    defm "BLOCK UNBLCK"
    defb 9 * TABOPTION_WIDTH
    defm " FAVS  ALL  "
    defb 0

; SpecTalkZX e569156: original raw keyboard map and debounced/repeating input.
PUBLIC _in_inkey, asm_in_inkey
; =============================================================================
; COMPACT KEYBOARD READER (replaces z88dk in_inkey)
; No rowtable (bit-scan instead), no CAPS+SYM table section,
; no ghost-key detection (unnecessary for single-user IRC client).
; Returns: HL = ASCII code (0 if no key), D = physical key index (255 if released).
; =============================================================================
_in_inkey:
asm_in_inkey:
    ld bc, 0xFEFE          ; B = row $FE, C = port $FE
    ld de, 0               ; E = table offset accumulator, D = 0 for table add

    ; --- Row 0: CAPS SHIFT row (port $FEFE) ---
    in a,(c)
    or 0xE1                ; mask CS (bit0) + bits 5-7
    inc a
    jr nz, ik_found

    ; --- Rows 1-6: main keyboard rows ---
    ld b, 0xFD
ik_row_loop:
    ld a, e
    add a, 5
    ld e, a                ; E += 5 (next row base)
    in a,(c)
    or 0xE0                ; mask bits 5-7
    inc a
    jr nz, ik_found
    rlc b
    jp m, ik_row_loop      ; loop while bit 7 set ($FD..$BF)

    ; --- Row 7: SYM SHIFT row (port $7FFE, B=$7F after loop) ---
    ld e, 35               ; row 7 base after rows 1-6
    in a,(c)
    or 0xE2                ; mask SS (bit1) + bits 5-7
    inc a
    jr nz, ik_found

    ; No key pressed
ik_nokey:
    ld d, 255
    ld hl, 0
    ret

ik_found:
    dec a                  ; restore row byte after compact no-key test
    ; A = row reading (one of bits 0-4 is 0 = pressed key)
    ; Bit-scan from bit 0 to find key position
ik_bitscan:
    rra
    jr nc, ik_gotkey
    inc e
    jr ik_bitscan

ik_gotkey:
    ; E = table index (row base + key position), D = 0
    ld b, e                ; keep the physical key across modifier translation
    ld hl, ik_keytable
    add hl, de             ; HL -> unshifted table entry

    ; --- Shift detection ---
    ld a, 0xFE
    in a,(0xFE)            ; read CAPS SHIFT row
    ld c, a                ; C bit0: 0=CS pressed, 1=not
    ld a, 0x7F
    in a,(0xFE)            ; read SYM SHIFT row

    bit 0, c
    jr nz, ik_nocaps
    ; CAPS is pressed -> check if SYM also pressed
    bit 1, a
    jr z, ik_ignore_shift  ; both shifts ignore text, but the physical key is still held
    ld e, 40
    jr ik_add_hl           ; -> CAPS section

ik_nocaps:
    bit 1, a
    jr nz, ik_lookup       ; no shift
    ld e, 80
ik_add_hl:
    add hl, de             ; -> shifted table section

ik_lookup:
    ld l, (hl)
    ld h, 0
    ld d, b
    ret

ik_ignore_shift:
    ld d, b
    ld hl, 0
    ret

; --- Translation table: 120 bytes (unshifted + CAPS + SYM) ---
; Row order: 0=$FEFE(CS,Z,X,C,V) 1=$FDFE(A,S,D,F,G) 2=$FBFE(Q,W,E,R,T)
;            3=$F7FE(1,2,3,4,5) 4=$EFFE(0,9,8,7,6) 5=$DFFE(P,O,I,U,Y)
;            6=$BFFE(EN,L,K,J,H) 7=$7FFE(SP,SS,M,N,B)
ik_keytable:
    ; Unshifted (offset 0-39)
    defb 0xFF, 'z','x','c','v'     ; row 0
    defb 'a','s','d','f','g'       ; row 1
    defb 'q','w','e','r','t'       ; row 2
    defb '1','2','3','4','5'       ; row 3
    defb '0','9','8','7','6'       ; row 4
    defb 'p','o','i','u','y'       ; row 5
    defb  13,'l','k','j','h'       ; row 6 (13=ENTER)
    defb  32,0xFF,'m','n','b'      ; row 7 (32=SPACE, 0xFF=SS)

    ; CAPS shifted (offset 40-79)
    defb 0xFF, 'Z','X','C','V'     ; row 0
    defb 'A','S','D','F','G'       ; row 1
    defb 'Q','W','E','R','T'       ; row 2
    defb   7,  6,128,129,  8       ; row 3 (EDIT,CAPSLOCK,TRUEVID,INVVID,LEFT)
    defb  12,  8,  9, 11, 10       ; row 4 (DELETE,RIGHT,TAB,UP,DOWN)
    defb 'P','O','I','U','Y'       ; row 5
    defb  13, 'L','K','J','H'      ; row 6
    defb   3,0xFF,'M','N','B'      ; row 7 (3=BREAK=CS+SPACE)

    ; SYM shifted (offset 80-119)
    defb 0xFF, ':','`','?','/'      ; row 0
    defb '~','|','\\','{','}'      ; row 1
    defb 131,132,133, '<','>'       ; row 2 (131-133=gfx chars)
    defb '!','@','#','$','%'       ; row 3
    defb '_',')','(', 39,'&'       ; row 4 (39=apostrophe)
    defb  34, ';',130,']','['       ; row 5 (34=quote, 130=gfx)
    defb  13, '=','+','-','^'      ; row 6
    defb  32,0xFF,'.',',','*'      ; row 7


; =============================================================================
; uint8_t read_key(void)
; Keyboard handler with debounce and auto-repeat.
; Returns key code in L (0 = no key)
; Uses globals: last_k, repeat_timer, debounce_zero, shortcut_k
; Calls: in_inkey()
; =============================================================================
PUBLIC _read_key

DEFC RK_KEY_LEFT = 8
DEFC RK_KEY_RIGHT = 9
DEFC RK_KEY_DOWN = 10
DEFC RK_KEY_UP = 11
DEFC RK_KEY_BS = 12

_read_key:
    call _in_inkey      ; L = key (0 if none)
    ld b, l
    ld a, (_shortcut_k)
    cp d
    jr z, rk_physical_same
    xor a
    ld (_shortcut_k), a
rk_physical_same:
    ld a, b
    or a
    jr nz, rk_got_key

    ld a, d
    cp 255
    jr nz, rk_ret_zero  ; both shifts hide a held key, not a release
    ; k == 0: clear state
    xor a
    ld (_last_k), a
    ld (_repeat_timer), a
    ; if (debounce_zero) debounce_zero--
    ld hl, _debounce_zero
    ld a, (hl)
    or a
    jr z, rk_ret_zero
    dec (hl)
rk_ret_zero:
    ld l, 0
    ret

rk_got_key:
    ; A shortcut owns its physical key until release: dropping Shift cannot type its base.
    cp 32
    jr c, rk_shortcut
    cp 128
    jr nc, rk_shortcut
    ld a, (_shortcut_k)
    cp d
    jr z, rk_ret_zero
    ld a, b
    jr rk_check_zero
rk_shortcut:
    cp 13               ; ENTER has no modifier to release
    jr z, rk_check_new
    ld a, d
    ld (_shortcut_k), a
    jr rk_check_new

rk_check_zero:
    ; if (k == '0' && debounce_zero > 0) -> suppress
    cp '0'
    jr nz, rk_check_new
    ld hl, _debounce_zero
    ld a, (hl)
    or a
    jr z, rk_check_new
    dec (hl)
    jr rk_ret_zero

rk_check_new:
    ; if (k != last_k) -> new key
    ld a, (_last_k)
    cp b
    jr z, rk_repeat

    ; --- Case fold check: ignore Shift release (e.g. 'S' -> 's') ---
    ; If last_k and k differ only by bit 5, then validate folded letter.
    xor b
    cp 32
    jr nz, rk_new_emit
    ld a, b
    or 32
    cp 'a'
    jr c, rk_new_emit
    cp 'z'+1
    jr nc, rk_new_emit
    ; Same letter, just shift change -> update but don't emit
    ld a, b
    ld (_last_k), a
    jr rk_ret_zero

rk_new_emit:
    ; last_k = k
    ld a, b
    ld (_last_k), a

    ; Set repeat_timer based on key type
    cp RK_KEY_BS
    jr z, rk_new_bs
    sub 8
    cp 2
    jr c, rk_new_arrow
    ; Default: repeat_timer = 20
    ld a, 20
    jr rk_new_set_timer

rk_new_bs:
    ld a, 12
    ld (_repeat_timer), a
    ld a, 8
    ld (_debounce_zero), a
    ld l, b
    ret

rk_new_arrow:
    ld a, 15
rk_new_set_timer:
    ld (_repeat_timer), a
    ; debounce_zero = 0 (non-backspace)
    xor a
    ld (_debounce_zero), a
    ld l, b
    ret

rk_repeat:
    ; k == last_k -> auto-repeat handling

    ; A held transition key must not execute again in the screen it just opened.
    ld l, 0
    ld a, b
    cp 13               ; ENTER
    ret z
    cp 3                ; BREAK
    ret z
    cp 6                ; TAB
    ret z
    cp 7                ; EDIT
    ret z
    cp 130              ; LIVE (SS+I / SS+E)
    ret z
    cp 133
    ret z

    ; if (k == KEY_BACKSPACE) debounce_zero = 8
    ld a, b
    cp RK_KEY_BS
    jr nz, rk_rep_timer
    ld a, 8
    ld (_debounce_zero), a

rk_rep_timer:
    ; if (repeat_timer > 0) { repeat_timer--; return 0; }
    ld hl, _repeat_timer
    ld a, (hl)
    or a
    jr z, rk_rep_fire
    dec (hl)
    jp rk_ret_zero

rk_rep_fire:
    ; Timer expired -> emit based on key type
    ld a, b
    cp RK_KEY_BS
    jr nz, rk_rep_lr
    ld a, 1
    jr rk_rep_emit

rk_rep_lr:
    sub 8
    cp 2
    jr c, rk_rep_lr_emit
    cp 4
    jr c, rk_rep_ud
    ; Other keys: standard repeat
    ld a, 3
    jr rk_rep_emit

rk_rep_lr_emit:
    ld a, 2
    jr rk_rep_emit

rk_rep_ud:
    ld a, 5
rk_rep_emit:
    ld (_repeat_timer), a
    ld l, b
    ret


frame_wait_plain:
    push iy
    ld iy, 0x5C3A      ; ROM ISR expects IY = system variables
    ei
    halt                ; wait for next frame interrupt (exact 50Hz)
    di
    pop iy              ; restore IY for SDCC
    ret

SECTION rodata_user
PUBLIC _font64_packed, _theme_raw
_font64_packed:
font64_packed:
    BINARY "../assets/font64.bin"
    ; 128, 129: solid triangles for the chat marks (received, sent); never in message text.
    defb 0x08, 0xCE, 0xC8, 0x02, 0x6E, 0x62
_theme_raw:
    BINARY "../assets/themes.bin"

SECTION bss_user
glyph_buffer: defs 6
cache_scr_base: defs 2
cache_atr_base: defs 2
cache_row_y: defs 1
ikkle_screen: defs 2         ; _ikkle_draw: scanline base of its row
ikkle_attr: defs 2           ; _ikkle_draw: attribute base of its row

PUBLIC _ui_menu_visible, _ui_menu_focus, _ui_menu_item
taboption_visible_addr:
_ui_menu_visible: defs 1
taboption_focus_addr:
_ui_menu_focus: defs 1
taboption_item_addr:
_ui_menu_item: defs 1
timer_roll_buffer: defs 5 + TABOPTION_WIDTH + 8 ; header, label cache, two packed glyphs
_chat_cache: defs CHAT_CACHE_ROWS * CHAT_CACHE_WIDTH ; ui.c chat rows as drawn

_last_k: defs 1
_repeat_timer: defs 1
_debounce_zero: defs 1
_shortcut_k: defs 1       ; physical key whose modifier mapped a shortcut; 0 = none
