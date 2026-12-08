; Adapted from SpecTalkZX, GPL-2.0-only. See THIRD_PARTY.md.
; Rendering instructions retained; font/theme data now embedded and scratch is BSS.
SECTION code_user
PUBLIC _print_str64_char
PUBLIC _ikkle_draw
PUBLIC _ui_reset_cache
PUBLIC _scroll_main_zone, _scroll_lobby_pixels, _chat_cache

EXTERN _g_ps64_y, _g_ps64_col, _g_ps64_attr, _current_theme
defc CHAT_CACHE_ROWS = 12     ; client_limits.h CHAT_ROWS
defc CHAT_CACHE_WIDTH = 43    ; client_limits.h CHAT_WIDTH + 3: marker, text and its kind
_ui_reset_cache:
    ld a, 255
    ld (cache_row_y), a
    ret

PUBLIC _v40_palettes, _v40_menu_action, _v40_clock_char
EXTERN asm_dzx0_standard
; The empty reference frame is cold data in cartridge SRAM: view_frame expands it.

; Restore the selected action after a full rail redraw.
_v40_menu_action:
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

; Eight clock/status half-cells. Only changed bytes draw; every byte advances the column.
PUBLIC _v40_header_text
_v40_header_text:
    pop af
    pop hl                      ; text
    pop de                      ; cache
    push af
    ld b, 8
vht_next:
    ld a, (de)
    cp (hl)
    jr z, vht_same
    ld a, (hl)
    ld (de), a
    push bc
    push de
    push hl
    ld l, a
    call _v40_clock_char
    pop hl
    pop de
    pop bc
vht_same:
    inc hl
    inc de
    ld a, (_g_ps64_col)
    inc a
    ld (_g_ps64_col), a
    djnz vht_next
    ret

PUBLIC _v40_editor_char
; Cache bit 7 marks the insertion point. Invert just three glyph pixels on six scans.
_v40_editor_char:
    bit 7,l
    jp z,_print_str64_char
    res 7,l
    call _print_str64_char      ; leaves L = the cell's byte offset
    ld a,(cache_scr_base + 1)
    ld h,a
    ld a,(_g_ps64_col)
    rra
    ld c,0xE0
    jr nc,editor_cursor
    ld c,0x0E
editor_cursor:
    inc h
    ld b,6
editor_cursor_scan:
    ld a,(hl)
    xor c
    ld (hl),a
    inc h
    djnz editor_cursor_scan
    ret

; Clock/status use the same BOWL glyph, one scanline higher than body text.
; Move only this half-cell so an adjacent character can be updated independently.
_v40_clock_char:
    call _print_str64_char      ; leaves L = the cell's byte offset
    ld a,(cache_scr_base + 1)
    ld h,a
    ld a,(_g_ps64_col)
    rra
    ld c,0xf0
    jr nc,v40_clock_move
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
_v40_palettes:
    BINARY "v40-palettes.bin"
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
    ld h, 0
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld de, 0x5800
    add hl, de
    ret

; =============================================================================
; 64-COLUMN PRINTING
; =============================================================================

