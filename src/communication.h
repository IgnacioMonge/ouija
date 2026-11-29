/* Reliable peer message payloads, independent of routing/UDP/UI/storage. GPL-2.0-only. */
#ifndef OUIJA_COMMUNICATION_H
#define OUIJA_COMMUNICATION_H
#include "client_types.h"
#define COMM_SESSION 4 /* sender session nonce preceding message text */
#define COMM_RETRY 25u
/* Connection reads these; communication alone mutates them. */
extern uint8_t communication_outgoing, communication_wire;
void communication_reset(void); /* reconnect: keep receive dedup, restart sender session */
void communication_forget(uint8_t slot) __z88dk_fastcall;
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks);
/* Established link only. Its scratch payload has room for COMM_SESSION + TEXT_MAX bytes. */
void communication_poll(uint16_t ticks, uint8_t *payload) __z88dk_callee;
uint8_t communication_ack(uint8_t slot, uint16_t id) __z88dk_callee;
/* Connection matched the peer; slot is valid. payload has a spare byte for NUL.
   Consume synchronously; true permits caller to stamp liveness and overwrite it with ACK. */
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size);
#endif
