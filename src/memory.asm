; Memoria: the only code that pages cartridge SRAM. docs/memory.md (SpectraNext): keep
; interrupts disabled from before PAGEIN until after PAGEOUT; PUSHPAGEB/POPPAGEB are a pair
; inside one stack frame; RESERVEPAGE takes a non-zero owner tag in A. The ROM promises
; neither IX (SDCC's frame pointer) nor IY (sdcc_iy), so both are kept. GPL-2.0-only.
SECTION code_user
PUBLIC _memory_copy, _memory_reserve
EXTERN asm_z80_push_di, asm_z80_pop_ei
defc PAGEIN      = $3FF9
defc PAGEOUT     = $007C
defc PUSHPAGEB   = $3E87
defc POPPAGEB    = $3E8A
defc RESERVEPAGE = $3E9F
defc OWNER       = $4F            ; MEMORY_OWNER in memory_map.h

SECTION bss_user
PUBLIC _memory_page, _memory_source, _memory_target, _memory_length
_memory_page:   defs 1
_memory_source: defs 2
_memory_target: defs 2
_memory_length: defs 2
reserved:       defs 1

SECTION code_user
; void memory_copy(void): LDIR memory_length bytes, memory_source to memory_target, with
; memory_page in Page B. memory.c keeps every copy inside one region and never zero bytes.
_memory_copy:
    call asm_z80_push_di
    push ix
    push iy
    call PAGEIN
    ld   a, (_memory_page)
    call PUSHPAGEB
    ld   hl, (_memory_source)
    ld   de, (_memory_target)
    ld   bc, (_memory_length)
    ldir
    call POPPAGEB
    call PAGEOUT
    pop  iy
    pop  ix
    call asm_z80_pop_ei
    ret

; uint8_t memory_reserve(void): a new page, 0 when none is left.
_memory_reserve:
    call asm_z80_push_di
    push ix
    push iy
    call PAGEIN
    ld   a, OWNER
    call RESERVEPAGE
    jr   nc, reserve_ok
    xor  a
reserve_ok:
    ld   (reserved), a
    call PAGEOUT
    pop  iy
    pop  ix
    call asm_z80_pop_ei
    ld   a, (reserved)
    ld   l, a
    ret
