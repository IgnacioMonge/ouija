; Spectranet page-pool and 128K bank probe, called once with RANDOMIZE USR 32768.
; Results at RES (see fusex-probe.py). Firmware entries: PAGEIN $3FF9, PAGEOUT $007C,
; PUSHPAGEB $3E87, POPPAGEB $3E8A, RESERVEPAGE $3E9F, FREEPAGE $3EA2.
defc RES    = 0x9000
defc DONE   = RES             ; $AA when finished
defc COUNT  = RES + 1         ; pages RESERVEPAGE handed out
defc B0PRE  = RES + 2         ; ($C000) on entry
defc RB1    = RES + 3         ; bank 1 read back ($A1 if banking works)
defc RSRAM  = RES + 4         ; byte copied $C000 -> SRAM page with bank 3 mapped ($A3)
defc RB3    = RES + 5         ; ($C000) after the cartridge calls ($A3: bank 3 still mapped)
defc RB1B   = RES + 6         ; bank 1 again ($A1)
defc RB0    = RES + 7         ; bank 0 again (== B0PRE)
defc TABLE  = RES + 0x10      ; copy of the 23 owner bytes at $3FD4
defc PAGES  = RES + 0x30      ; page numbers handed out, in order
defc SAVESP = RES + 0x60

    org 0x8000
    di
    ld   (SAVESP), sp
    ld   sp, 0xBF00           ; below $C000: banks are switched under the BASIC stack
    ld   a, (0xC000)
    ld   (B0PRE), a
    ld   bc, 0x7FFD
    ld   a, 0x11
    out  (c), a
    ld   a, 0xA1
    ld   (0xC000), a
    ld   a, 0x13
    out  (c), a
    ld   a, 0xA3
    ld   (0xC000), a
    ld   a, 0x11
    out  (c), a
    ld   a, (0xC000)
    ld   (RB1), a
    ld   a, 0x13
    out  (c), a               ; bank 3 stays mapped across the cartridge calls
    call 0x3FF9               ; PAGEIN
    ld   hl, 0x3FD4
    ld   de, TABLE
    ld   bc, 23
    ldir
    ld   hl, PAGES
    ld   c, 0
reserve:
    ld   a, 0x4F
    push hl
    push bc
    call 0x3E9F               ; RESERVEPAGE
    pop  bc
    pop  hl
    jr   c, reserved
    ld   (hl), a
    inc  hl
    inc  c
    jr   reserve
reserved:
    ld   a, c
    ld   (COUNT), a
    or   a
    jr   z, out
    push bc
    ld   a, (PAGES)
    call 0x3E87               ; PUSHPAGEB
    ld   a, (0xC000)
    ld   (0x2000), a
    ld   a, (0x2000)
    ld   (RSRAM), a
    call 0x3E8A               ; POPPAGEB
    pop  bc
    ld   b, c
    ld   hl, PAGES
free:
    ld   a, (hl)
    push hl
    push bc
    call 0x3EA2               ; FREEPAGE
    pop  bc
    pop  hl
    inc  hl
    djnz free
out:
    call 0x007C               ; PAGEOUT
    ld   a, (0xC000)
    ld   (RB3), a
    ld   bc, 0x7FFD
    ld   a, 0x11
    out  (c), a
    ld   a, (0xC000)
    ld   (RB1B), a
    ld   a, 0x10
    out  (c), a
    ld   a, (0xC000)
    ld   (RB0), a
    ld   sp, (SAVESP)
    ld   a, 0xAA
    ld   (DONE), a
    ei
    ret
