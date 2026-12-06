; Subtle 1-bit beeper cues on port $FE; preserves live border, IX, IY and interrupt state.
; GPL-2.0-only.
SECTION code_user
PUBLIC _sound_beep
EXTERN asm_z80_push_di, asm_z80_pop_ei, _GLOBAL_ZX_PORT_FE

_sound_beep:
    ld   a, l
    cp   5
    ret  nc
    ld   e, a
    call asm_z80_push_di
    ld   d, 0
    ld   hl, sound_table
    add  hl, de
    add  hl, de
    ld   a, (hl)
    inc  hl
    ld   h, (hl)
    ld   l, a                     ; HL -> sequence of (delay, half_cycles), 0 ends
    ld   a, (_GLOBAL_ZX_PORT_FE)
    and  7
    ld   c, a                     ; C = live border bits with EAR/MIC low

sound_step:
    ld   a, (hl)                  ; 0 ends, 255 pauses, 1..254 tone delay
    or   a
    jr   z, sound_done
    inc  hl
    ld   e, (hl)                  ; E = half_cycles or pause ticks
    inc  hl
    cp   255
    jr   z, sound_pause

    ld   d, a
    ld   a, c
sound_wave:
    xor  $10                      ; toggle speaker bit 4 while preserving border bits 0..2
    out  ($FE), a
    ld   b, d
sound_wait:
    inc  hl
    dec  hl
    djnz sound_wait
    dec  e
    jr   nz, sound_wave
    jr   sound_step

sound_pause:
    ld   a, c
    out  ($FE), a
sound_gap_outer:
    ld   b, 0
sound_gap_inner:
    inc  hl
    dec  hl
    djnz sound_gap_inner
    dec  e
    jr   nz, sound_gap_outer
    jr   sound_step

sound_done:
    ld   a, c
    out  ($FE), a
    call asm_z80_pop_ei
    ret

SECTION rodata_user
sound_table:
    defw seq_connect, seq_disconnect, seq_request, seq_favorite, seq_message
seq_connect:
    defb 132, 40, 87, 72, 0
seq_disconnect:
    defb 176, 30, 235, 36, 0
seq_request:
    defb 78, 52, 255, 14, 51, 96, 0
seq_favorite:
    defb 104, 34, 69, 64, 0
seq_message:
    defb 117, 26, 0
