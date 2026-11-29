; Fixed cartridge/demo bindings. Both names have the same C ABI; no trampoline.
; GPL-2.0-only.
SECTION code_user
EXTERN _ui_notify, _ui_chat_room, _ui_chat_row
EXTERN _net_send_message, _net_cancel_send, _conversation_reset_receive, _conversation_receipt
EXTERN _contact_at, _conversation_state, _saved_ready, _saved_entry, _saved_is_blocked
PUBLIC _app_notice, _conversation_room, _conversation_row, _conversation_transmit, _conversation_cancel
PUBLIC _app_reset_receive, _app_receipt, _view_peer, _view_chat, _view_saved_ready, _view_saved_entry
PUBLIC _peer_blocked_serial
defc _app_notice = _ui_notify
defc _conversation_room = _ui_chat_room
defc _conversation_row = _ui_chat_row
defc _conversation_transmit = _net_send_message
defc _conversation_cancel = _net_cancel_send
defc _app_reset_receive = _conversation_reset_receive
defc _app_receipt = _conversation_receipt
; Contact.peer is the first member, at the address returned by contact_at.
defc _view_peer = _contact_at
defc _view_chat = _conversation_state
defc _view_saved_ready = _saved_ready
defc _view_saved_entry = _saved_entry
defc _peer_blocked_serial = _saved_is_blocked
