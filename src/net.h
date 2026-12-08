/* Session controls provided by the connection and peer protocol. GPL-2.0-only. */
#ifndef OUIJA_NET_H
#define OUIJA_NET_H
#include "abi.h"

/* Retransmits from text, which must stay unchanged until ACK or net_cancel_send. */
uint8_t net_send_message(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void net_cancel_send(void);
/* Pair without a message; 0 when the contact is offline or another request is under way. */
uint8_t net_request(uint8_t slot) __z88dk_fastcall;
/* Tells a ringing requester no and releases its PAIR. */
void net_reject(uint8_t slot) __z88dk_fastcall;
void net_forget(uint8_t slot) __z88dk_fastcall;
/* The session closed and its slots go to other contacts: what each one delivered is forgotten. */
void net_forget_all(void);
/* The block is already stored. Its row stays, so an unrelated MATCH reply can finish. */
void net_block(uint8_t slot) __z88dk_fastcall;
/* NET_LINKED: a link answers for the contact's presence. NET_HELD: a request or pairing
   names it, so its row must stay. 0: the lobby alone speaks for it. */
#define NET_HELD 1
#define NET_LINKED 2
uint8_t net_hold(uint8_t slot) __z88dk_fastcall;
/* Schedule presence for the next polls. The caller commits the accepted state. */
uint8_t net_set_state(uint8_t state) __z88dk_fastcall;
void net_set_utc_hours(int8_t hours) __z88dk_fastcall;
const char *net_service(void);
const char *net_name(void);
/* Validated local alias, at most 12 JSON-safe printable ASCII bytes; empty restores
   the cartridge/build default cached by net_identify. Applied on the next new advert. */
void net_set_alias(const char *text) __z88dk_fastcall;
/* Detect the cartridge and identify the session. The caller may borrow its
   packet scratch until net_connect starts DNS and UDP. NULL means detection failed. */
/* 1 when the Spectranext cartridge answers. */
uint8_t net_cartridge(void);
char *net_identify(void);
void net_connect(void);
void net_close(void);
void net_poll(void);
/* One foreground frame during a reflection: service peers and timers, defer MATCH I/O. */
void net_poll_peers(void);
/* A key is down: the lobby waits up to two frames (net.c, QUIET_MAX). */
void net_defer(void);
#endif
