; Memoria: the only code that pages cartridge SRAM. docs/memory.md (SpectraNext): keep
; interrupts disabled from before PAGEIN until after PAGEOUT; PUSHPAGEB/POPPAGEB are a pair
; inside one stack frame; RESERVEPAGE takes a non-zero owner tag in A. The ROM promises
; neither IX (SDCC's frame pointer) nor IY (sdcc_iy), so both are kept. GPL-2.0-only.
SECTION code_user
PUBLIC _memory_copy, _memory_reserve, _memory_read, _memory_write, _memory_find_key
PUBLIC _memory_list_matches, _memory_history, _memory_stage, _overlay_enter
EXTERN asm_z80_push_di, asm_z80_pop_ei, asm_dzx0_standard, _net_cartridge, __BSS_head
defc PAGEIN      = $3FF9
defc PAGEOUT     = $007C
defc PUSHPAGEB   = $3E87
defc POPPAGEB    = $3E8A
defc RESERVEPAGE = $3E9F
defc WINDOW      = $2000          ; MEMORY_WINDOW in memory_map.h
defc PAGE_BYTES  = 4096           ; MEMORY_PAGE_BYTES
defc OWNER       = $4F            ; MEMORY_OWNER
defc STAGE_BASE  = 4              ; MEMORY_ASSETS
defc OVL_FIRST   = 5              ; MEMORY_OVL_FIRST
defc REGIONS     = 24             ; MEMORY_TOTAL_REGIONS: eight required, sixteen optional
defc OVL_SLOT_BYTES      = 3840   ; OVERLAY_SLOT_BYTES
defc OVL_MATCH_BSS_BYTES = 768    ; OVL_MATCH_BSS_BYTES

SECTION data_user
PUBLIC _memory_pages, _overlay_current, _memory_page, _memory_writes
PUBLIC _memory_offset, _memory_buffer, _memory_length
_memory_pages:     defb 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0
_overlay_current:  defb $FF
_memory_page:      defb 0
_memory_writes:    defb 0
_memory_offset:    defw 0
_memory_buffer:    defw 0
_memory_length:    defw 0
source:            defw 0
reserved:          defb 0

SECTION bss_user
PUBLIC _overlay_slot, _ovl_match_bss
_overlay_slot:  defs OVL_SLOT_BYTES
_ovl_match_bss: defs OVL_MATCH_BSS_BYTES
history_full:   defs 1

SECTION code_user
; uint8_t memory_history(uint16_t key, void *row, uint8_t mode) __z88dk_callee
; Only WRITE (1) may reserve an optional page. A failed reservation is remembered.
; Modes 2/3 become copy-gate modes 6/7: one invalid marker / all 64 invalid markers.
_memory_history:
    pop  bc
    pop  hl                       ; key
    pop  de                       ; row in resident RAM
    dec  sp
    pop  af                       ; mode
    push bc
    ld   c, a
    ld   (_memory_buffer), de
    ld   a, h
    cp   4                        ; HISTORY_KEYS = 1024
    jr   nc, history_absent
    ld   b, 6
history_offset:
    add  hl, hl                   ; key * 64: high nibble = chat, low 12 bits = row offset
    djnz history_offset
    ld   a, h
    ld   e, a
    and  15
    ld   h, a
    ld   (_memory_offset), hl
    ld   a, e
    xor  h
    rrca
    rrca
    rrca
    rrca
    ld   e, a
    ld   d, 0
    ld   hl, _memory_pages + 8
    add  hl, de
    ld   de, 64
    ld   (_memory_length), de
    ld   a, (hl)
    or   a
    jr   nz, history_existing
    ld   a, c
    dec  a
    jr   nz, history_absent
    ld   a, (history_full)
    or   a
    jr   nz, history_absent
    push hl
    call _memory_reserve
    pop  hl
    ld   c, 1                     ; only WRITE reaches reservation
    ld   (hl), a
    or   a
    jr   z, history_exhausted
    ld   (_memory_page), a
    ld   a, 7                     ; new pages have unknown contents
    ld   (_memory_writes), a
    call _memory_copy             ; leaves row pointer and offset intact
    ld   c, 1
    jr   history_mode
history_existing:
    ld   (_memory_page), a
history_mode:
    ld   a, c
    cp   2
    jr   c, history_transfer
    xor  4
history_transfer:
    ld   (_memory_writes), a
    call _memory_copy
    ld   l, 1
    ret
history_exhausted:
    inc  a                        ; reserve returned zero
    ld   (history_full), a
history_absent:
    ld   l, 0
    ret

; Scan the 32 packed entries while their page is mapped once. The result can use
; the reservation scratch because neither operation calls the other.
_memory_find_key:
    ld   a, 3
    ld   (_memory_writes), a
    ld   a, 32
    jr   list_result
_memory_list_matches:
    ld   a, 4
    ld   (_memory_writes), a
    xor  a
list_result:
    ld   (reserved), a            ; default for an invalid list or unreserved page
    pop  bc
    dec  sp
    pop  af                       ; list
    pop  de                       ; key in resident RAM
    push bc
    ld   hl, 4
    or   a
    jr   z, key_list
    dec  a
    ld   hl, 265                  ; second list, after its four-byte magic
    jr   z, key_list
    jr   list_return
key_list:
    ld   (_memory_offset), hl
    ld   (_memory_buffer), de
    ld   hl, 256
    ld   (_memory_length), hl
    ld   a, (_memory_pages+2)
    ld   (_memory_page), a
    call _memory_copy
list_return:
    ld   a, (reserved)
    ld   l, a
    ret
; void memory_read(uint8_t region, uint16_t offset, void *to, uint16_t length) __z88dk_callee
; void memory_write(uint8_t region, uint16_t offset, const void *from, uint16_t length) __z88dk_callee
; Stack: return, region (one byte), offset, buffer, length.
_memory_read:
    ld   c, 0
    jr   take_arguments
_memory_write:
    ld   c, 1
take_arguments:
    pop  hl                       ; return
    dec  sp
    pop  af                       ; A = region
    pop  de
    ld   (_memory_offset), de
    pop  de
    ld   (_memory_buffer), de
    pop  de
    ld   (_memory_length), de
    push hl
    ld   hl, _memory_pages
    add  a, l
    ld   l, a
    adc  a, h
    sub  l
    ld   h, a
    ld   a, (hl)
    ld   (_memory_page), a
    ld   a, c
    ld   (_memory_writes), a
    ; fall through
; void memory_copy(void): memory_length bytes between memory_buffer and the page's
; memory_offset: 0 reads, 1 writes, 2 expands the ZX0 data there into memory_buffer (length 1
; for the bounds check), 3 finds a key, 4 compares the list payload,
; 5 expands ZX0 from memory_buffer into the page, 6 invalidates one history row, 7 invalidates every row in its page.
; Nothing for zero bytes or past the page.
_memory_copy:
    ld   a, (_memory_page)
    or   a
    ret  z                       ; never map an unreserved region, especially page 0
    ld   bc, (_memory_length)
    ld   a, b
    or   c
    ret  z
    ld   hl, (_memory_offset)
    add  hl, bc
    ret  c
    ld   de, PAGE_BYTES + 1
    sbc  hl, de                   ; carry clear from the add above
    ret  nc                       ; ends past the page
    ld   hl, (_memory_offset)
    ld   de, WINDOW
    add  hl, de
    ld   de, (_memory_buffer)
    ld   a, (_memory_writes)
    cp   1
    jr   z, write_dir
    cp   5
    jr   nz, direction_set
write_dir:
    ex   de, hl                   ; write/expand-in: from the buffer into the window
direction_set:
    ld   (source), hl
    ld   (_memory_buffer), de     ; now the target
    call asm_z80_push_di
    push ix
    push iy
    call PAGEIN
    ld   a, (_memory_page)
    call PUSHPAGEB
    ld   hl, (source)
    ld   de, (_memory_buffer)
    ld   a, (_memory_writes)
    cp   6
    jr   nc, history_marks
    cp   5
    jr   z, expand
    cp   2
    jr   z, expand
    jr   c, copy_bytes
    cp   3
    jr   z, find_key
    ld   b, 0                     ; 256 payload bytes
compare_bytes:
    ld   a, (de)
    cp   (hl)
    jr   nz, copied
    inc  hl
    inc  de
    djnz compare_bytes
    ld   a, 1
    ld   (reserved), a
    jr   copied
copy_bytes:
    ld   bc, (_memory_length)
    ldir
    jr   copied
history_marks:
    jr   nz, clear_history
    ld   (hl), 1
    jr   copied
clear_history:
    ; Only byte zero is consulted before a cache hit; the remaining bytes may stay unknown.
    xor  a
    ld   (history_full), a        ; a reset session may try one reservation again
    ld   hl, WINDOW
    ld   de, 64
    ld   b, 64
clear_history_row:
    ld   (hl), 1
    add  hl, de
    djnz clear_history_row
    jr   copied
expand:
    call asm_dzx0_standard
    jr   copied
find_key:
    ld   c, 0
key_slot:
    push de
    ld   b, 8
key_byte:
    ld   a, (de)
    cp   (hl)
    jr   nz, key_miss
    inc  hl
    inc  de
    djnz key_byte
    pop  de
    ld   a, c
    ld   (reserved), a
    jr   copied
key_miss:
    ld   a, b                     ; skip the rest of the record, including this byte
    add  a, l
    ld   l, a
    jr   nc, key_next
    inc  h
key_next:
    pop  de
    inc  c
    ld   a, c
    cp   32
    jr   nz, key_slot
copied:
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

; Called once from BASIC USR after all LOAD ""CODE blocks finish, before CRT startup,
; to stage assets and overlays from OuijaStg (__BSS_head) into SRAM regions 4..7.
; Preserves IX, IY, and HL' for ZX Spectrum BASIC.
_memory_stage:
    push ix
    push iy
    exx
    push hl
    exx
    call _net_cartridge
    ld   a, l
    or   a
    jr   z, stage_done
    ld   b, 4
    ld   ix, __BSS_head
    ld   de, __BSS_head + 8
    ld   hl, _memory_pages + STAGE_BASE
stage_loop:
    push bc
    ld   a, b
    cp   4
    ld   a, 1
    jr   z, stage_mode
    ld   a, 5
stage_mode:
    ld   (_memory_writes), a
    ld   c, (ix + 0)
    inc  ix
    ld   b, (ix + 0)
    inc  ix
    ld   (_memory_length), bc
    ld   (_memory_buffer), de
    ex   de, hl
    add  hl, bc
    ex   de, hl
    ld   a, (hl)
    or   a
    jr   nz, stage_next
    push hl
    push de
    call _memory_reserve
    pop  de
    pop  hl
    or   a
    jr   z, stage_pop_done
    ld   (hl), a
    ld   (_memory_page), a
    push hl
    push de
    ld   hl, 0
    ld   (_memory_offset), hl
    call _memory_copy
    pop  de
    pop  hl
stage_next:
    inc  hl
    pop  bc
    djnz stage_loop
stage_done:
    exx
    pop  hl
    exx
    pop  iy
    pop  ix
    ret
stage_pop_done:
    pop  bc
    jr   stage_done

; Overlay dispatcher called from 8-byte stubs: call _overlay_enter / defb ovl_id, fn_offset.
; Swaps caller HL and descriptor on stack cleanly without clobbering any register or stack arg.
_overlay_enter:
    ex   (sp), hl                 ; stack: [saved_HL, caller_RET, args...]; HL = &desc
    push af
    push bc
    push de
    ld   a, (hl)                  ; A = ovl_id (0..2)
    inc  hl
    ld   e, (hl)                  ; E = jump table offset (fn_idx * 3)
    ld   hl, _overlay_current
    cp   (hl)
    jr   z, ovl_ready
    push af
    push de
    ld   c, a
    ld   b, 0
    ld   hl, _memory_pages + OVL_FIRST
    add  hl, bc
    ld   a, (hl)
    or   a
    jr   z, ovl_pop_skip
    ld   (_memory_page), a
    xor  a
    ld   (_memory_writes), a
    ld   hl, 0
    ld   (_memory_offset), hl
    ld   hl, _overlay_slot
    ld   (_memory_buffer), hl
    ld   hl, OVL_SLOT_BYTES
    ld   (_memory_length), hl
    call _memory_copy
    pop  de
    pop  af
    ld   (_overlay_current), a
    jr   ovl_ready
ovl_pop_skip:
    pop  de
    pop  af
ovl_ready:
    ld   d, 0
    ld   hl, _overlay_slot
    add  hl, de                   ; HL = &_overlay_slot[fn_offset]
    pop  de
    pop  bc
    pop  af
    ex   (sp), hl                 ; stack: [target_jp, caller_RET, args...]; HL = saved_HL
    ret
