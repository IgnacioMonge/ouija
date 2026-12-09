/* Read-only facts the renderer draws from the running session. GPL-2.0-only. */
#ifndef OUIJA_VIEW_H
#define OUIJA_VIEW_H
#include "contact_profile.h"
#include "conversation_state.h"
#include "history_row.h"

/* Session facts owned by the application. selected is the cursor row and open the chat
   ENTER opened (VIEW_LOBBY for none). saved_list: 0 closed, 1 friends, 2 blocked, 3 help,
   4 about; saved_index is its physical entry. */
enum {
    PANEL_CHAT = 0, PANEL_FRIENDS = 1, PANEL_BLOCKED = 2,
    PANEL_HELP = 3, PANEL_ABOUT = 4, PANEL_SETTINGS = 5, PANEL_SOUNDS = 6
};
typedef struct {
    uint8_t connected, selected, open, saved_list, saved_index;
    uint8_t clock_valid, clock_hour, clock_minute, clock_second;
    uint8_t lobby_phase;
    uint8_t roster_focus; /* Nonzero while choosing a row or waiting for the selected chat request. */
    int8_t cfg_tz;
    uint8_t cfg_theme, cfg_startup, cfg_filter, cfg_dirty;
    uint8_t cfg_hide_logo;
    uint8_t cfg_name_edit; /* Zero outside the name editor; otherwise the editable length plus one. */
} AppView;

const AppView *view_app(void);
const char *view_name_edit(void);
/* VIEW_APP reads the facts. On the cartridge their address is a link-time constant, so the
   renderer loads each field directly instead of through a pointer. */
#ifdef OUIJA_HOST
#define VIEW_APP (view_app())
#else
extern const AppView view_facts;
#define VIEW_APP (&view_facts)
#endif
#ifdef OUIJA_HOST
AppView *app_test_session(void); /* host tests only: set the cursor or connection directly */
#endif
/* Borrowed until the next view_peer of another slot. */
const ContactProfile *view_peer(uint8_t slot) __z88dk_fastcall;
/* view_peer without the name: cheap, for rows whose name is already on screen. */
const ContactProfile *view_status(uint8_t slot) __z88dk_fastcall;
/* Changes whenever a row's name may have changed. */
uint8_t view_names(void);
const char *view_peer_label(uint8_t slot) __z88dk_fastcall;
/* A byte that changes whenever the slot's view_status would; 0 for an unknown slot. */
uint8_t view_bits(uint8_t slot) __z88dk_fastcall;
/* The row asks for a chat: its marker blinks. */
uint8_t view_asking(uint8_t slot) __z88dk_fastcall;
uint8_t view_count(void);   /* online rows, listed or not */
/* The next listed row in display order (255 starts); MAX_CONTACTS after the last. */
uint8_t view_next(uint8_t slot) __z88dk_fastcall;
/* Visual rows include LOBBY_* headings. rank is 255 for an unlisted contact; at returns
   a contact, a heading, or VIEW_LOBBY past the end. Headings are never selectable slots. */
uint8_t view_listed(void);
uint8_t view_order(void); /* changes whenever the order is rebuilt */
uint8_t view_rank(uint8_t slot) __z88dk_fastcall;
uint8_t view_at(uint8_t rank) __z88dk_fastcall;
uint8_t view_local_state(void);
const ConversationState *view_chat(uint8_t slot) __z88dk_fastcall;
/* The chat's draft, draft_len characters; borrowed until another chat's draft is read. */
const char *view_draft(uint8_t slot) __z88dk_fastcall;
/* Display index as conversation_line counts it: 0 the oldest kept row. */
const char *view_history(uint8_t slot, uint8_t row) __z88dk_callee;
const char *view_saved_name(const char *serial) __z88dk_fastcall;
const char *view_saved_entry(uint8_t list, uint8_t index) __z88dk_callee;
uint8_t view_saved_ready(uint8_t list) __z88dk_fastcall;
uint8_t view_sound_mask(void);
const char *view_service(void);
const char *view_name(void);
/* A catalogue reference's text (messages.h), borrowed until the next one; other text as is. */
const char *view_text(const char *text) __z88dk_fastcall;
/* Expands the empty v40 frame into the display file. */
void view_frame(void);
/* Expands theme 1..4's attribute plane (rows 0..22) over the display; the pixels stay. */
void view_theme(uint8_t theme) __z88dk_fastcall;
/* Restore the six root labels. Optionally copy the reference's 32 attributes into attrs. */
void view_menu(uint8_t *attrs) __z88dk_fastcall;
#endif
