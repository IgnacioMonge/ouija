; Adapted from SpecTalkZX, GPL-2.0-only. See THIRD_PARTY.md.
; Rendering instructions retained; font/theme data now embedded and scratch is BSS.
SECTION code_user
PUBLIC _clear_line, _clear_zone, _print_str64_char, _print_big_str
PUBLIC _notif_clear, _notif_draw, _ikkle_draw, _draw_badge_dither, _frame_wait
PUBLIC _ui_reset_cache
PUBLIC _scroll_main_zone, _lobby_cursor
EXTERN _g_ps64_y, _g_ps64_col, _g_ps64_attr, _current_theme, _theme_attrs
EXTERN ___sdcc_enter_ix
defc TA_MAIN_BG = 5
defc TA_STATUS = 1
defc _frame_wait = frame_wait_plain
_ui_reset_cache:
    ld a, 255
    ld (cache_row_y), a
    ret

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
blank_glyph:
    defb 0, 0, 0, 0, 0, 0, 0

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
; Rutina interna para clear_line/clear_zone
; input: A = line Y, C = atributo
; Preserva: IX, IY (ya preservados por caller)
; -----------------------------------------------------------------------------
cli_internal:
    push bc
    push de
    push hl
    push af

    ; Calcular direcci?n de screen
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

    ; Atributos via lookup table (preserva A para clear_zone caller)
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

    ; Si lines == 0, salir. inc/dec preserva B y refleja Z sin tocar A.
    inc b
    dec b
    jr z, cz_done

cz_loop:
    call cli_internal
    inc a
    djnz cz_loop

cz_done:
    ret

; =============================================================================
; IMPRESI?N 64 COLUMNAS
; =============================================================================

; -----------------------------------------------------------------------------
; Cache helper: devuelve base de fila screen usando cache y refresca attr en miss.
; Input: (none, usa _g_ps64_y y cache_row_y)
; Output: HL = base addr
; Destroys: AF, DE (solo si cache miss)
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
; Draw a 4-pixel character usando fuente 64 columnas
; Input: L = ASCII character
; No preserva: AF, BC, DE, HL
; Preserva: IY (no lo usa)
; -----------------------------------------------------------------------------
_print_str64_char:
    ; Validate character. Space/control/high bytes use direct clear path.
    ld a, l
    cp 33
    jr c, p64_space_path
    cp 128
    jr nc, p64_space_path

p64_not_space:
    ; Ubicar glifo empaquetado (3 bytes = 6 scanlines).
    call packed_glyph_addr  ; Input: A = char, Output: HL = packed glyph
    push hl                 ; Guardar puntero fuente empaquetada

    ; Obtener screen base (cache o lookup)
    call p64_get_scr_base   ; HL = screen row base
    call dbc_add_col        ; HL += col/2, B = col (para paridad)

    pop de                  ; DE = puntero fuente empaquetada

    ; Decidir lado izquierdo o derecho
    bit 0, b
    jr nz, p64_right

    ; === LADO IZQUIERDO (columna par) ===
    ld a, (hl)
    and 0x0F                ; Conservar nibble derecho
    ld (hl), a
    inc h

    ld b, 3
p64_left_loop:
    ld a, (de)
    xor (hl)
    and 0xF0                ; Tomar nibble superior de fuente (U_g:0)
    xor (hl)                ; Combinar con nibble derecho de pantalla
    ld (hl), a
    inc h
    ld a, (de)
    rlca
    rlca
    rlca
    rlca
    xor (hl)
    and 0xF0                ; Tomar nibble inferior de fuente (L_g:0)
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
    ; === LADO DERECHO (columna impar) ===
    ld a, (hl)
    and 0xF0                ; Conservar nibble izquierdo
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
    and 0x0F                ; Tomar nibble superior de fuente (0:U_g)
    xor (hl)                ; Combinar con nibble izquierdo de pantalla
    ld (hl), a
    inc h
    ld a, (de)
    xor (hl)
    and 0x0F                ; Tomar nibble inferior de fuente (0:L_g)
    xor (hl)
    ld (hl), a
    inc de
    inc h
    djnz p64_right_loop
    ld a, (hl)
    and 0xF0                ; Bottom padding: clear right nibble only
    ld (hl), a

p64_set_attr:
    ; cache_atr_base queda v?lida tras p64_get_scr_base
    ld hl, (cache_atr_base)

    ld a, (_g_ps64_col)
    srl a
    add a, l
    ld l, a

    ; Escribir atributo solo si cambia (evita store redundante)
    ld a, (_g_ps64_attr)
    cp (hl)
    ret z
    ld (hl), a
    ret

