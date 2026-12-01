; The renderer fixture's AppView behind view.h's const alias, as resident_ports.asm binds app.c.
SECTION code_user
EXTERN _fixture_view
PUBLIC _view_facts
defc _view_facts = _fixture_view

; The cartridge expands the frame from its SRAM cold page; the fixture keeps it resident.
PUBLIC _view_frame
EXTERN asm_dzx0_standard
_view_frame:
    ld hl, fixture_frame
    ld de, $4000
    jp asm_dzx0_standard
PUBLIC _view_menu
_view_menu:
    push hl
    ld hl, fixture_menu
    ld de, $52e1
    ld a, 4
fixture_menu_scan:
    ld bc, 30
    ldir
    ld e, $e1
    inc d
    dec a
    jr nz, fixture_menu_scan
    pop bc
    ld a, c
    or a
    ret z
    ld de, $5ae0
    ld bc, 32
    ldir
    ret
PUBLIC _view_theme
_view_theme:
    dec l                   ; theme 1..4
    ld h, 0
    add hl, hl
    ld de, fixture_themes
    add hl, de
    ld e, (hl)
    inc hl
    ld d, (hl)
    ex de, hl
    ld de, $5800
    jp asm_dzx0_standard
SECTION rodata_user
fixture_frame:
    BINARY "v40-frame.zx0"
fixture_menu:
    BINARY "v40-menu.bin"
fixture_themes:
    defw fixture_theme1, fixture_theme2, fixture_theme3, fixture_theme4
fixture_theme1:
    BINARY "v40-attrs-1.zx0"
fixture_theme2:
    BINARY "v40-attrs-2.zx0"
fixture_theme3:
    BINARY "v40-attrs-3.zx0"
fixture_theme4:
    BINARY "v40-attrs-4.zx0"
