; Codec: the serial conversions Contactos and Persistencia call on every lookup, in Z80 for
; size. codec.c holds the same contract in C for the host tests. GPL-2.0-only.
SECTION code_user
PUBLIC _serial_pack, _serial_text, _hex_value, _valid_serial, _decimal_digits

; Fastcall L = byte. This parser accepts either case for a cartridge identity.
_hex_value:
    ld   a, l
    call identity_digit
    ld   l, a
    ret
identity_digit:
    sub  '0'
    cp   10
    ret  c
    add  a, '0'
    or   32
    sub  'a'
    cp   6
    jr   nc, invalid_digit
    add  a, 10
    ret
invalid_digit:
    ld   a, 255
    ret

_valid_serial:
    ld   b, 16
identity_loop:
    ld   a, (hl)
    inc  hl
    call identity_digit
    inc  a                       ; 255 is the only invalid result
    jr   z, pack_bad
    djnz identity_loop
    ld   a, (hl)
    or   a
    jr   nz, pack_bad
    ld   l, 1
    ret

; char *decimal_digits(char *out, uint16_t value) __z88dk_callee.
; HL holds the remaining value, DE the next output cell. That cell is initially
; NUL to suppress leading zeros, or '0' once a higher digit has been written.
_decimal_digits:
    pop  bc
    pop  de
    pop  hl
    push bc
    xor  a
    ld   (de), a
    ld   bc, -10000
    call decimal_place
    ld   bc, -1000
    call decimal_place
    ld   bc, -100
    call decimal_place
    ld   bc, -10
    call decimal_place
    ld   a, l
    add  a, '0'
    ld   (de), a
    inc  de
    xor  a
    ld   (de), a
    ex   de, hl
    ret
decimal_place:
    ld   a, '0'-1
decimal_subtract:
    inc  a
    add  hl, bc
    jr   c, decimal_subtract
    sbc  hl, bc                  ; restore the last subtraction, carry is clear
    cp   '0'
    jr   nz, decimal_store
    ld   a, (de)
    or   a
    ret  z
decimal_store:
    ld   (de), a
    inc  de
    ld   a, '0'
    ld   (de), a
    ret

; uint8_t serial_pack(const char *text, uint8_t *bytes) __z88dk_callee
; Exactly 16 lowercase hex digits then NUL: 1 with the 8 bytes stored, else 0.
_serial_pack:
    pop  bc
    pop  hl                       ; text
    pop  de                       ; bytes
    push bc
    ld   a, h
    or   l
    jr   z, pack_bad
    ld   b, 8
pack_byte:
    call pack_digit
    jr   c, pack_bad
    rlca
    rlca
    rlca
    rlca
    ld   c, a
    call pack_digit
    jr   c, pack_bad
    or   c
    ld   (de), a
    inc  de
    djnz pack_byte
    ld   a, (hl)
    or   a
    ld   l, 1
    ret  z
pack_bad:
    ld   l, 0
    ret
; A = the value of the digit at (HL), HL advanced; carry for anything but 0-9 a-f.
pack_digit:
    ld   a, (hl)
    inc  hl
    sub  '0'
    cp   10
    ccf
    ret  nc
    sub  'a' - '0'
    cp   6
    ccf
    ret  c
    add  a, 10                    ; no carry: A <= 15
    ret

; void serial_text(const uint8_t *bytes, char *text) __z88dk_callee: 16 lowercase digits, NUL.
_serial_text:
    pop  bc
    pop  hl                       ; bytes
    pop  de                       ; text
    push bc
    ld   b, 8
text_byte:
    ld   a, (hl)
    rrca
    rrca
    rrca
    rrca
    call text_digit
    ld   a, (hl)
    call text_digit
    inc  hl
    djnz text_byte
    xor  a
    ld   (de), a
    ret
text_digit:
    and  15
    add  a, '0'
    cp   '9' + 1
    jr   c, text_store
    add  a, 'a' - '9' - 1
text_store:
    ld   (de), a
    inc  de
    ret
