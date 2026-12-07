; Does the cartridge's NMI menu leave the low RAM alone? Runs like the client: own stack at the
; top of memory ($FFFF down, over the UDG area), IM1, never back to BASIC.
; Ranges: printer buffer $5B00-$5BFF and $5D0C-$5FFF (between the BASIC loader and the origin).
; Row 0 of attributes: green while both patterns hold, red once one broke.
; The byte at $4000 counts frames, to show the loop is alive after the menu returns.
    org 0x8000
    di
    ld   sp, 0
    ld   hl, 0x5B00
    ld   bc, 256
    call fill
    ld   hl, 0x5D0C
    ld   bc, 756
    call fill
    xor  a
    ld   (bad), a
    ei
loop:
    halt
    ld   hl, 0x5B00
    ld   bc, 256
    call check
    ld   hl, 0x5D0C
    ld   bc, 756
    call check
    ld   a, (bad)
    or   a
    ld   a, 0x20
    jr   z, paint
    ld   a, 0x10
paint:
    ld   hl, 0x5800
    ld   b, 32
row:
    ld   (hl), a
    inc  hl
    djnz row
    ld   hl, 0x4000
    inc  (hl)
    jr   loop
fill:
    ld   a, l
    xor  0x5A
    ld   (hl), a
    inc  hl
    dec  bc
    ld   a, b
    or   c
    jr   nz, fill
    ret
check:
    ld   a, l
    xor  0x5A
    cp   (hl)
    jr   z, same
    ld   a, 1
    ld   (bad), a
same:
    inc  hl
    dec  bc
    ld   a, b
    or   c
    jr   nz, check
    ret
bad:
    defb 0