p64_space_path:
    ; Obtener screen base (cache o lookup)
    call p64_get_scr_base   ; HL = screen row base
    call dbc_add_col        ; HL += col/2, B = col (para paridad)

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

; Alto keeps both halves at normal brightness; other themes retain the gradient.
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
    ld hl, 0x4040         ; erase the previous theme's separator at y=16
    ld b, 32
    xor a
alto_clear_old_separator:
    ld (hl), a
    inc l
    djnz alto_clear_old_separator
    ret
; shortcut: this gap fits a 16-character title; resize it if VERSION grows.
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

dbc_left_core:
    ld a, (de)
    xor (hl)
    and 0xF0
    xor (hl)
    ld (hl), a
    inc h
    ld a, (de)
    xor (hl)
    and 0xF0
    xor (hl)
    ld (hl), a
    inc h
    inc de
    djnz dbc_left_core
    ret

dbc_right_core:
    ld a, (de)
    xor (hl)
    and 0x0F
    xor (hl)
    ld (hl), a
    inc h
    ld a, (de)
    xor (hl)
    and 0x0F
    xor (hl)
    ld (hl), a
    inc h
    inc de
    djnz dbc_right_core
    ret

; Shared: mask 2 scanlines with C (preserve nibble), advance HL
; Trailing inc h is harmless for bot callers (HL not used after ret).
dbc_mask_2sc:
    ld a, (hl)
    and c
    ld (hl), a
    inc h
    ld a, (hl)
    and c
    ld (hl), a
    inc h
    ret

dbc_render_top:
    ld a, (_g_ps64_col)
    rra
    jr c, dbc_rt_right
    ld c, 0x0F
    call dbc_mask_2sc
    ld b, 3
    jr dbc_left_core
dbc_rt_right:
    ld c, 0xF0
    call dbc_mask_2sc
    ld b, 3
    jr dbc_right_core

dbc_render_bot:
    ld a, (_g_ps64_col)
    rra
    jr c, dbc_rb_right
    ld b, 3
    call dbc_left_core
    ld c, 0x0F
    jp dbc_mask_2sc
dbc_rb_right:
    ld b, 3
    call dbc_right_core
    ld c, 0xF0
    jp dbc_mask_2sc

; =============================================================================
; IKKLE-4 FONT DATA (nibble-packed, 128 bytes ? uppercase only)
; =============================================================================
; Jack Oatley's "Ikkle-4" font (public domain), 4px wide x 4px tall.
; Only chars 32-95 stored (64 entries). Chars >= 96 folded by renderer.
; Each byte packs 2 scanlines: high nibble = scanline N, low = scanline N+1.
; -----------------------------------------------------------------------------
_ikkle_packed:
ikkle_packed:
    DEFB 0x00,0x00,0x88,0x08,0x08,0x00,0xF9,0xF0,0xF9,0xF0,0xF9,0xF0,0xF9,0xF0,0x08,0x00
    DEFB 0x48,0x84,0x84,0x48,0x08,0x00,0x04,0xE4,0x00,0x0C,0x00,0xC0,0x00,0x08,0x24,0x48
    DEFB 0xEA,0xAE,0xC4,0x4E,0xE2,0x4E,0xE6,0x2E,0x8A,0xE2,0xEC,0x2C,0xEC,0xAE,0xE2,0x48
    DEFB 0xEE,0xAE,0xEA,0x6E,0x08,0x08,0x04,0x0C,0x06,0x86,0x0C,0x0C,0x0C,0x2C,0xE6,0x04
    DEFB 0x4E,0x4A,0xEA,0xEA,0xEE,0xAE,0xC8,0x8C,0xCA,0xAE,0xEC,0x8E,0xE8,0xC8,0xE8,0xAE
    DEFB 0xAE,0xAA,0x44,0x44,0x44,0x4C,0xAC,0xAA,0x88,0x8C,0xAE,0xEA,0xCA,0xAA,0xEA,0xAE
    DEFB 0xEA,0xE8,0xEA,0xE2,0xEA,0xCA,0xEC,0x2E,0xE4,0x44,0xAA,0xAE,0xAA,0xA4,0xAA,0xEE
    DEFB 0xA4,0x4A,0xAE,0x44,0xE6,0x8E,0xC8,0x8C,0x84,0x42,0xC4,0x4C,0x4A,0x00,0x00,0x0C

