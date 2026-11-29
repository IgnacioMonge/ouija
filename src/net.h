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
uint8_t net_set_state(uint8_t state) __z88dk_fastcall;
void net_connect(void);
void net_close(void);
void net_poll(void);
#endif
