/* Offline fixture for exercising the cartridge roster on a 48K Spectrum. GPL-2.0-only. */
#include "app.h"
#include "view.h"
#include "session_events.h"
#include "net.h"
#include "contacts.h"
#include "conversation.h"
#include "saved.h"
#include "history.h"
#include "ui.h"
#include "frame.h"
#include <intrinsic.h>
#include <string.h>

static const struct { const char *name; uint8_t state, favorite; } roster[] = {
    {"Felissa", 0, 0}, {"Ada", 1, 1},  {"Bruno", 2, 0}, {"Iris", 0, 0},
    {"Nico", 3, 0},    {"Vega", 2, 1}, {"Leo", 0, 0},   {"Mara", 1, 0},
    {"Pixel", 3, 0},   {"Nora", 0, 1}, {"Teo", 3, 0},   {"Luna", 1, 0},
    {"Sol", 0, 0},     {"Alex", 1, 0}, {"Noa", 2, 0},   {"Max", 0, 1}
};
/* The sample chat is read-only. Rows use the client's normal history format. */
static const char *const conversation[] = {
    "+ Hi there!", "> Hi! Loud and clear.", "+ Got your tape ready?",
    "> I found it in the blue box with", "i the handwritten label. Side A has the",
    "i game we used to play after school.",
    "+ I remember the bird on the stairs.", "o We spent all afternoon in the first room",
    "o and never found out what the key was", "o for.",
    "> Mine's rewound. Is yours?"
};
#define ITEMS(a) (sizeof(a) / sizeof((a)[0]))

/* Seeds the roster and the sample chat through the layers' public calls. Contacts take the
   domain call, not app_peer, so the lobby is drawn once instead of once per arrival. */
void main(void)
{
    uint8_t i, key, changed;
    char serial[17];
    const char *draft = "Brilliant! I've got the same tape here. Shall we load it together?";
    const AppView *app = view_app();
    static char filler[TEXT_MAX + 1];
    intrinsic_di();
    app_init();
    strcpy(serial, "0000000000000000");
    for (i = 0; i < ITEMS(roster); ++i) {
        serial[15] = '0' + (i >= 10 ? i + 39 : i);  /* lowercase hex, as MATCH sends it */
        contacts_peer(serial, roster[i].name, roster[i].state != 3, &changed);
        if (roster[i].state != 3) contacts_state(i, roster[i].state, 1);
        contacts_favorite(i, roster[i].favorite);
        if (i == 8) contacts_block(i, 1);
        else contacts_answer(i, 1);
    }
    contacts_set_linked(0, 1); /* the fixture's confirmed direct link */
    app_ready("Demo");
    /* Stored rows arrive first; opening FELISSA then reads them back from history_read. Only
       the row count matters: two full messages wrap to 4 rows each and a 72-character one to
       3, so the 11 sample rows cost three arrivals. */
    memset(filler, 'x', TEXT_MAX); filler[TEXT_MAX] = 0;
    conversation_open(0);  /* her chat, as her link would take it */
    conversation_receive(0, 1, filler); conversation_receive(0, 2, filler);
    filler[72] = 0; conversation_receive(0, 3, filler);
    /* Cursor onto FELISSA, below the online favourites, then open her chat. */
    while (app->selected != 0) app_key(10);
    app_key(13);
    /* The draft goes straight to Conversations: one input redraw below instead of one per key. */
    while (*draft) conversation_edit(0, (uint8_t)*draft++);
    app_time(14, 23, 9);
    ui_render(UI_ALL);
    ui_notify("CS+6/7 SCROLL  F FAVS  EDIT MENU");
    for (;;) {
        frame_wait();
        app_tick();
        ui_tick();
        key = read_key();
        if (!key) continue;
        if (key == 7 || ui_menu_shown() || app->saved_list || key == 10 || key == 11 ||
            (key == 13 && app->selected != app->open)) app_key(key);
        else if ((key | 32) == 'f') app_action(UI_ACTION_FILTER);
    }
}

/* The native app/UI ABI stays available, with the sample history stored in the TAP. */
const char *history_read(uint16_t key) __z88dk_fastcall
{
    return key < ITEMS(conversation) ? conversation[key] : "";
}
uint8_t saved_load_all(void) { return 1; }
uint8_t history_init(void) { return 1; }
void history_expect_older(void) {}
/* Received rows are acknowledged; their text is the read-only sample above. */
uint8_t history_write(uint16_t key, const char *text) __z88dk_callee
{ (void)key; (void)text; return 1; }

char *net_identify(void) { return 0; }
void net_connect(void) {}
void net_close(void) {}
void net_poll(void) {}
void net_cancel_send(void) {}
void net_forget(uint8_t slot) __z88dk_fastcall { (void)slot; }
void net_block(uint8_t slot) __z88dk_fastcall { (void)slot; }
void net_reject(uint8_t slot) __z88dk_fastcall { (void)slot; }
uint8_t net_request(uint8_t slot) __z88dk_fastcall { (void)slot; return 0; }
uint8_t net_hold(uint8_t slot) __z88dk_fastcall { (void)slot; return 0; }
uint8_t net_set_state(uint8_t state) __z88dk_fastcall { (void)state; return 0; }
uint8_t saved_is_favorite(const char *id) __z88dk_fastcall { (void)id; return 0; }
uint8_t saved_is_blocked(const char *id) __z88dk_fastcall { (void)id; return 0; }
uint8_t saved_set_favorite(const char *id, uint8_t on) __z88dk_callee { (void)id; (void)on; return 0; }
uint8_t saved_set_blocked(const char *id, uint8_t on) __z88dk_callee { (void)id; (void)on; return 0; }
uint8_t saved_ready(uint8_t list) __z88dk_fastcall { (void)list; return 0; }
const char *saved_entry(uint8_t list, uint8_t index) __z88dk_callee
{ (void)list; (void)index; return 0; }
uint8_t saved_remove(uint8_t list, uint8_t index) __z88dk_callee
{ (void)list; (void)index; return 0; }
uint8_t net_send_message(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{ (void)slot; (void)id; (void)text; return 0; }