; =============================================================================
; NOTIFICATION BAR RENDERER ? Ikkle-4 font at row 20 (scanlines 2-5)
; =============================================================================
DEFC NOTIF_ROW_BASE = 0x5080
DEFC NOTIF_ATTR     = 0x5A80

; void notif_clear(void)
_notif_clear:
    di
    ld (nc_save_sp + 1), sp
    ld hl, NOTIF_ROW_BASE + 32
    ld de, 0
    ld b, 8
nc_clear_loop:
    ld sp, hl
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    push de
    inc h
    djnz nc_clear_loop
nc_save_sp:
    ld sp, 0x0000
    ld hl, NOTIF_ATTR
    ld a, (_theme_attrs + TA_MAIN_BG)
    ld bc, 32
    jp _fast_fill_attr

; void notif_draw(uint8_t start_col, const char *str, uint8_t attr)
; Stack: [IX+4]=start_col, [IX+5,6]=str, [IX+7]=attr
_notif_draw:
    call ___sdcc_enter_ix

    call _notif_clear

    ld l, (ix+5)
    ld h, (ix+6)                ; HL = str
    ld c, (ix+4)                ; C = current column
    ; notify() only feeds strings already clamped to the 64-col bar.
    ; Stop on NUL and avoid a second in-loop end check.

nd_char_loop:
    ld a, c
    cp 64
    jr nc, nd_done

    ld a, (hl)
    or a
    jr z, nd_done

    push hl

    ld a, c
    srl a
    ld b, a                     ; B = phys_x

    ld a, (hl)

    cp 33
    jr c, nd_set_attr_space     ; space
    cp 128
    jr nc, nd_set_attr_space
    cp 96
    jr c, nd_no_fold
    sub 32                      ; lowercase -> uppercase
nd_no_fold:

    sub 32
    add a, a
    ld e, a
    ld d, 0
    ld hl, ikkle_packed
    add hl, de
    ld d, (hl)                  ; D = packed byte 0
    inc hl
    ld e, (hl)                  ; E = packed byte 1

    ld l, b
    set 7, l
    ld h, 0x52

    call ikkle_blit_de_hl

nd_set_attr_space:
    ld l, b
    set 7, l
nd_set_attr_drawn:
    ld h, 0x5A
    ld a, (ix+7)
    ld (hl), a

nd_skip:
    pop hl
    inc hl
    inc c
    jr nd_char_loop

nd_done:
    pop ix
    ret

; void ikkle_draw(uint8_t y, uint8_t start_col, const char *str, uint8_t attr)
; Stack: [IX+4]=y, [IX+5]=start_col, [IX+6,7]=str, [IX+8]=attr.
; Draws Ikkle-4 glyphs at scanlines 2..5 of the chosen 8px text row.
_ikkle_draw:
    call ___sdcc_enter_ix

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
    cp 33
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

    ld a, (ix+4)
    call _compute_screen_base
    inc h
    inc h                       ; scanline 2
    ld a, b
    add a, l
    ld l, a

    call ikkle_blit_de_hl

id_set_attr_space:
id_set_attr_drawn:
    ld a, (ix+4)
    call _compute_attr_base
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
    and 0xF0
    ld (hl), a
    inc h
    ld a, d
    and 0x0F
    rlca \ rlca \ rlca \ rlca
    ld (hl), a
    inc h
    ret

ib_odd_col:
    call ib_odd_pair
    ld d, e
ib_odd_pair:
    ld a, d
    rrca \ rrca \ rrca \ rrca
    and 0x0F
    or (hl)
    ld (hl), a
    inc h
    ld a, d
    and 0x0F
    or (hl)
    ld (hl), a
    inc h
    ret

_fast_fill_attr:
    ld (hl), a              ; Write first byte
    ld d, h
    ld e, l
    inc de                  ; DE = HL+1
    dec bc                  ; BC = count-1
    ldir
    ex de, hl               ; HL = byte after the filled range
    ret

; =============================================================================
; void draw_badge_dither(uint8_t count) __z88dk_fastcall
; Dibuja patr?n de tri?ngulos en AMBAS filas del banner (0 y 1).
; count en L = n?mero de celdas (5 fijo)
; phys_x = 32 - count (autom?tico)
; =============================================================================
_draw_badge_dither:
    ld a, 32
    sub l
    ld c, a                 ; C = phys_x (preservado entre filas)
    ld b, l                 ; B = count
    push bc                 ; guardar count + phys_x para fila 1

    ; --- Fila 0: base 0x4000 ---
    ld hl, 0x4000
    ld e, c
    ld d, 0
    add hl, de
    call dbd_row

    ; --- Fila 1: base 0x4020 ---
    pop bc                  ; restaurar count (B) + phys_x (C)
    ld hl, 0x4020
    add hl, de              ; DE sigue siendo phys_x
    ; fall through

