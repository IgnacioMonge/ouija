/* Reliable peer message payloads, independent of routing/UDP/UI/storage. GPL-2.0-only. */
#ifndef OUIJA_COMMUNICATION_H
#define OUIJA_COMMUNICATION_H
#include "abi.h"
#include "client_limits.h"
#define COMM_SESSION 4 /* sender session nonce preceding message text */
#define COMM_RETRY 25u
#define COMM_NEED_NONCE 255u
#define COMM_REJECT 0u
#define COMM_DELIVER 1u
#define COMM_DUPLICATE 2u
#define COMM_IDLE 255u
/* The queued send: its slot (COMM_IDLE when none), its id, and whether a datagram of it
   has left at least once. Read-only for the adapter. */
uint8_t communication_slot(void);
uint16_t communication_id(void);
uint8_t communication_on_wire(void);
void communication_cancel(void);
void communication_reset(void); /* reconnect: keep receive dedup, restart sender session */
void communication_forget(uint8_t slot) __z88dk_fastcall;
void communication_forget_all(void); /* the session closed: its slots go to other contacts */
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks);
/* Established link only; caller supplies scratch with COMM_SESSION + TEXT_MAX bytes.
   Returns payload size, zero to wait, or COMM_NEED_NONCE on the first transmission.
   The retry clock advances before transport can re-enter. No payload is retained. */
uint8_t communication_poll(uint16_t ticks, uint8_t *payload) __z88dk_callee;
/* Answer COMM_NEED_NONCE with a nonzero nonce from the established link. */
void communication_seed(uint32_t nonce) __z88dk_fastcall;
/* Finish a synchronous send result before reusing the same (slot, id). */
void communication_sent(uint8_t slot, uint16_t id) __z88dk_callee;
/* Only a successfully sent message can be acknowledged; clear it before adapter notification. */
uint8_t communication_ack(uint8_t slot, uint16_t id) __z88dk_callee;
/* Classifies borrowed bytes; no delivery is committed until the adapter stores it.
   Payload has a spare byte for NUL; consume/store synchronously before another receive.
   It remains valid through communication_stored, called only after successful storage. */
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size);
void communication_stored(uint8_t slot, uint16_t id, const uint8_t *payload) __z88dk_callee;
#endif
