; Fixed cartridge/demo bindings. Both names have the same C ABI; no trampoline.
; GPL-2.0-only.
SECTION code_user
EXTERN _ui_notify, _ui_chat_room, _ui_chat_row
EXTERN _net_send_message, _net_cancel_send, _conversation_receipt
EXTERN _contacts_profile, _contacts_status, _contacts_names, _contacts_bits, _contacts_asking, _contact_total, _contact_order, _contact_rank, _contact_at, _contact_next, _contacts_local, _contacts_online
EXTERN _conversation_state, _conversation_draft, _conversation_line, _saved_ready, _saved_entry, _saved_is_blocked
EXTERN _history_read, _history_write, _app_facts, _memory_text, _sound_mask, _net_service, _net_name
PUBLIC _app_notice, _conversation_room, _conversation_row, _conversation_transmit, _conversation_cancel
PUBLIC _conversation_history_read, _conversation_history_write
PUBLIC _app_receipt, _view_peer, _view_next, _view_local_state, _view_chat
PUBLIC _view_history, _view_saved_ready, _view_saved_entry, _peer_local_state, _view_facts
PUBLIC _peer_blocked, _view_count, _view_draft, _view_text, _view_status, _view_names, _view_bits, _view_asking, _view_listed, _view_order, _view_rank, _view_at, _view_sound_mask, _view_service, _view_name
defc _app_notice = _ui_notify
defc _conversation_room = _ui_chat_room
defc _conversation_row = _ui_chat_row
defc _conversation_history_read = _history_read
defc _conversation_history_write = _history_write
defc _conversation_transmit = _net_send_message
defc _conversation_cancel = _net_cancel_send
defc _app_receipt = _conversation_receipt
defc _view_peer = _contacts_profile
defc _view_status = _contacts_status
defc _view_names = _contacts_names
defc _view_bits = _contacts_bits
defc _view_asking = _contacts_asking
defc _view_listed = _contact_total
defc _view_order = _contact_order
defc _view_rank = _contact_rank
defc _view_at = _contact_at
defc _view_count = _contacts_online
defc _view_draft = _conversation_draft
defc _view_text = _memory_text
defc _view_next = _contact_next
defc _view_local_state = _contacts_local
defc _peer_local_state = _contacts_local
defc _peer_blocked = _saved_is_blocked
defc _view_chat = _conversation_state
defc _view_history = _conversation_line
defc _view_saved_ready = _saved_ready
defc _view_saved_entry = _saved_entry
defc _view_sound_mask = _sound_mask
defc _view_service = _net_service
defc _view_name = _net_name
; Data: the const AppView view.h names, bound to the facts app.c alone writes.
defc _view_facts = _app_facts