dbd_row:
    ; Dibuja dither en B celdas a partir de HL
    ; P4: pattern computed in-place via scf/rla instead of lookup table
    ; Generates: 00, 01, 03, 07, 0F, 1F, 3F, 7F (triangle ramp)
dbd_cell_loop:
    push bc
    push hl
    xor a                   ; A = 0x00 (first scanline value)
    ld b, 8
dbd_scanline:
    ld (hl), a              ; write current value
    inc h                   ; next scanline
    scf                     ; carry = 1
    rla                     ; rotate left through carry: 0?1?3?7?F?1F?3F?7F
    djnz dbd_scanline
    pop hl
    inc hl
    pop bc
    djnz dbd_cell_loop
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
    ret z               ; null ? done, ret to caller
    push hl             ; save string pointer
    ld l, a             ; fastcall arg for draw_big_char
    call _draw_big_char
    ld hl, _g_ps64_col
    inc (hl)            ; g_ps64_col++
    pop hl              ; restore string pointer
    inc hl              ; next char
    jr pbs_loop

; SpecTalkZX original bounded status renderer and sb_append; own resident scratch.
PUBLIC _print_status_left54_fast, _sb_append, _draw_indicator, _inbox_draw
EXTERN _connected, _local_state
_print_line64_fast:
    call ___sdcc_enter_ix
    push iy

    ; --- Calcular screen_row_base[y] una sola vez ---
    ld a, (ix+4)           ; y
    call _compute_screen_base

    ; Guardar attr y string pointer
    ld a, (ix+7)
    ld (plf_attr_val), a   ; attr para despu?s
    ld e, (ix+5)
    ld d, (ix+6)           ; DE = string pointer

    ; Tambi?n guardar y para attr fill al final
    ld a, (ix+4)
    ld (plf_y_val), a

    ; Check start offset (set by caller for wrap_indent support).
    ; Unificado: si start=0, add a,l es no-op y sub c deja B=32.
    ; screen row base L is a multiple of 32; start_byte 0..31 never carries into H.
    ld a, (_plf_start_byte)
    cp 32
    jp nc, plf_no_ldir       ; invalid offset: reset caller state, draw nothing
    ld c, a
    add a, l
    ld l, a
    ld a, 32
    sub c
    ld b, a
    ld a, (_plf_pair_count)
    or a
    jr z, plf_use_max_count
    cp b
    jr c, plf_count_ready
plf_use_max_count:
    ld a, b
plf_count_ready:
    ld (_plf_pair_count), a
    ld iyl, a

plf_pair_loop:
    push hl                ; Guardar screen addr del byte actual

    ; Fast path: if both chars in this byte are blank after normalization
    ; (space, NUL padding, or invalid control/high byte), skip glyph unpacking.
    ld h, d
    ld l, e                ; HL = candidate string pointer
    ld a, (hl)
    or a
    jr z, plf_blank_pair   ; left NUL: right is also padding, DE unchanged
    cp 33
    jr c, plf_left_blank
    cp 128
    jr c, plf_left_normal
plf_left_blank:
    inc hl                 ; left consumed
    ld a, (hl)
    or a
    jr z, plf_blank_pair_set_de
    cp 33
    jr c, plf_right_blank
    cp 128
    jr c, plf_left_blank_right_normal
plf_right_blank:
    inc hl                 ; right consumed
plf_blank_pair_set_de:
    ld d, h
    ld e, l
plf_blank_pair:
    pop hl                 ; screen addr
    xor a
    ld b, 8
plf_blank_loop:
    ld (hl), a
    inc h
    djnz plf_blank_loop
    jr plf_pair_advance

plf_left_blank_right_normal:
    inc hl                 ; right consumed; A still holds right char
    push hl                ; string pointer above saved screen addr
    call unpack_glyph
    ex de, hl              ; DE = right glyph
    ld ix, blank_glyph
    jr plf_write_pair

