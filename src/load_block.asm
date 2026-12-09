; Position-independent USR routine in a BASIC REM. LD-BYTES normally writes white
; to the ULA before the cartridge trap at $0562. Enter just after that OUT.
MACRO read_tape
    inc d
    ex af,af'
    dec d
    di
    ld a,$0f
    call $055e                  ; ROM pushes SA/LD-RET and reaches the normal tape entry
ENDM
defc descriptor = $fe00         ; unused until CRT takes its stack; above every loaded block
    jr read_block               ; USR l reads one CODE block
; USR (l+2) copies OuijaStg to SRAM before OuijaCold reuses its RAM.
    ld bc,$033b
    in a,(c)
    and 8                       ; keep the tape trap as selected by BASIC
    or $80                      ; page the cart out on return
    push bc
    push af
    call stage_entry
    pop hl                      ; H = saved control, carry = Spectranext detected
    pop bc
    ret nc                      ; on a miss the SDK already restored the port
    out (c),h
    ret
read_block:
    push ix
header:
    ld ix,descriptor
    ld de,17
    xor a                       ; header flag
    scf
    read_tape
    jr nc,failed
    ld de,(descriptor+11)
    ld a,(descriptor)
    cp 3
    jr z,code
    or a                        ; DEV starts with the TAP's BASIC header still unread
    jr nz,failed
    or d                        ; discard only our small BASIC loader
    jr nz,failed
    ld hl,$6000
    jr data
code:
    ld hl,(descriptor+13)
data:
    push af
    push hl
    pop ix
    ld a,$ff                    ; data flag
    scf
    read_tape
    pop hl                      ; H = header type, carry = ROM result
    jr nc,failed
    ld a,h
    or a
    jr z,header
    pop ix
    ld bc,0
    ret
failed:
    rst $08
    defb $1a                    ; ROM report R, tape loading error
