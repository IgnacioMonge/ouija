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
SECTION rodata_user
fixture_frame:
    BINARY "v40-frame.zx0"