plf_left_normal:
    ; A = left char (33..127), HL = string pointer from the lookahead pass.
    ; Expand the left glyph straight into plf_left_buf, leaving glyph_buffer
    ; free for the right glyph without a copy.
    inc hl                 ; consume left char
    push hl                ; string pointer
    ld de, plf_left_buf
    call unpack_glyph_de   ; A still has char
    pop hl                 ; HL = string pointer; screen addr remains stacked
    ld ix, plf_left_buf    ; unpack_glyph preserves IX

    ld a, (hl)
    or a
    jr z, plf_right_blank_left_direct ; NUL: no avanzar puntero, usar espacio
    inc hl                 ; Avanzar puntero
    cp 33
    jr c, plf_right_blank_left_direct ; control/space: blank, pointer consumed
    cp 128
    jr c, plf_right_ok     ; char 33-127: OK
plf_right_blank_left_direct:
    push hl                ; string pointer above saved screen addr
    ld de, blank_glyph
    jr plf_write_pair
plf_right_ok:
    push hl                ; string pointer above saved screen addr
    call unpack_glyph      ; A still has char
    ex de, hl              ; DE = pointer to right glyph

plf_write_pair:
    ; --- Combinar y escribir 8 scanlines ---
    ; Keep vertical alignment identical to _print_str64_char():
    ; blank top scanline, 6 glyph rows, then blank bottom scanline.
    pop bc                 ; BC = string pointer for next pair
    pop hl                 ; HL = screen addr
    push bc                ; save pointer while write loop uses BC

    xor a
    ld (hl), a             ; scanline 0 stays blank like per-char rendering
    inc h

    ld b, 6
plf_write_loop:
    ld a, (ix+0)           ; Glyph byte izquierdo completo
    and 0xF0               ; Mask diferida (antes pre-masked en save loop)
    ld c, a
    ld a, (de)             ; Byte del char derecho
    and 0x0F               ; Solo nibble bajo (lado derecho)
    or c                   ; Combinar: left_high | right_low
    ld (hl), a             ; Escribir byte completo a pantalla
    inc ix
    inc de
    inc h                  ; Siguiente scanline
    djnz plf_write_loop
    xor a
    ld (hl), a             ; scanline 7 bottom padding
    inc h                  ; Keep pair-advance contract: HL is base + 8 scanlines

    pop de                 ; DE = string pointer para siguiente iteraci?n
plf_pair_advance:
    ; HL is one screen character cell below the byte just written (H += 8).
    ; Restore the row base without another stack round-trip.
    ld a, h
    sub 8
    ld h, a
    inc hl                 ; Siguiente byte (siguiente par de columnas)

    dec iyl
    jp nz, plf_pair_loop

    ; --- Attr fill: write attributes from plf_start_byte onwards ---
    ld a, (plf_y_val)
    call _compute_attr_base   ; HL = attr base
    ld a, (_plf_start_byte)
    ld c, a
    add hl, bc             ; Skip indent attrs
    ld a, (plf_attr_val)
    ld (hl), a             ; Write first byte
    ld d, h
    ld e, l
    inc de
    ld a, (_plf_pair_count)
    dec a                  ; remaining after first byte
    jr z, plf_no_ldir      ; start_byte=31 → BC would be 0 → LDIR = 65536 bytes
    ld c, a
    ldir                   ; Fill remaining attrs
plf_no_ldir:
    ; Reset optional caller state
    xor a
    ld (_plf_start_byte), a
    ld (_plf_pair_count), a

    ; (S01) Trailing update de _g_ps64_col/y/attr eliminado. Verificado:
    ; todos los readers (main_puts, main_newline, print_char64, print_big_str,
    ; print_str64) setean los globals antes
    ; de usarlos. Ningún consumidor depende del valor post-retorno.

    pop iy
    pop ix
    ret

; -----------------------------------------------------------------------------
; void print_status_left54_fast(const char *s) __z88dk_fastcall
; Render only logical columns 0..53 of the status bar (27 physical cells).
; Columns 54..63 are owned by draw_clock() and draw_indicator(); keeping this
; left render bounded avoids right-side flicker when user counts update.
; -----------------------------------------------------------------------------
; Same IYL/DI contract as _print_line64_fast.
_print_status_left54_fast:
    ld a, 27
    ld (_plf_pair_count), a
    ld c, h                     ; C = str_hi
    ld h, l                     ; H = str_lo
    ld l, 21                    ; INFO_LINE
    ld a, (_theme_attrs + TA_STATUS)
    ld b, a                     ; B = ATTR_STATUS
    push bc                     ; [str_hi][attr]
    push hl                     ; [y][str_lo]
    call _print_line64_fast
    pop bc
    pop bc
    ret

; -----------------------------------------------------------------------------

