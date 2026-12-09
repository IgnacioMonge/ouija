/* Connection outcomes; the application chooses presentation. GPL-2.0-only. */
#ifndef OUIJA_LINK_EVENTS_H
#define OUIJA_LINK_EVENTS_H
#include "abi.h"

enum {
    NET_EVENT_MATCH_RETRY,
    NET_EVENT_SELF_PAIR,
    NET_EVENT_DIRECTORY_FULL,
    NET_EVENT_STUN_RETRY,
    NET_EVENT_MATCH_NO_REPLY,
    NET_EVENT_CHATS_FULL,
    NET_EVENT_PEER_UNAVAILABLE,
    NET_EVENT_PEER_REJECTED,
    NET_EVENT_PEER_TIMEOUT,
    NET_EVENT_PEER_BUSY,
    NET_EVENT_SEND_REJECTED,
    NET_EVENT_SOCKET_LOST,
    NET_EVENT_NO_CARTRIDGE,
    NET_EVENT_NO_IDENTITY,
    NET_EVENT_UDP_START_FAILED,
    NET_EVENT_PEER_CLOSED,
    NET_EVENT_PEER_FAVORITE
};

/* slot is 255 for outcomes that do not name a peer. */
void app_link_event(uint8_t slot, uint8_t event) __z88dk_callee;
uint8_t app_is_ready(void);
#endif
