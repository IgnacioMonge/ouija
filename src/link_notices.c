/* Map cartridge outcomes to the existing UI notices and application transitions. */
#include "link_events.h"
#include "session_events.h"

void app_link_event(uint8_t slot, uint8_t event) __z88dk_callee
{
    /* Same order as link_events.h. Only the adapter emits these outcomes. */
    static const char *const text[] = {
        "MATCH unavailable; retrying",
        "MATCH returned this device",
        "No room for another chat",
        "No STUN reply; retrying",
        "No MATCH reply; retrying",
        " is not available",
        " rejected your request",
        " did not answer",
        "Contact busy; draft kept",
        0,
        "UDP socket lost; use STATUS > ONLINE",
        "Spectranext cartridge not found",
        "Firmware has no MATCH identity",
        "Cannot start UDP STUN",
    };
    if (event <= NET_EVENT_MATCH_NO_REPLY) app_notice(text[event]);
    else if (event <= NET_EVENT_PEER_TIMEOUT) app_answer(slot, text[event]);
    else if (event <= NET_EVENT_SEND_REJECTED) app_send_failed(text[event]);
    else app_disconnect(text[event]);
}