_sb_append:
    pop af                  ; return
    pop hl                  ; dst
    pop de                  ; src
    pop bc                  ; limit
    push af                 ; callee-cleaned stack now has only return

sba_loop:
    ; 1. Chequear l?mite: if (dst >= limit) exit
    ; Comparamos HL con BC usando resta temporal
    push hl
    or a                    ; Clear carry
    sbc hl, bc              ; HL = dst - limit
    pop hl
    jr nc, sba_done         ; Si no carry, dst >= limit, salir

    ; 2. Leer fuente
    ld a, (de)
    or a
    jr z, sba_done          ; Si es NULL, fin del string

    ; 3. Copiar
    ld (hl), a
    inc hl
    inc de
    jr sba_loop

sba_done:
    ; HL = return value (new dst pointer)
    ret


; SpecTalkZX status LED: original patterns and fixed-cell blit; model selector.
ind_pattern_solid:
    defb 0x00,0x3C,0x7E,0x7E,0x7E,0x7E,0x3C,0x00
    defb 0x3C,0x42,0x42,0x42,0x42,0x3C,0x00
    defb 0x3C,0x4E,0x4E,0x4E,0x4E,0x3C,0x00
ind_pattern_empty equ ind_pattern_solid + 7
ind_pattern_away equ ind_pattern_solid + 14
ind_select_pattern:
    ld de, ind_pattern_empty
    ld a, (_connected)
    or a
    ret z
    ld de, ind_pattern_away
    ld a, (_local_state)
    cp 1
    ret z
    ld de, ind_pattern_solid
    ret
_draw_indicator:
    ld c, l
    ld hl, 0x50BF
    call ind_select_pattern
    ld b, 8
di_pattern_loop:
    ld a, (de)
    ld (hl), a
    inc de
    inc h
    djnz di_pattern_loop
    ld a, c
    ld (0x5ABF), a
    ret

; SpecTalkZX dev src/inbox.c inbox_draw: preserve the real envelope and blit.
; L is caller-computed visibility; no IRC inbox/overlay/time ownership here.
_inbox_draw:
    ld a, l
    or a
    ld c, 0
    jr z, inbox_envelope_ready
    dec c
inbox_envelope_ready:
    ld de, inbox_envelope
    ld hl, 0x50BA
    ld b, 8
inbox_envelope_line:
    ld a, (de)
    and c
    ld (hl), a
    inc de
    inc h
    djnz inbox_envelope_line
    ret
inbox_envelope:
    defb 0,126,66,102,90,66,126,0

_l_mul32:
    ld h, 0x00
    ; fall through to _hl_mul32

; -----------------------------------------------------------------------------
; hl_mul32: HL = HL * 32 (used by peephole rule for channels[] indexing)
; Replaces 5x add hl,hl (5 bytes) with call (3 bytes) saving 2 bytes/site
; -----------------------------------------------------------------------------
_hl_mul32:
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ret

; NetChessZX 66150ddd asm/overlay/direct/match_picker.asm _match_picker_cursor.
; Keep its bitmap XOR selection; adapt to eight full-width rows starting at 6.
_lobby_cursor:
    ld a, l
    cp 8
    ret nc
    add a, 6
    call _compute_screen_base
    ld c, 8
lobby_cursor_scan:
    push hl
    ld b, 32
lobby_cursor_byte:
    ld a, (hl)
    xor 0xFF
    ld (hl), a
    inc l
    djnz lobby_cursor_byte
    pop hl
    inc h
    dec c
    jr nz, lobby_cursor_scan
    ret

; SpecTalkZX e569156 40_text_numeric_screen.asm _scroll_main_zone.
; CPU copy bounded to chat rows 4..19, physical columns 11..31.
; Preserve IX/IY/SP and the caller's interrupt state; never copy the lobby.
_scroll_main_zone:
    ld a, 4
smz_row_loop:
    push af
    call _compute_screen_base
    ld a, l
    or 11
    ld e, a
    ld d, h
    pop af
    push af
    inc a
    call _compute_screen_base
    ld a, l
    or 11
    ld l, a
    ld a, 8
smz_scanline_loop:
    push af
    push hl
    push de
    ld bc, 21
    ldir
    pop de
    pop hl
    inc d
    inc h
    pop af
    dec a
    jr nz, smz_scanline_loop
    pop af
    inc a
    cp 19
    jr nz, smz_row_loop
    ld de, 0x588B
    ld hl, 0x58AB
    ld a, 15
