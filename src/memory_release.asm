; Memoria at load time: free the SRAM pages an earlier load of this client still holds. The
; firmware clears its page table only when the cartridge starts, so a client loaded again
; without a power cycle would find 18 of the 20 pages taken by the one before it.
; tools/cold.py assembles this after load_neon.asm, in the TAP's first CODE block, which runs
; before memory_stage reserves anything and which the resident then overwrites. It defines
; OWNER from MEMORY_OWNER in memory_map.h. Call with interrupts disabled; changes AF, BC, DE
; and HL. GPL-2.0-only.
;
; The owner table is not a documented contract. RESERVEPAGE's own code says where it is, so
; this frees only where that code is the routine below (every image from 0.8 to 1.6) and
; takes the number of slots from it (25 in 0.8, 23 since 0.9). Any other firmware keeps every page and
; the client reports "No free SRAM" as before. A page tagged OWNER at load time belongs to a
; client that is no longer running: the ROM tags its own pages $D7, $D8 or a flash page.
defc PAGEIN      = $3FF9
defc PAGEOUT     = $007C          ; returns to the caller
defc RESERVEPAGE = $3E9F
defc FREEPAGE    = $3EA2          ; A = page; changes A, HL and the flags
defc OWNERS      = $3FD4          ; one owner byte per page from FIRST_PAGE; 0 is free
defc FIRST_PAGE  = $C1

memory_release:
    call PAGEIN
    ld   hl,(RESERVEPAGE+1)       ; where the jump table sends RESERVEPAGE
    ld   a,(hl)
    cp   $06                      ; ld b,n: the number of slots
    jr   nz,release_done
    inc  hl
    ld   b,(hl)
    inc  hl
    ld   de,reserve_scan
    ld   c,reserve_scan_end-reserve_scan
release_check:
    ld   a,(de)
    cp   (hl)
    jr   nz,release_done
    inc  hl
    inc  de
    dec  c
    jr   nz,release_check
    ld   de,OWNERS
    ld   c,FIRST_PAGE
release_slot:
    ld   a,(de)
    cp   OWNER
    jr   nz,release_next
    push bc
    push de
    ld   a,c
    call FREEPAGE
    pop  de
    pop  bc
release_next:
    inc  e
    inc  c
    djnz release_slot
release_done:
    jp   PAGEOUT

; RESERVEPAGE after its slot count: ld hl,OWNERS, the scan for a zero byte that stores the
; caller's tag there or sets carry, and the page it returns, the slot's offset plus FIRST_PAGE.
reserve_scan:
    defb $21, OWNERS & $FF, OWNERS >> 8
    defb $08, $7E, $A7, $28, $05, $2C, $10, $F9, $37, $C9
    defb $08, $77, $7D, $D6, OWNERS & $FF, $C6, FIRST_PAGE, $C9
reserve_scan_end:
