/* State the renderer reads from the running session. GPL-2.0-only. */
#ifndef OUIJA_VIEW_H
#define OUIJA_VIEW_H
#include "contact_profile.h"
#include "conversation_state.h"

const ContactProfile *view_peer(uint8_t slot) __z88dk_fastcall;
const ConversationState *view_chat(uint8_t slot) __z88dk_fastcall;
const char *view_saved_name(const char *serial) __z88dk_fastcall;
const char *view_history(uint8_t slot, uint8_t row) __z88dk_callee;
const char *view_saved_entry(uint8_t list, uint8_t index) __z88dk_callee;
uint8_t view_saved_ready(uint8_t list) __z88dk_fastcall;
extern uint8_t connected, local_state, selected, view;
extern uint8_t clock_valid, clock_hour, clock_minute, clock_second;
extern uint8_t draft_cursor[MAX_CONTACTS], dirty_row;
extern uint8_t input_from, input_to;
/* The cursor (selected) only points at a row; ENTER activates it. view is the open chat. */
extern uint8_t trust[MAX_CONTACTS];
extern char dirty_mark;
/* USERS > FAVS: the lobby lists only favourites while set. */
extern uint8_t favorites_only;
/* CONFIG manages persistent entries without consuming live contact slots. */
extern uint8_t saved_list, saved_index; /* 0 closed, 1 friends, 2 blocked; physical list index */
uint8_t contact_listed(uint8_t slot) __z88dk_fastcall;
#endif