; -----------------------------------------------------------------------------
; Cache helper: the cell's screen byte from the row cache; refreshes both bases on a miss.
; Input: (none, uses _g_ps64_y, _g_ps64_col and cache_row_y)
; Output: HL = row base + col/2, B = col
; Destroys: AF; preserves DE (the caller's glyph pointer)
; -----------------------------------------------------------------------------
p64_get_scr_base:
    ld a, (_g_ps64_y)
    ld hl, cache_row_y
    cp (hl)
    jr nz, p64_scr_miss
    ld hl, (cache_scr_base)
; HL += col/2 and B = col, for the caller's parity test.
dbc_add_col:
    ld a, (_g_ps64_col)
    ld b, a
    srl a
    ; screen row base L is a multiple of 32; col/2 0..31 never carries into H
    add a, l
    ld l, a
    ret
p64_scr_miss:
    ld (hl), a             ; A = g_ps64_y, HL = &cache_row_y
    ld b, a
    call _compute_screen_base
    ld (cache_scr_base), hl
    ld a, b
    push hl                ; Guardar screen base
    push de                ; the glyph pointer
    call _compute_attr_base
    ld (cache_atr_base), hl
    pop de
    pop hl                 ; Devolver screen base
    jr dbc_add_col

p64_space_path:
    call p64_get_scr_base   ; HL = screen byte, B = col (for parity)

    ; Space clear (8 scanlines): C = nibble preserve mask
    ; Even col (bit0=0) -> AND 0x0F ; odd col (bit0=1) -> AND 0xF0
    bit 0, b
    ld c, 0xF0
    jr nz, p64_space_clear
    ld c, 0x0F
p64_space_clear:
    ld b, 8
p64_clear_scan:
    ld a, (hl)
    and c
    ld (hl), a
    inc h
    djnz p64_clear_scan
    jr p64_set_attr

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
    cp 131                  ; 128..130: chat markers after the font
    jr nc, p64_space_path

p64_not_space:
    ; Locate the packed glyph (3 bytes = 6 scanlines) in DE.
    ld l, a
    ld h, 0
    ld e, l
    ld d, h
    add hl, hl
    add hl, de
    ld de, font64_packed - 96
    add hl, de
    ex de, hl

    ; Screen base (cache or lookup) plus col/2; B = col (for parity)
    call p64_get_scr_base

    ; Decidir lado izquierdo o derecho
    bit 0, b
    jr nz, p64_right

    ; === LEFT SIDE (even column) ===
    ld a, (hl)
    and 0x0F                ; Conservar nibble derecho
    ld (hl), a
    inc h

    ld b, 3
p64_left_pairs:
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
    djnz p64_left_pairs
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
p64_right_pairs:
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
    djnz p64_right_pairs
    ld a, (hl)
    and 0xF0                ; Bottom padding: clear right nibble only
    ld (hl), a

p64_set_attr:
    ; Bitmap and attribute rows share L, including the half-cell's byte offset.
    ld a, (cache_atr_base + 1)
    ld h, a

    ; Write the attribute only if it changes (avoids a redundant store)
    ld a, (_g_ps64_attr)
    cp (hl)
    ret z
    ld (hl), a
    ret

; void chat_line(const char *text, char *cache, uint8_t row) __z88dk_callee
; text[0..40] is drawn at columns 3..43, bytes 1..21 of screen row `row`; column 2, the left
; half of byte 1, is always blank (v40 frame; every chat writer starts at column 3). A byte is
; drawn whole, both characters at once with no screen read, only when one of them differs from
; cache, which then equals text. Bitmap only: the caller sets the attributes. Each glyph scan
; pair is written through RRD, so its upper scan holds the right glyph alone for about 30 T.
; Uses the alternate set; preserves IX, IY and the interrupt state.
PUBLIC _chat_line
_chat_line:
    pop hl                      ; return
    exx
    pop hl                      ; HL' = text
    pop de                      ; DE' = cache
    ld b, 21                    ; B' = bytes left
    exx
    dec sp
    pop af                      ; A = row
    push hl
    call _compute_screen_base   ; HL = the row's scan 0
    inc l                       ; byte 1
    exx
    ld a, (de)                  ; byte 1 holds text[0] alone
    cp (hl)
    jr nz, cl_first
    inc hl
    inc de
    exx
    inc l
    exx
    dec b
cl_next:                        ; alternate set: HL' text, DE' cache, B' bytes left
    ld a, (de)
    cp (hl)
    jr nz, cl_left_new
    inc hl
    inc de
    ld a, (de)
    cp (hl)
    jr nz, cl_right_new
    inc hl
    inc de
    exx
    inc l                       ; both characters unchanged: skip the byte
    exx
    djnz cl_next
    ret
cl_first:
    ld a, ' '                   ; column 2
    jr cl_have_left
cl_right_new:
    dec hl
    ld a, (hl)                  ; the unchanged left character
    inc hl
    jr cl_have_left
cl_left_new:
    ld a, (hl)
    ld (de), a
    inc hl
    inc de
cl_have_left:
    ex af, af'                  ; A' = left character
    ld a, (hl)
    ld (de), a
    inc hl
    inc de
    exx                         ; A = right character, HL = the byte's scan 0
    sub 33                      ; 33..130 have glyphs; anything else draws blank
    cp 98
    jr nc, cl_right_blank
    push hl
    ld l, a
    ld h, 0
    ld c, l
    ld b, h
    add hl, hl
    add hl, bc
    ld bc, font64_packed + 3
    add hl, bc
    ld b, h
    ld c, l                     ; BC = right glyph
    ex af, af'
    sub 33
    cp 98
    jr c, cl_left_glyph
    ld de, font64_packed        ; the space glyph: three zero bytes
    pop hl
    jr cl_write
cl_right_blank:
    ex af, af'
    sub 33
    cp 98
    jr nc, cl_blank_byte
    push hl
    ld bc, font64_packed
cl_left_glyph:
    ld l, a
    ld h, 0
    ld e, l
    ld d, h
    add hl, hl
    add hl, de
    ld de, font64_packed + 3
    add hl, de
    ex de, hl                   ; DE = left glyph
    pop hl
cl_write:
    ld (hl), 0                  ; scan 0
    inc h
    REPT 3                      ; a glyph byte is [upper:lower] scan nibbles
    ld a, (bc)                  ; right [UR:LR]
    ld (hl), a
    ld a, (de)                  ; left [UL:LL]
    rrca
    rrca
    rrca
    rrca                        ; [LL:UL]
    rrd                         ; (hl) = [UL:UR], A = [LL:LR]
    inc h
    ld (hl), a
    inc h
    inc bc
    inc de
    ENDR
    ld (hl), 0                  ; scan 7
cl_byte_done:
    ld a, h
    sub 7
    ld h, a
    inc l
    exx
    dec b
    jp nz, cl_next
    ret
cl_blank_byte:
    xor a
    REPT 7
    ld (hl), a
    inc h
    ENDR
    ld (hl), a
    jr cl_byte_done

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
    DEFB 0x02,0x70,0x07,0x20,0x17,0x10,0x47,0x40 ; 0x80..0x83: up, down, left, right triangles

; Centre the seven-character count: row 18, scans 2..5, cells 25..29, two pixels right.
; The fifth cell starts empty; the shift carries only the fourth cell's low two pixels.
PUBLIC _lobby_count_shift
_lobby_count_shift:
    ld hl, 0x5259
    ld b, 4
lcs_scan:
    push hl
    inc l
    inc l
    inc l
    inc l
    ld (hl), 0
    pop hl
    ld c, 2
lcs_bit:
    push hl
    srl (hl)
    REPT 4
    inc l
    rr (hl)
    ENDR
    pop hl
    dec c
    jr nz, lcs_bit
    inc h
    djnz lcs_scan
    ret

; A group heading replaces all seven contact cells, including the 6px font's outer scans.
; The rule width counts 4 px halves from the right: an odd count adds a right-half byte.
PUBLIC _lobby_heading_rule
_lobby_heading_rule:
    pop de                      ; return, row/rule width, palette attribute
    pop bc
    dec sp
    pop af
    push de
    push af
    push bc
    ld a, c
    call _compute_screen_base
    ld a, l
    add a, 24
    ld l, a
    ld b, 8
clr_lobby_scan:
    push hl
    ld c, 7
    xor a
clr_lobby_byte:
    ld (hl), a
    inc hl
    dec c
    jr nz, clr_lobby_byte
    pop hl
    inc h
    djnz clr_lobby_scan
    pop bc
    ld a, h                     ; scan 8 -> scan 3, rightmost contact cell
    sub 5
    ld h, a
    ld a, l
    add a, 6
    ld l, a
    srl b                       ; B = whole cells, carry = half cell
    ld a, 255
heading_line:
    ld (hl), a
    dec l                       ; DEC, LD and DJNZ keep the carry
    djnz heading_line
    jr nc, heading_whole
    ld (hl), 15
heading_whole:
    ld a, c
    call _compute_attr_base
    ld a, l
    add a, 24
    ld l, a
    pop af
    ld b, 7
heading_attr:
    ld (hl), a
    inc l
    djnz heading_attr
    ret

; void ikkle_draw(uint8_t y, uint8_t start_col, const char *str, uint8_t attr) __z88dk_callee
; Stack: [SP+2]=y, [SP+3]=start_col, [SP+4,5]=str, [SP+6]=attr.
; Draws Ikkle-4 glyphs at scanlines 2..5 of the chosen 8px text row.
_ikkle_draw:
    pop hl                      ; return address
    pop bc                      ; C = y, B = start_col
    pop de                      ; DE = str
    dec sp
    pop af                      ; A = attr
    push hl                     ; restore return address
    ld (ikkle_color), a
    ld a, c
    call _compute_screen_base   ; preserves BC, DE
    inc h
    inc h                       ; scanline 2
    ld (ikkle_screen), hl
    ld a, c
    push de
    call _compute_attr_base     ; preserves BC
    ld (ikkle_attr), hl
    pop hl                      ; HL = str
    ld c, b                     ; C = current 64-col column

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
    sub 32
    cp 100                      ; below 32 or above 131: no glyph
    jr nc, id_set_attr_space
    cp 64
    jr c, id_glyph
    sub 32                      ; lowercase folds to uppercase; 128..131 are the arrows
id_glyph:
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
    ld a, (ikkle_color)
    ld (hl), a

    pop hl
    inc hl
    inc c
    jr id_char_loop

id_done:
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

; HL = L * 32 was inlined into _compute_attr_base.

; Move only the 21 interior chat cells on rows 5..16, bitmap and attributes.
; L > 0 scrolls up by L display rows; L = 0 scrolls down by one.
; The matching row cache moves too. Return the first newly exposed row.
_scroll_main_zone:
    ld de, (1 << 8) | 21        ; D = col 1, E = width 21
    call scroll_panel
    sub 5                       ; A = the first entering chat row: 12 - L up, 0 down
    jr z, smz_cache_down
    ld b, c                     ; C = L: the cache keeps rows L..11
    ld hl, _chat_cache
    ld de, CHAT_CACHE_WIDTH
smz_cache_skip:
    add hl, de
    djnz smz_cache_skip
    ex de, hl                   ; DE = first row kept
    ld hl, _chat_cache + CHAT_CACHE_ROWS * CHAT_CACHE_WIDTH
    or a
    sbc hl, de
    ld b, h
    ld c, l                     ; BC = (12 - L) rows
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


; void scroll_lobby_pixels(uint8_t up) __z88dk_fastcall
; Move only lobby cells 24..30 on rows 5..16. L != 0 goes up, L = 0 down.
; Copy in row order safe for overlap; leave the entering row and C caches alone.
; Clobbers AF, BC, DE, HL; preserves IX/IY and interrupt state.
_scroll_lobby_pixels:
    ld a, l
    or a
    jr z, slp_down
    ld l, 1
slp_down:
    ld de, (24 << 8) | 7        ; D = col 24, E = width 7
scroll_panel:
    ld c, l                     ; source = destination + L
    ld a, CHAT_CACHE_ROWS
    sub l
    ld b, a                     ; 12 - L rows move
    ld a, l
    or a
    ld a, 5
    jr nz, sp_row_loop
    ld bc, ((CHAT_CACHE_ROWS - 1) << 8) | 255           ; 11 rows; source = destination - 1
    ld a, 5 + CHAT_CACHE_ROWS - 1
sp_row_loop:
    push bc                     ; row_count, row_delta
    push de                     ; col, width
    push af                     ; dest_row
    add a, c
    call _compute_screen_base
    ld a, l
    or d
    ld l, a
    pop af
    push af                     ; dest_row
    push hl                     ; src ptr
    call _compute_screen_base
    ld a, l
    or d
    ld l, a
    ld a, e                     ; A = width for the whole row
    ex de, hl                   ; DE = dest ptr
    pop hl                      ; HL = src ptr
    ld b, 0
    call sp_scan_pair
    call sp_scan_pair
    call sp_scan_pair
    call sp_scan_pair
    ld c, a
    call scroll_attributes
    pop af
    pop de
    pop bc
    inc a                       ; next destination: up
    bit 7, c
    jr z, sp_next
    sub 2                       ; down
sp_next:
    djnz sp_row_loop
    ret

; Two scanlines, the first left to right and the second right to left, so neither pointer is
; saved or reloaded. A = width, a multiple of 7; B = 0. HL and DE end two scanlines below.
sp_scan_pair:
    ld c, a
sp_scan_right:
    REPT 7
    ldi
    ENDR
    jp pe, sp_scan_right
    inc h
    inc d
    dec l
    dec e
    ld c, a
sp_scan_left:
    REPT 7
    ldd
    ENDR
    jp pe, sp_scan_left
    inc h
    inc d
    inc l
    inc e
    ret


; After the eighth scanline H/D are $48, $50 or $58. Map to attribute pages $58..$5A.
; HL = source, DE = destination, BC = panel width in cells.
scroll_attributes:
    ld a, h
    rrca
    rrca
    rrca
    add a, 0x4F
    ld h, a
    ld a, d
    rrca
    rrca
    rrca
    add a, 0x4F
    ld d, a
    ldir
    ret

; Scroll mark (user decisions 2026-12-07). While the user scrolls the chat, four black dots
; two scanlines apart are cut into its right frame line (x = 181) at y0, y0 + 2, y0 + 4 and
; y0 + 6, with y0 = 33 + 102 * top / last: 33 at the oldest row, 135 at the newest, so the
; corners at y = 32 and y = 143 stay. The line is whole again 45 frames after the last
; scroll, or at once when the whole chat is repainted. Column 22 holds only that line and no panel scroll moves it, so the mark goes by
; setting the bit again. Bitmap only. All three clobber AF, BC, DE, HL only.
PUBLIC _scroll_mark_chat, _scroll_mark_tick, _scroll_mark_off

; void scroll_mark_chat(const ConversationState *chat) __z88dk_fastcall
; Call after a scroll: history_count (+3) exceeds the window, scroll (+5) is the rows below.
_scroll_mark_chat:
    inc hl
    inc hl
    inc hl
    ld a, (hl)
    sub CHAT_CACHE_ROWS
    ld e, a                     ; last top, 1..127
    inc hl
    inc hl
    sub (hl)
    ld d, a                     ; top = last top - scroll
    call mark_off               ; the mark showing, if any; keeps DE
    ld l, d
    ld h, 0
    ld b, h
    ld c, l
    add hl, hl
    add hl, bc
    add hl, hl                  ; 6 * top
    ld b, h
    ld c, l
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, bc                  ; 102 * top <= 12954
    ld b, 8                     ; L = HL / E in eight steps: H < E because top <= last
mark_divide:
    add hl, hl
    ld a, h
    sub e
    jr c, mark_less
    ld h, a
    inc l
mark_less:
    djnz mark_divide
    ld a, l
    add a, 33                   ; y0 = 33..135
    ld c, a
    rrca
    rrca
    rrca
    and 31
    call _compute_screen_base   ; keeps BC
    ld a, c
    and 7
    or h
    ld h, a
    ld a, l
    or 22                       ; x = 181 is in byte 22
    ld l, a
    ld (mark_at), hl
    ld a, 45
    ld (mark_ticks), a
    ld a, 4
    jr mark_draw

; void scroll_mark_tick(void): once a frame.
_scroll_mark_tick:
    ld hl, mark_ticks
    ld a, (hl)
    or a
    ret z
    dec (hl)
    ret nz
; void scroll_mark_off(void): the line whole again; a whole line stays whole.
_scroll_mark_off:
mark_off:
    xor a
    ld hl, (mark_at)
; HL = the first dot's byte. A = 4 cuts the four dots, 0 sets them.
mark_draw:
    ld c, a
    ld b, 4
mark_dot:
    ld a, (hl)
    or 4
    xor c
    cp (hl)
    jr z, mark_same             ; a whole line takes no write
    ld (hl), a
mark_same:
    call mark_down
    call mark_down
    djnz mark_dot
    ret
; HL = a screen byte: the one a scanline below. Clobbers A.
mark_down:
    inc h
    ld a, h
    and 7
    ret nz
    ld a, l
    add a, 32
    ld l, a
    ret c
    ld a, h
    sub 8
    ld h, a
    ret

SECTION data_user
mark_at: defw 0x4196            ; first dot of the last mark; y = 33 until the first one
SECTION code_user

; NetChessZX 66150ddd taboption.asm + timer_roll.asm, GPL-2.0-only.
; Original descriptor, callback dispatch, focus and four-phase Ikkle rolling.
; Adaptations: resident BSS/font, six Ouija tabs with 6-character labels; menu
; selection returns UI_ACTION_* intents (1..15) rather than calling app_menu_*,
; and the main loop keeps pumping the network while _taboption_tick animates.
PUBLIC _taboption_init, _taboption_key, _taboption_hide, _taboption_tick, _ui_menu_counts
PUBLIC _ui_menu_toggle
EXTERN _spectrum_render_menu, _ui_menu_labels
DEFC TABOPTION_WIDTH = 6
DEFC taboption_cache = timer_roll_buffer + 5
DEFC timer_roll_strip = taboption_cache
DEFC timer_roll_font = ikkle_packed
DEFC NETCHESSZX_MENU_FILE_TEXT_COL = 0
_taboption_init:
    xor a
    ld (_ui_menu_visible), a
    ld (_ui_menu_focus), a
    ld (_ui_menu_item), a
    jp taboption_roll_stop          ; no roll or pending move survives a restart
_taboption_hide:
_spectrum_gui_hide_menu:
    ld hl,taboption_visible_addr
    ld a,(hl)
    or a
    ret z
    xor a
    ld (hl),a
    ld (taboption_roll_move),a      ; a hidden menu has no roll left to finish
    ld l,a
    ld h,a
    ld (taboption_roll),hl
    jp _spectrum_render_menu

_netchesszx_asm_menu_roll:
    ld a,h
    ld (timer_roll_buffer),a
    push hl
    ld a,(taboption_item_addr)
    call taboption_label_ptr
    ex (sp),hl
    ld a,l
    call taboption_label_ptr
    push hl
    ld a,(taboption_focus_addr)
    call taboption_find_tab
    pop hl
    pop de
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
    ld bc,_ui_menu_labels
    add a,c
    ld l,a
    adc a,b
    sub l
    ld h,a
    ret

; A label roll paints one phase per frame from _taboption_tick, which ui_tick calls once a
; frame: the main loop keeps pumping the network meanwhile and the renderer calls nothing
; outside the UX layer. A key first finishes a running roll, so it acts on the final item.
_taboption_key:
    push hl
    call taboption_flush
    pop hl
    ld a,l
    cp 0x90
    jr nz,taboption_key_visible
    jr taboption_key_toggle
taboption_key_visible:
    ld a,(taboption_visible_addr)
    or a
    jr z,taboption_key_zero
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

taboption_key_move:                 ; A = 0 left, 1 right
    inc a
    ld (taboption_roll_move),a
    ld a,2
    call taboption_key_roll         ; collapse the label to its group first
    ld a,(taboption_roll + 1)
    or a
    jr nz,taboption_key_zero        ; still rolling: the tick moves when it ends
taboption_do_move:
    ld a,(taboption_roll_move)
    ld e,a
    xor a
    ld (taboption_roll_move),a
    push de
    call taboption_focus_info
    pop de
    ld a,e
    dec a                           ; Z: left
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
    call taboption_roll_phase       ; the first phase now, the others one per frame
    ld (taboption_roll),hl
    jr taboption_key_zero

taboption_roll_phase:               ; paint phase H of the roll to item L; Z after the last
    push hl
    call _netchesszx_asm_menu_roll
    pop hl
    inc h
    ld a,h
    and 7
    cp 5
    ret

_taboption_tick:
    ld hl,(taboption_roll)
    ld a,h
    or a
    ret z
    ld a,(taboption_visible_addr)   ; the menu closed mid-roll: paint and store nothing more
    or a
    jr z,taboption_roll_stop
    call taboption_roll_phase
    jr z,taboption_roll_end
    ld (taboption_roll),hl
    ret
taboption_roll_end:
    ld a,l
    ld (taboption_item_addr),a
    ld h,0
    ld (taboption_roll),hl
    ld a,(taboption_roll_move)
    or a
    jp nz,taboption_do_move
    ret
taboption_roll_stop:
    ld h,a                          ; A = 0
    ld (taboption_roll),hl
    ld (taboption_roll_move),a
    ret

taboption_flush:
    call _taboption_tick
    ld a,(taboption_roll + 1)
    or a
    jr nz,taboption_flush
    ret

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
    inc a                   ; 1..15 = UI_ACTION_*
    push af
    call _spectrum_gui_hide_menu
    pop af
    ld l,a
    ret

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
    ld hl,_ui_menu_counts
    ld b,6
    ld de,0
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
    ex af,af'
    push bc
    push de
    push hl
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
    ld a,(timer_roll_buffer)
    bit 6,a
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
    ld a,(timer_roll_buffer)
    ld c,a
    and 7
    bit 6,c
    jr z,tr_paint_phase
    cpl
    add a,5
tr_paint_phase:
    call tr_paint
    pop hl
    pop de
    pop bc
    inc hl
    inc de
    inc c
    djnz tr_compare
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

_ui_menu_counts:                    ; options per tab; 0 = direct tab
    defb 3, 4, 2, 4, 0, 2
; Label ids: STATUS 0, ONLINE 1, AWAY 2, BUSY 3; USERS 4, ADDFAV 5, BLOCK 6, FORGET 7,
; CLOSE 8; VIEW 9, ALL 10, FAVS 11; THEME 12..16; INFO 17, HELP 18, ABOUT 19.
; Flag bits: 0 ONLINE|DISCNT, 1 ADDFAV|REMFAV, 2 BLOCK|UNBLCK. Short labels are centred.
ui_menu_toggles:
    defb 1 * TABOPTION_WIDTH
    defm "ONLINEDISCNT"
    defb 5 * TABOPTION_WIDTH
    defm "ADDFAVREMFAV"
    defb 6 * TABOPTION_WIDTH
    defm "BLOCK UNBLCK"
    defb 0

; SpecTalkZX e569156: original raw keyboard map and debounced/repeating input.
PUBLIC _in_inkey, asm_in_inkey
PUBLIC _ui_consume_confirmation
; =============================================================================
; COMPACT KEYBOARD READER (replaces z88dk in_inkey)
; No rowtable (bit-scan instead), no CAPS+SYM table section,
; no ghost-key detection (unnecessary for single-user IRC client).
; Returns: HL = ASCII code (0 if no key), D = physical key index (255 if released).
; =============================================================================
; Only these three printable keys confirm actions. Other keys in either row stay usable.
_ui_consume_confirmation:
    ld a,l
    or 32
    ld hl,consumed_row_df
    cp 'y'
    jr nz,ik_confirm_last_row
    set 4,(hl)             ; Y
    ret
ik_confirm_last_row:
    inc hl                 ; row $7F
    cp 'n'
    jr nz,ik_confirm_space
    set 3,(hl)             ; N
    ret
ik_confirm_space:
    set 0,(hl)             ; SPACE
    ret

; A = row selector, HL = consumed switches on that row. Release each independently.
ik_read_confirm_row:
    in a,(0xFE)
    ld d,a
    cpl
    and (hl)
    ld (hl),a
    or d                   ; present held confirmations to the decoder as released
    ret

_in_inkey:
asm_in_inkey:
    ; Sample both confirmation rows even when another key wins the priority scan.
    ld hl,consumed_row_df
    ld a,0xDF
    call ik_read_confirm_row
    ld e,a
    inc hl
    ld a,0x7F
    call ik_read_confirm_row
    ld l,a
    ld h,e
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
    ld a,b
    cp 0xDF
    ld a,h
    jr z,ik_main_row
    in a,(c)
ik_main_row:
    or 0xE0                ; mask bits 5-7
    inc a
    jr nz, ik_found
    rlc b
    jp m, ik_row_loop      ; loop while bit 7 set ($FD..$BF)

    ; --- Row 7: SYM SHIFT row (port $7FFE, B=$7F after loop) ---
    ld e, 35               ; row 7 base after rows 1-6
    ld a,l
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

; uint8_t key_down(void): the key read_key last saw, 0 once released.
_key_down:
    ld a, (_last_k)
    ld l, a
    ret

; A = physical key, as _in_inkey numbers it in D: carry set when it is up. Uses HL.
ik_down:
    ld h, 0xFE
ikd_row:
    sub 5
    jr c, ikd_bit
    rlc h
    jr ikd_row
ikd_bit:
    add a, 6            ; the shifts that bring its bit out
    ld l, a
    ld a, h
    in a, (0xFE)
ikd_shift:
    rra
    dec l
    jr nz, ikd_shift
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
    defb 134, 'L','K','J','H'      ; row 6 (134=CS+ENTER: LIVE in the chat editor, else ENTER)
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
; Uses globals: last_k, repeat_timer, debounce_zero, last_d, under_k, under_c
; Calls: in_inkey()
; =============================================================================
PUBLIC _read_key, _key_down

DEFC RK_KEY_LEFT = 8
DEFC RK_KEY_RIGHT = 9
DEFC RK_KEY_DOWN = 10
DEFC RK_KEY_UP = 11
DEFC RK_KEY_BS = 12

_read_key:
    call _in_inkey      ; L = key (0 if none), D = physical key (255 if none)
    ld b, l
    ; A key that another one covered while it was down is known only while it stays down.
    ld a, (_under_k)
    call ik_down        ; with none, this reads Caps Shift and stores the same 0
    jr nc, rk_scanned
    xor a
    ld (_under_k), a
rk_scanned:
    ld a, b
    or a
    jr nz, rk_got_key

    ld a, d
    inc a
    jr nz, rk_ret_zero  ; both shifts hide a held key, not a release
    ; k == 0: clear state (A = 0)
    ld (_last_k), a
    ld (_last_d), a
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
    ; if (k == '0' && debounce_zero > 0) -> suppress
    cp '0'
    jr nz, rk_physical
    ld hl, _debounce_zero
    ld a, (hl)
    or a
    jr z, rk_physical
    dec (hl)
    jr rk_ret_zero

rk_physical:
    ld hl, _last_d
    ld a, (hl)
    ld (hl), d
    cp d
    jr nz, rk_other_key
    ; The same physical key. Its code repeats; another code is a modifier coming or going over
    ; the held key. A shortcut made that way still acts, as Caps Shift over a held 0 deletes.
    ; Text and ENTER do not: dropping a Shift must not type the key under it, and one press is
    ; one ENTER. The key stays silent until its code returns or it goes up.
    ld a, (_last_k)
    cp b
    jr z, rk_repeat
    ld a, b
    cp 13
    jr c, rk_new_emit   ; 3 and 6..12
    add a, 128
    cp 6
    jr c, rk_new_emit   ; 128..133
    jr rk_ret_zero

rk_other_key:
    ld c, a             ; C = the key before this one, 0 if none
    ld a, (_under_k)
    cp d
    jr nz, rk_new_key
    ; This key stayed down under the one that covered it: it was typed already. It takes back
    ; the code it had, so a modifier that went meanwhile falls under the rule above, and its
    ; repeat starts over: a hold still repeats and the uncovering alone types nothing.
    ld a, (_under_c)
    ld (_last_k), a
    ld a, 20
    ld (_repeat_timer), a
    jr rk_ret_zero
rk_new_key:
    ld a, c
    call ik_down        ; with no key before, this reads Caps Shift and stores the same 0
    jr c, rk_new_emit
    ld hl, _under_k
    ld (hl), c
    inc hl
    ld a, (_last_k)
    ld (hl), a          ; _under_c: the code it had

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
    cp 134              ; CS+ENTER
    ret z

    ; if (k == KEY_BACKSPACE) debounce_zero = 8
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

SECTION rodata_user
PUBLIC _font64_packed
_font64_packed:
font64_packed:
    BINARY "../assets/font64.bin"
    ; 128, 129: solid triangles for the chat marks (received, sent); never in message text.
    defb 0x08, 0xCE, 0xC8, 0x02, 0x6E, 0x62
    defb 0x00, 0x4A, 0x00       ; 130: pending, an upward chevron without a stem

SECTION bss_user
cache_scr_base: defs 2
mark_ticks: defs 1           ; frames until the scroll mark goes; 0 = none
cache_atr_base: defs 2
cache_row_y: defs 1
ikkle_screen: defs 2         ; _ikkle_draw: scanline base of its row
ikkle_attr: defs 2           ; _ikkle_draw: attribute base of its row
ikkle_color: defs 1

PUBLIC _ui_menu_visible, _ui_menu_focus, _ui_menu_item
taboption_visible_addr:
_ui_menu_visible: defs 1
taboption_focus_addr:
_ui_menu_focus: defs 1
taboption_item_addr:
_ui_menu_item: defs 1
taboption_roll: defs 2       ; L target item, H phase and direction; H = 0 when idle
taboption_roll_move: defs 1  ; a horizontal move waiting for its roll: 1 left, 2 right
timer_roll_buffer: defs 5 + 8 ; header, two packed glyphs
_chat_cache: defs CHAT_CACHE_ROWS * CHAT_CACHE_WIDTH ; ui.c chat rows as drawn

_last_k: defs 1
_repeat_timer: defs 1
_debounce_zero: defs 1
_last_d: defs 1           ; the physical key of _last_k, as _in_inkey numbers it; 0 = none
_under_k: defs 1          ; a key still down under the one that covered it; 0 = none
_under_c: defs 1          ; the code _under_k had when it was covered
consumed_row_df: defs 1
consumed_row_7f: defs 1
