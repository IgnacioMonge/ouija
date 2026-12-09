/* Map cartridge outcomes to the existing UI notices and application transitions. */
#include "link_events.h"
#include "session_events.h"
#include "messages.h"

void app_link_event(uint8_t slot, uint8_t event) __z88dk_callee
{
    /* Same order as link_events.h. Only the adapter emits these outcomes. The cartridge notice
       stays a literal: without the cartridge there is no catalogue page. */
    static const char *const text[] = {
        MSG(MATCH_DOWN),
        MSG(MATCH_SELF),
        MSG(LIST_FULL),
        MSG(NO_STUN),
        MSG(NO_MATCH),
        MSG(CHATS_FULL),
        MSG(NOT_AVAILABLE),
        MSG(REJECTED_YOURS),
        MSG(NO_ANSWER),
        MSG(PEER_BUSY),
        0,
        MSG(SOCKET_LOST),
        "Spectranext cartridge not found",
        MSG(NO_IDENTITY),
        MSG(NO_UDP),
        MSG(PEER_CLOSED),
        MSG(PEER_FAVORITE),
    };
    if (event <= NET_EVENT_CHATS_FULL) app_notice(text[event]);
    else if (event <= NET_EVENT_PEER_TIMEOUT || event >= NET_EVENT_PEER_CLOSED) app_answer(slot, text[event]);
    else if (event <= NET_EVENT_SEND_REJECTED) app_send_failed(text[event]);
    else app_disconnect(text[event]);
}
