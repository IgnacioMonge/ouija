; Stack depth of the firmware calls Memoria makes, measured below a private stack.
; Results at RES: +0 $AA when done, +1 page reserved, +2 depth of PAGEIN+RESERVEPAGE+PAGEOUT,
; +3 depth of PAGEIN+PUSHPAGEB+POPPAGEB+PAGEOUT, +4 depth of PAGEIN+FREEPAGE+PAGEOUT.
; A depth counts every byte written below the caller's SP, the call's return address included.
defc RES    = 0x9000
defc SAVESP = RES + 0x60
defc AREA   = 0xBE00          ; 256 sentinel bytes below the test stack
defc TOP    = 0xBF00
    org 0x8000
    di
    ld   (SAVESP), sp
    ld   sp, 0xBD00
    call fill
    ld   sp, TOP
    call 0x3FF9               ; PAGEIN
    ld   a, 0x4F
    call 0x3E9F               ; RESERVEPAGE
    ld   (RES + 1), a
    call 0x007C               ; PAGEOUT
    ld   sp, 0xBD00
    call measure
    ld   (RES + 2), a
    call fill
    ld   sp, TOP
    call 0x3FF9
    ld   a, (RES + 1)
    call 0x3E87               ; PUSHPAGEB
    call 0x3E8A               ; POPPAGEB
    call 0x007C
    ld   sp, 0xBD00
    call measure
    ld   (RES + 3), a
    call fill
    ld   sp, TOP
    call 0x3FF9
    ld   a, (RES + 1)
    call 0x3EA2               ; FREEPAGE
    call 0x007C
    ld   sp, 0xBD00
    call measure
    ld   (RES + 4), a
    ld   a, 0xAA
    ld   (RES), a
    ld   sp, (SAVESP)
    ei
    ret
fill:
    ld   hl, AREA
    ld   de, AREA + 1
    ld   bc, 255
    ld   (hl), 0xA5
    ldir
    ret
measure:                      ; A = bytes used below TOP (255 = the whole area or more)
    ld   hl, AREA
    ld   b, 255
scan:
    ld   a, (hl)
    cp   0xA5
    jr   nz, found
    inc  hl
    djnz scan
found:
    ld   a, b
    ret
