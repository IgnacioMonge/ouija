/* Read-only renderer facts and menu intent sinks; no live application or storage. */
#include "view.h"
#include "ui.h"
#include "ui_internal.h"
#include "messages.h"

static const ContactProfile profiles[] = {
    {1, "ALICE", 1, 0, 0, TRUST_ACCEPTED}, {2, "BOB", 1, 1, 1, TRUST_NONE},
    {3, "CAROL", 1, 2, 0, TRUST_NONE}, {4, "DAVE", 0, 0, 0, TRUST_NONE},
    {5, "EVE", 0, 0, 0, TRUST_BLOCKED}
};
static const ContactProfile empty_peer = {0};
static const ConversationState chat = {0, 5, 5, 2, 0, 0};
static const ConversationState empty_chat = {0};
static const char * const history[] = {"> HELLO FROM ALICE", "> SECOND MESSAGE"};
AppView fixture_view;
uint8_t fixture_local_state, fixture_populated, fixture_menu_intent;

const AppView *view_app(void) { return &fixture_view; }
uint8_t view_local_state(void) { return fixture_local_state; }
const ContactProfile *view_peer(uint8_t slot) __z88dk_fastcall
{ return fixture_populated && slot < 5 ? profiles + slot : &empty_peer; }
const ContactProfile *view_status(uint8_t slot) __z88dk_fastcall { return view_peer(slot); }
const char *view_peer_label(uint8_t slot) __z88dk_fastcall { return view_peer(slot)->name; }
uint8_t view_names(void) { return fixture_populated; }
/* The fixture's profiles can change under the renderer: no byte stands for them, so rows always redraw. */
static uint8_t fixture_bits;
uint8_t view_bits(uint8_t slot) __z88dk_fastcall { (void)slot; return ++fixture_bits | 1; }
uint8_t view_asking(uint8_t slot) __z88dk_fastcall { return view_peer(slot)->trust == TRUST_REQUEST; }
const ConversationState *view_chat(uint8_t slot) __z88dk_fastcall
{ return fixture_populated && !slot ? &chat : &empty_chat; }
const char *view_draft(uint8_t slot) __z88dk_fastcall { return fixture_populated && !slot ? "DRAFT" : ""; }
uint8_t view_count(void) { return fixture_populated ? 3 : 0; } /* the online ones */
const char *view_text(const char *text) __z88dk_fastcall
{
#define FIXTURE_TEXT(name, value) value,
    static const char *const catalog[] = { OUIJA_MESSAGES(FIXTURE_TEXT) };
#undef FIXTURE_TEXT
    uintptr_t ref = (uintptr_t)text;
    return ref && ref <= MESSAGE_COUNT ? catalog[ref - 1] : text;
}
uint8_t view_next(uint8_t slot) __z88dk_fastcall
{
    if (!fixture_populated) return MAX_CONTACTS;
    if (slot >= MAX_CONTACTS) return 0;
    return slot < 4 ? slot + 1 : MAX_CONTACTS;
}
static const uint8_t visual[] = {(uint8_t)LOBBY_CONNECTED, 0, (uint8_t)LOBBY_FAVORITES, 1, (uint8_t)LOBBY_PUBLIC, 2, 3,
                                 (uint8_t)LOBBY_BLOCKED, 4};
uint8_t view_listed(void) { return fixture_populated ? sizeof visual : 0; }
/* The fixture's order can change under the renderer: every read is a new order. */
static uint8_t fixture_order;
uint8_t view_order(void) { return ++fixture_order; }
uint8_t view_rank(uint8_t slot) __z88dk_fastcall
{
    uint8_t i;
    for (i = 0; i < view_listed(); ++i) if (visual[i] == slot) return i;
    return 255;
}
uint8_t view_at(uint8_t rank) __z88dk_fastcall
{ return rank < view_listed() ? visual[rank] : VIEW_LOBBY; }
const char *view_history(uint8_t slot, uint8_t row) __z88dk_callee
{ return fixture_populated && !slot && row < 2 ? history[row] : 0; }
const char *view_saved_name(const char *serial) __z88dk_fastcall { (void)serial; return 0; }
const char *view_saved_entry(uint8_t list, uint8_t index) __z88dk_callee
{ (void)list; (void)index; return 0; }
uint8_t view_saved_ready(uint8_t list) __z88dk_fastcall { (void)list; return 1; }
uint8_t view_sound_mask(void) { return 0x1F; }
const char *view_service(void) { return "ouijazx.dev"; }
const char *view_name(void) { return "Fixture"; }
const char *view_name_edit(void) { return "Fixture_"; }

/* Existing menu ABI emits intents; this fixture records them without application code.
   A label roll advances one phase per frame, so the fixture supplies the frames. */
uint8_t fixture_menu_key(uint8_t key) __z88dk_fastcall
{
    uint8_t action, frame;
    if (key == 7) ui_menu_toggle(1);
    action = ui_menu_key(key);
    for (frame = 0; frame < 8; ++frame) taboption_tick();
    if (action != UI_MENU_NONE && action != UI_MENU_CONSUMED) fixture_menu_intent = action;
    return action;
}

void fixture_setup(uint8_t populated) __z88dk_fastcall
{
    fixture_populated = populated;
    fixture_view.connected = fixture_view.clock_valid = populated;
    fixture_view.selected = fixture_view.open = populated ? 0 : VIEW_LOBBY;
    fixture_local_state = fixture_view.saved_list = fixture_view.lobby_phase = 0; fixture_view.saved_index = VIEW_LOBBY;
    fixture_view.clock_hour = 14; fixture_view.clock_minute = 23; fixture_view.clock_second = 9;
    fixture_menu_intent = 0;
    ui_init(); ui_render(UI_ALL);
}
int main(void) { return 0; }
