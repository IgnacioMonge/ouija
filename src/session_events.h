/* Synchronous notifications from the transport to the application. GPL-2.0-only. */
#ifndef OUIJA_SESSION_EVENTS_H
#define OUIJA_SESSION_EVENTS_H
#include "abi.h"

extern uint8_t connected; /* Updated by the application on ready/disconnect. */

uint8_t app_peer(const char *serial, const char *name, uint8_t online) __z88dk_callee;
void app_ready(const char *name) __z88dk_fastcall;
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online) __z88dk_callee;
void app_reset_receive(uint8_t slot) __z88dk_fastcall;
void app_request(uint8_t slot) __z88dk_fastcall;
/* The ringing PAIR ended with no answer: a row still asking stops. Any other slot is ignored. */
void app_request_gone(uint8_t slot) __z88dk_fastcall;
/* A link came up: a contact not yet accepted has accepted this client's request. */
void app_linked(uint8_t slot) __z88dk_fastcall;
/* "<name><text>" on the notice line: what became of this client's request. */
void app_answer(uint8_t slot, const char *text) __z88dk_callee;
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text) __z88dk_callee;
void app_receipt(uint8_t slot, uint16_t seq) __z88dk_callee;
void app_send_failed(const char *reason) __z88dk_fastcall;
void app_time(uint8_t hour, uint8_t minute, uint8_t second) __z88dk_callee;
void app_disconnect(const char *reason) __z88dk_fastcall;
void app_notice(const char *message) __z88dk_fastcall;
/* Yield one display frame while the cartridge send is blocked. */
void app_idle(void);
/* Before UDP opens, reuse its packet buffer to read the saved lists. */
uint8_t app_prepare_storage(char *scratch) __z88dk_fastcall;
#endif
