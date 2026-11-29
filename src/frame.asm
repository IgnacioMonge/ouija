; 48K 50 Hz frame timing shared by display and cartridge send paths. GPL-2.0-only.
SECTION code_user
PUBLIC _frame_wait, frame_wait_plain, _rom_frames, _rom_frames16
defc _rom_frames = 0x5C78  ; FRAMES: ROM ISR counts each frame_wait
defc _rom_frames16 = 0x5C78
defc _frame_wait = frame_wait_plain
frame_wait_plain:
    push iy
    ld iy, 0x5C3A          ; ROM ISR expects IY = system variables
    ei
    halt                   ; wait for next frame interrupt (exact 50 Hz)
    di
    pop iy                 ; restore IY for SDCC
    ret
