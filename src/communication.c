/* OZ1 peer messages and reliable delivery. GPL-2.0-only. */
#include "communication.h"
#include "net.h"
#include "connection.h"
#include "session_events.h"
#include <string.h>

#define NO_PEER 255u
/* Last delivery per contact survives re-pairs and local reconnects. */
static uint16_t prev_id[MAX_CONTACTS];
static uint8_t prev_session[MAX_CONTACTS][COMM_SESSION];
static uint32_t session;
static const char *message_text; /* caller keeps it until ACK or cancel */
static uint16_t message_sent;
static uint16_t communication_id;
uint8_t communication_outgoing = NO_PEER, communication_wire;

void net_cancel_send(void) { communication_outgoing = NO_PEER; communication_wire = 0; }
void communication_reset(void) { net_cancel_send(); session = 0; }
void communication_forget(uint8_t slot) __z88dk_fastcall
{
    prev_id[slot] = 0;
    memset(prev_session[slot], 0, COMM_SESSION);
}
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks)
{
    if (slot >= MAX_CONTACTS || communication_outgoing != NO_PEER || !id || !text[0] || strlen(text) > TEXT_MAX) return 0;
    communication_outgoing = slot; communication_id = id; message_text = text;
    message_sent = ticks - COMM_RETRY; communication_wire = 0;
    return 1;
}
void communication_poll(uint16_t ticks, uint8_t *payload) __z88dk_callee
{
    uint8_t size;
    if ((uint16_t)(ticks - message_sent) < COMM_RETRY) return;
    if (!session) session = connection_nonce(communication_outgoing);
    size = (uint8_t)strlen(message_text);
    memcpy(payload, &session, COMM_SESSION);
    memcpy(payload + COMM_SESSION, message_text, size);
    if (connection_send_peer(communication_outgoing, 'M', communication_id, COMM_SESSION + size)) communication_wire = 1;
    message_sent = ticks;
}
uint8_t communication_ack(uint8_t slot, uint16_t id) __z88dk_callee
{
    if (communication_outgoing != slot || communication_id != id) return 0;
    net_cancel_send();
    app_receipt(slot, id);
    return 1;
}
/* app_receive consumes text synchronously, before connection overwrites the borrowed
   buffer to send an ACK. Refused storage leaves the delivery eligible for retry. */
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size)
{
    uint8_t at, repeat;
    if (!id || size <= COMM_SESSION || size > COMM_SESSION + TEXT_MAX) return 0;
    for (at = COMM_SESSION; at < size; ++at) if (payload[at] < 32 || payload[at] > 126) return 0;
    payload[size] = 0;
    /* (session, id) survives re-pairs/reconnects; a restarted sender draws a new session. */
    repeat = !memcmp(payload, prev_session[slot], COMM_SESSION) && id <= prev_id[slot];
    if (!repeat) {
        if (!app_receive(slot, id, (const char *)payload + COMM_SESSION)) return 0;
        memcpy(prev_session[slot], payload, COMM_SESSION); prev_id[slot] = id;
    }
    return 1;
}
