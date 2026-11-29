/* Private byte-only delivery callbacks. GPL-2.0-only. */
#ifndef OUIJA_CONNECTION_H
#define OUIJA_CONNECTION_H
#include "abi.h"

/* Connection owns routing, UDP and its packet; send transmits the prepared payload synchronously. */
uint8_t connection_send_peer(uint8_t slot, uint8_t type, uint16_t id, uint8_t payload_size);
uint32_t connection_nonce(uint8_t slot) __z88dk_fastcall;
#endif