smz_attr_loop:
    push af
    ld bc, 21
    ldir
    ld bc, 11
    add hl, bc
    ex de, hl
    add hl, bc
    ex de, hl
    pop af
    dec a
    jr nz, smz_attr_loop
    ld hl, 0x506B
    ld a, 8
smz_clear19_px:
    push af
    xor a
    ld bc, 21
    call _fast_fill_attr
    inc h
    ld l, 0x6B
    pop af
    dec a
    jr nz, smz_clear19_px
    ld hl, 0x5A6B
    ld a, (_theme_attrs + TA_MAIN_BG)
    ld bc, 21
    jp _fast_fill_attr


; NetChessZX 66150ddd taboption.asm + timer_roll.asm, GPL-2.0-only.
; Original descriptor, callback dispatch, focus and four-phase Ikkle rolling.
; Adaptations: resident BSS/font, three Ouija groups, row-2 renderer, cooperative
; Ouija network pump; omit chess/about dependencies and unrelated clock entries.
PUBLIC _taboption_init, _taboption_key, _taboption_hide, _taboption_cursor
EXTERN _spectrum_render_menu, _ui_menu_tabs, _ui_menu_labels
EXTERN _net_poll, _app_tick, _ui_tick
EXTERN _app_menu_lobby, _app_menu_next, _app_menu_open
EXTERN _app_menu_up, _app_menu_down, _app_menu_state
EXTERN _app_menu_favorite, _app_menu_connect
EXTERN _app_menu_theme1, _app_menu_theme2, _app_menu_theme3, _app_menu_theme4
DEFC taboption_cache = timer_roll_buffer + 5
DEFC timer_roll_font = ikkle_packed
DEFC NETCHESSZX_MENU_FILE_TEXT_COL = 1
DEFC _spectrum_frame_wait = _frame_wait
_taboption_init:
    xor a
    ld (_ui_menu_visible), a
    ld (_ui_menu_focus), a
    ld (_ui_menu_item), a
    ret
_netchesszx_setup_nav_key_alias:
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
    dec c
    srl c
    ld d, 0x01
    jr c, dmc_even_col
    ld d, 0x1f
    dec b
dmc_even_col:
    srl b
    sbc a, a
    and 0x78
    or 0x80
    ld e, a
    set 6, c
    ld h, 0x41
dmc_scan_loop:
    ld l, c
    ld a, (hl)
    xor d
    ld (hl), a
    inc l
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
_taboption_set_menu:
    ld (taboption_menu_ptr),hl
    xor a
    ld l,a
    ld h,a
    ld (taboption_focus_addr),hl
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
    ld a,l
    rrca
    rrca
    rrca
    rrca
    call taboption_label_ptr
    ld de,taboption_cache
    ld bc,5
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
    ld a,0x42
    jp tr_start

taboption_label_ptr:
    and 15
    ld e,a
    add a,a
    add a,a
    add a,e
    ld hl,(taboption_menu_ptr)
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
_spectrum_gui_handle_menu_key:
_netchesszx_asm_menu_key:
    ld a,l
    cp 0x90
    jr nz,taboption_key_visible
    jr taboption_key_toggle
taboption_key_visible:
    ld a,(taboption_visible_addr)
    or a
    ret z
    call _netchesszx_setup_nav_key_alias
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
    jr z,taboption_key_render_zero
    call taboption_select_root
    ld a,(taboption_focus_addr)
    inc a
; Focus landed on a tab: a group rolls straight into its first action, the
; mirror of the roll back to its label when focus leaves.
taboption_key_render_enter:
    ld l,a
    call _spectrum_render_menu
    ld a,1
    jr taboption_key_roll
taboption_key_render_zero:
    ld l,a
    call _spectrum_render_menu
    jr taboption_key_zero

taboption_key_move:
    push af
    ld a,2
    call taboption_key_roll
    call taboption_focus_info
    pop af
    ld a,(taboption_focus_addr)
    ld c,a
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
    ld b,a
    ld a,c
    add a,a
    add a,a
    add a,a
    or b
    or 0x80
    push af
    call taboption_select_root
    pop af
    jr taboption_key_render_enter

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
    dec a
    jr nz,taboption_key_roll_add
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
    ld c,a
    ld a,b
    rlca
    rlca
    rlca
    rlca
    or c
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
    jr taboption_key_roll_phase
taboption_key_roll_done:
    ld a,l
    and 15
    ld (taboption_item_addr),a
    jr taboption_key_zero

taboption_key_enter:
    call taboption_focus_info
    ld a,c
    or a
    jr z,tke_idx
    ld a,(taboption_item_addr)
    sub d
    dec a
