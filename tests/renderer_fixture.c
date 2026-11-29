/* Read-only renderer facts and menu intent sinks; no live application or storage. */
#include "view.h"
#include "ui.h"

static const ContactProfile profiles[] = {
    {1, "ALICE", 1, 0, 0}, {2, "BOB", 1, 1, 1},
    {3, "CAROL", 1, 2, 0}, {4, "DAVE", 0, 0, 0}
};
static const ContactProfile empty_peer = {0};
static const ConversationState chat = {0, "DRAFT", 5, 2, 0, 0};
static const ConversationState empty_chat = {0};
static const char * const history[] = {"> HELLO FROM ALICE", "> SECOND MESSAGE"};
uint8_t connected, local_state, selected, view, clock_valid, clock_hour, clock_minute, clock_second;
uint8_t draft_cursor[MAX_CONTACTS], dirty_row, trust[MAX_CONTACTS], favorites_only, saved_list, saved_index;
char dirty_mark;
uint8_t fixture_populated, fixture_menu_intent, fixture_pumps;

const ContactProfile *view_peer(uint8_t slot) __z88dk_fastcall
{ return fixture_populated && slot < 4 ? profiles + slot : &empty_peer; }
const ConversationState *view_chat(uint8_t slot) __z88dk_fastcall
{ return fixture_populated && !slot ? &chat : &empty_chat; }
uint8_t contact_listed(uint8_t slot) __z88dk_fastcall
{ return view_peer(slot)->id && (!favorites_only || view_peer(slot)->favorite); }
const char *view_history(uint8_t slot, uint8_t row) __z88dk_callee
{ return fixture_populated && !slot && row < 2 ? history[row] : 0; }
const char *view_saved_name(const char *serial) __z88dk_fastcall { (void)serial; return 0; }
const char *view_saved_entry(uint8_t list, uint8_t index) __z88dk_callee
{ (void)list; (void)index; return 0; }
uint8_t view_saved_ready(uint8_t list) __z88dk_fastcall { (void)list; return 1; }

/* Existing menu ABI emits intents; this fixture records them without application code. */
void app_pump(void) { ++fixture_pumps; }
#define INTENT(name, value) void app_menu_##name(void) { fixture_menu_intent = value; }
INTENT(state_online, 1) INTENT(state_away, 2) INTENT(state_busy, 3)
INTENT(favorite, 4) INTENT(block, 5) INTENT(forget, 6) INTENT(clear, 7) INTENT(filter, 8)
INTENT(theme1, 9) INTENT(theme2, 10) INTENT(theme3, 11) INTENT(theme4, 12)
INTENT(config, 13) INTENT(help, 14) INTENT(about, 15)

void fixture_setup(uint8_t populated) __z88dk_fastcall
{
    fixture_populated = populated; connected = clock_valid = populated;
    selected = view = populated ? 0 : VIEW_LOBBY;
    local_state = favorites_only = saved_list = 0; dirty_row = saved_index = VIEW_LOBBY;
    clock_hour = 14; clock_minute = 23; clock_second = 9;
    trust[0] = populated ? TRUST_ACCEPTED : TRUST_NONE; draft_cursor[0] = populated ? 5 : 0;
    fixture_menu_intent = fixture_pumps = 0;
    ui_init(); ui_render(UI_ALL);
}
int main(void) { return 0; }
