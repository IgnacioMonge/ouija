; The demo runs without the cartridge: UI assets stay resident instead of in the cold page.
; demo_memory.c maps the cartridge's logical offsets to this frame/theme/menu layout.
; GPL-2.0-only.
SECTION code_user
PUBLIC _demo_unpack, _demo_cold
EXTERN asm_dzx0_standard
_demo_unpack:
    pop bc                  ; return
    pop hl                  ; compressed source
    pop de                  ; target
    push bc
    jp asm_dzx0_standard
SECTION rodata_user
_demo_cold:
    BINARY "v40-frame.zx0"
    DEFS 640 - ASMPC + _demo_cold
demo_theme1:
    BINARY "v40-attrs-1.zx0"
    DEFS 96 - ASMPC + demo_theme1
demo_theme2:
    BINARY "v40-attrs-2.zx0"
    DEFS 96 - ASMPC + demo_theme2
demo_theme3:
    BINARY "v40-attrs-3.zx0"
    DEFS 96 - ASMPC + demo_theme3
demo_theme4:
    BINARY "v40-attrs-4.zx0"
    DEFS 96 - ASMPC + demo_theme4
    BINARY "v40-menu.bin"