tke_idx:
    add a,e
    add a,a
    add a,b
    add a,5
    ld e,a
    ld d,0
    ld hl,(taboption_menu_ptr)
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
    ld hl,(taboption_menu_ptr)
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
    ld hl,(taboption_menu_ptr)
    cp (hl)
    ret nc
    ld d,a
    inc hl
    ld a,(hl)
    inc hl
    ld h,(hl)
    ld l,a
    ld c,NETCHESSZX_MENU_FILE_TEXT_COL
tft_tab:
    ld b,0
tft_len:
    ld a,(hl)
    inc hl
    or a
    jr z,tft_eol
    inc b
    jr tft_len
tft_eol:
    ld a,d
    or a
    scf
    ret z
    ld a,b
    inc a
    add a,c
    ld c,a
    dec d
    jr tft_tab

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
    ld a,(timer_roll_buffer+4)
    and 16
    rlca
    rlca
    rlca
    or 0x40
    or l
    ld (timer_roll_buffer+3),a
    xor a
    srl c
    sbc a,a
    xor 0xf0
    ld (timer_roll_buffer+2),a
    ld de,timer_roll_buffer+10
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

; A=q (1..4). Source is strip+q; mask at +2, dest at +3.
tr_paint:
    ld c,a
    ld b,0
    ld hl,timer_roll_buffer+10
    add hl,bc
    ex de,hl
    ld hl,(timer_roll_buffer+3)
    ld a,(timer_roll_buffer+2)
    ld c,a
    ld b,4
tr_paint_row:
    ld a,(de)
    bit 5,(ix+0)
    jr z,tr_paint_merge
    xor c
tr_paint_merge:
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

taboption_menu_ptr:
    defw taboption_menu
taboption_menu:
    defb 3
    defw _ui_menu_tabs
    defw _ui_menu_labels
    defb 5, 3, 4
    defw _app_menu_lobby, _app_menu_next, _app_menu_open, _app_menu_up, _app_menu_down
    defw _app_menu_state, _app_menu_favorite, _app_menu_connect
    defw _app_menu_theme1, _app_menu_theme2, _app_menu_theme3, _app_menu_theme4

; SpecTalkZX e569156: original raw keyboard map and debounced/repeating input.
PUBLIC _in_inkey, asm_in_inkey
; =============================================================================
; COMPACT KEYBOARD READER (replaces z88dk in_inkey)
; Saves ~80 bytes: no rowtable (bit-scan instead), no CAPS+SYM table section,
; no ghost-key detection (unnecessary for single-user IRC client).
; Returns: HL = ASCII code (0 if no key)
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
    ; CAPS is pressed ? check if SYM also pressed
    bit 1, a
    jr z, ik_nokey         ; both shifts = ignore (no CTRL codes needed)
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
; Uses globals: last_k, repeat_timer, debounce_zero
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
    ld a, l
    or a
    jr nz, rk_got_key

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
    ld b, a             ; B = k

    ; if (k == '0' && debounce_zero > 0) ? suppress
    cp '0'
    jr nz, rk_check_new
    ld hl, _debounce_zero
    ld a, (hl)
    or a
    jr z, rk_check_new
    dec (hl)
    jr rk_ret_zero

rk_check_new:
    ; if (k != last_k) ? new key
    ld a, (_last_k)
    cp b
    jr z, rk_repeat

    ; --- Case fold check: ignore Shift release (e.g. 'S' ? 's') ---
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
    ; Same letter, just shift change ? update but don't emit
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
    ; k == last_k ? auto-repeat handling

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
    jr rk_ret_zero

rk_rep_fire:
    ; Timer expired ? emit based on key type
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
_theme_raw:
    BINARY "../assets/themes.bin"

SECTION bss_user
glyph_buffer: defs 6
cache_scr_base: defs 2
cache_atr_base: defs 2
cache_row_y: defs 1

PUBLIC _ui_menu_visible, _ui_menu_focus, _ui_menu_item
taboption_visible_addr:
_ui_menu_visible: defs 1
taboption_focus_addr:
_ui_menu_focus: defs 1
taboption_item_addr:
_ui_menu_item: defs 1
timer_roll_buffer: defs 18

_last_k: defs 1
_repeat_timer: defs 1
_debounce_zero: defs 1

_plf_start_byte: defs 1
_plf_pair_count: defs 1
plf_attr_val: defs 1
plf_y_val: defs 1
plf_left_buf: defs 6
