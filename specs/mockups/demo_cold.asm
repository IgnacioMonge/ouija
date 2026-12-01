; The demo runs without the cartridge: its frame stays resident instead of in the cold page.
; memory_unpack(offset, target) is callee; the demo's only caller expands the frame to $4000.
; GPL-2.0-only.
SECTION code_user
PUBLIC _memory_unpack
EXTERN asm_dzx0_standard
_memory_unpack:
    pop hl                  ; return
    pop de                  ; offset: the demo has one cold item
    pop de                  ; target
    push hl
    ld hl, demo_frame
    jp asm_dzx0_standard
SECTION rodata_user
demo_frame:
    BINARY "v40-frame.zx0"
