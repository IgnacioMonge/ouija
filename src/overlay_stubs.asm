; Resident stubs for overlaid modules (OVL_MATCH, OVL_SAVED, OVL_PANELS).
; Every stub is padded to 8 bytes so host test patches never overlap adjacent stubs.
SECTION code_user
EXTERN _overlay_enter

; The saved overlay calls these SDK functions and has neither the room nor the BSS for them:
; the aliases keep them linked in the resident, where its link finds them.
EXTERN _spxf_select_slot, _spxf_open, _spxf_read, _spxf_close
defc overlay_keeps_select_slot = _spxf_select_slot
defc overlay_keeps_open = _spxf_open
defc overlay_keeps_read = _spxf_read
defc overlay_keeps_close = _spxf_close

PUBLIC _match_api_start, _match_api_request_buffer, _match_api_poll
PUBLIC _match_api_reply, _match_api_close
_match_api_start:
    call _overlay_enter
    defb 0, 0
    defs 3
_match_api_request_buffer:
    call _overlay_enter
    defb 0, 3
    defs 3
_match_api_poll:
    call _overlay_enter
    defb 0, 6
    defs 3
_match_api_reply:
    call _overlay_enter
    defb 0, 9
    defs 3
_match_api_close:
    call _overlay_enter
    defb 0, 12
    defs 3

PUBLIC _saved_load_all, _saved_remove, _saved_set_favorite, _saved_set_blocked
PUBLIC _saved_load_config, _saved_save_config, _saved_load_name, _saved_store_name
_saved_load_all:
    call _overlay_enter
    defb 1, 0
    defs 3
_saved_remove:
    call _overlay_enter
    defb 1, 3
    defs 3
_saved_set_favorite:
    call _overlay_enter
    defb 1, 6
    defs 3
_saved_set_blocked:
    call _overlay_enter
    defb 1, 9
    defs 3
_saved_load_config:
    call _overlay_enter
    defb 1, 12
    defs 3
_saved_save_config:
    call _overlay_enter
    defb 1, 15
    defs 3

_saved_load_name:
    call _overlay_enter
    defb 1, 18
    defs 3
_saved_store_name:
    call _overlay_enter
    defb 1, 21
    defs 3

PUBLIC _saved_friend_name, _saved_store_friend
_saved_friend_name:
    call _overlay_enter
    defb 1, 24
    defs 3
_saved_store_friend:
    call _overlay_enter
    defb 1, 27
    defs 3

PUBLIC _ui_draw_panel
_ui_draw_panel:
    call _overlay_enter
    defb 2, 0
    defs 3

PUBLIC _ui_draw_name
_ui_draw_name:
    call _overlay_enter
    defb 2, 3
    defs 3

; Keep overlay SDK/runtime primitives linked in the resident image.
SECTION rodata_user
EXTERN _spxtls_connect, _spxn_send_all, _spxn_poll, _spxn_recv, _spxn_close, _spxf_close
EXTERN _spxn_rom_error, _spxn_rom_error_clear
EXTERN ____sdcc_4_ldi_nosave_bc, ____sdcc_4_push_hlix
ovl_sdk_anchors:
    defw _spxtls_connect, _spxn_send_all, _spxn_poll, _spxn_recv, _spxn_close, _spxf_close
    defw _spxn_rom_error, _spxn_rom_error_clear
    defw ____sdcc_4_ldi_nosave_bc, ____sdcc_4_push_hlix
