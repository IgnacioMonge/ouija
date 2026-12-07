; Prototype only (audit scratch): 32-byte history row = kind, length, 30 bytes of 6-bit text.
    org $8000
; --- bit-serial variant -------------------------------------------------------
; pack_s: DE = "kind, ' ', text, NUL", HL = record
pack_s:
    ld   a,(de)
    ld   (hl),a
    inc  hl
    inc  de
    inc  de
    push hl
    inc  hl
    ld   bc,1               ; B = length, C = bit buffer with sentinel
ps_char:
    ld   a,(de)
    or   a
    jr   z,ps_end
    inc  de
    inc  b
    cp   $60
    jr   c,ps_fold
    sub  $20
ps_fold:
    sub  $20
    add  a,a
    add  a,a
    inc  a
    inc  a                  ; cccccc10: the 1 ends the six data bits
ps_bit:
    add  a,a
    jr   z,ps_char
    rl   c
    jr   nc,ps_bit
    ld   (hl),c
    inc  hl
    ld   c,1
    jr   ps_bit
ps_end:
    ld   a,c
    dec  a
    jr   z,ps_len
ps_flush:
    sla  c
    jr   nc,ps_flush
    ld   (hl),c
ps_len:
    pop  hl
    ld   (hl),b
    ret
pack_s_end:
; unpack_s: HL = record, DE = buffer for "kind, ' ', text, NUL"
unpack_s:
    ldi
    ld   a,32
    ld   (de),a
    inc  de
    ld   b,(hl)
    inc  hl
    inc  b
    ld   c,$80
    jr   us_next
us_char:
    ld   a,1
us_bit:
    sla  c
    jr   nz,us_have
    ld   c,(hl)
    inc  hl
    rl   c
us_have:
    rla
    cp   64
    jr   c,us_bit
    sub  32
    ld   (de),a
    inc  de
us_next:
    djnz us_char
    xor  a
    ld   (de),a
    ret
unpack_s_end:
; --- group variant: byte = char | two bits of every fourth char ------------------
; pack_g: DE = "kind, ' ', text, NUL", HL = record
pack_g:
    ld   a,(de)
    ld   (hl),a
    inc  hl
    inc  de
    inc  de
    push hl
    inc  hl
    ld   bc,$0A00           ; B = groups, C = length
pg_group:
    call pg_get
    ld   (hl),a
    inc  hl
    call pg_get
    ld   (hl),a
    inc  hl
    call pg_get
    ld   (hl),a
    call pg_get             ; fourth char: two bits to the top of each byte, last first
    push bc
    ld   b,3
pg_spread:
    rrca
    rrca
    ld   c,a
    and  $C0
    or   (hl)
    ld   (hl),a
    ld   a,c
    dec  hl
    djnz pg_spread
    pop  bc
    inc  hl
    inc  hl
    inc  hl
    inc  hl
    djnz pg_group
    pop  hl
    ld   (hl),c
    ret
pg_get:
    ld   a,(de)
    or   a
    ret  z                  ; past the end: space, without advancing
    inc  de
    inc  c
    cp   $60
    jr   c,pg_fold
    sub  $20
pg_fold:
    sub  $20
    ret
pack_g_end:
; unpack_g: HL = record, DE = buffer
unpack_g:
    ldi
    ld   a,32
    ld   (de),a
    inc  de
    ld   a,(hl)
    inc  hl
    push de
    push af
    ld   b,10
ug_group:
    ld   c,0
    call ug_one
    call ug_one
    call ug_one
    ld   a,c
    call ug_put
    djnz ug_group
    pop  af
    pop  hl
    ld   e,a
    ld   d,0
    add  hl,de
    ld   (hl),d
    ret
ug_one:
    ld   a,(hl)
    inc  hl
    add  a,a
    rl   c
    add  a,a
    rl   c
    rrca
    rrca
ug_put:
    add  a,32
    ld   (de),a
    inc  de
    ret
unpack_g_end:
