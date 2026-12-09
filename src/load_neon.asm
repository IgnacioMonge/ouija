; First CODE block, called from BASIC and then overwritten by the resident.
; The ROM still owns IM 1 and the cartridge's tape traps throughout.
    di
    push ix
    push iy
    exx
    push hl                     ; BASIC calculator
    exx
    call boot_preference
    exx
    pop hl
    exx
    pop iy
    pop ix
    ei
    or a
    jp nz,done
    ld hl,logo_pixels
    ld de,$4868                 ; row 11, column 8
scan:
    ld b,3
row:
    push bc
    ld bc,16
    ldir
    pop bc
    ld a,e
    add a,16
    ld e,a
    djnz row
    ld e,$68
    inc d
    ld a,d
    cp $50
    jr nz,scan

    ld hl,pulses
    ei
pulse:
    ld a,(hl)                   ; mask for the logo's original attributes
    or a
    jp m,lit
    ld c,a
    inc hl
    ld b,(hl)                   ; hold in 50 Hz frames
    inc hl
    push hl
    push bc
    call paint_inks
    pop bc
    pop hl
wait_frame:
    halt
    djnz wait_frame
    jr pulse

paint_inks:
    ld hl,logo_inks
    ld de,$5968
    ld b,3
band:
    push bc
    ld b,16
cell:
    ld a,(hl)
    and c
    ld (de),a
    inc hl
    inc de
    djnz cell
    ld a,e
    add a,16
    ld e,a
    pop bc
    djnz band
    ret
lit:
    ld hl,caption
    ld de,$4aa8                 ; banner row 2, scan 2, relative to the centred logo
    ld b,4
caption_row:
    push bc
    ld b,8                      ; only IS ANYONE THERE? on the splash
caption_byte:
    ld a,(de)
    xor (hl)                    ; same glyph mask and placement as the banner
    ld (de),a
    inc hl
    inc de
    djnz caption_byte
    ld e,$a8
    inc d
    pop bc
    djnz caption_row
    ld c,7
    call paint_inks
    halt
    halt
    ld c,$47
    call paint_inks
done:
    ld bc,stage_entry           ; BASIC receives the staging address for this build
    ret

; Read the slot-0 preference before touching the screen, including when the tape
; is open on another slot. SpectraNext SDK CTRLREG detect contract (MIT, bundled).
boot_preference:
    ld bc,$033b
    in a,(c)
    ld d,a
    and 8
    out (c),a
    in a,(c)
    ld e,a
    ld a,$80                    ; disarm the tape trap during paged VFS calls
    out (c),a
    in a,(c)
    cpl
    and e
    bit 7,a                     ; only Spectranext reads back 1 then 0
    jr nz,with_cart
    out (c),d                   ; absent or classic Spectranet
    xor a
    ret
with_cart:
    ld a,d
    and 8
    or $80                      ; keep the cart out, restore only the original tape trap
    push af
    call memory_release         ; memory_release.asm: the pages an earlier load left
    call read_config
    ld e,a
    pop af
    ld bc,$033b
    out (c),a
    ld a,e
    ret

read_config:
    ld hl,config_path
    ld de,1                     ; OPEN, read only
    ld bc,0
    ld ix,$3eb1
    call $3ffd
    jp c,show_logo
    ld (config_fd),a
    xor a
    ld (config_size),a
more_config:
    ld a,(config_size)
    ld e,a
    ld d,0
    ld hl,config_data
    add hl,de
    ld a,9
    sub e
    ld c,a
    ld b,0
    ex de,hl
    ld a,(config_fd)
    ld hl,$3ec9                 ; READ, including a check for trailing bytes
    call $3ffa
    jr nc,read_ok
    cp $21                      ; XFS EOF
    jr z,close_config
bad_read:
    xor a
    ld (config_size),a
    jr close_config
read_ok:
    ld a,b
    or a
    jr nz,bad_read
    ld a,c
    or a
    jr z,close_config
    cp 9
    jr nc,bad_read
    ld hl,config_size
    add a,(hl)
    cp 9
    jr nc,bad_read
    ld (hl),a
    jr more_config
close_config:
    ld a,(config_fd)
    ld hl,$3ed2                 ; VCLOSE only our file, leaving the TAP open
    call $3ffa
    jr c,show_logo
    ld a,(config_size)
    cp 8
    jr nz,show_logo
    ld hl,(config_data)
    ld de,$5a4f                 ; OZ
    or a
    sbc hl,de
    jr nz,show_logo
    ld hl,(config_data+2)
    ld de,$3243                 ; C2
    or a
    sbc hl,de
    jr nz,show_logo
    ld hl,config_data
    ld b,8
    xor a
check_xor:
    xor (hl)
    inc hl
    djnz check_xor
    jr nz,show_logo
    ld a,(config_data+5)        ; signed UTC hours -12..14, as in saved_load_config
    add a,12
    cp 27
    jr nc,show_logo
    ld a,(config_data+6)
    and $e0                     ; skip only for a valid flags byte with bit 5 set
    cp $20
    jr nz,show_logo
    ld a,1
    ret
show_logo:
    xor a
    ret
config_path: defm "0:/OUIJAZX.CFG",0
config_fd:   defb 0
config_size: defb 0
config_data: defs 9
pulses:
    defb 7,3, $47,3, 0,3, 7,2, $47,6, 0,4, $ff
caption:
    BINARY "neon-caption.bin"
logo_pixels:
    BINARY "neon-pixels.bin"
logo_inks:
    BINARY "neon-inks.bin"
