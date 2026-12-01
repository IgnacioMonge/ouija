/* OZ1 peer messages and reliable delivery. GPL-2.0-only. */
#include "communication.h"
#include <string.h>

/* Last delivery per contact survives re-pairs and local reconnects. Only a contact with a chat
   can deliver, and forgetting its chat forgets this too: MAX_CHATS + 1 records, by owner
   (slot + 1, 0 free). A record is taken when the first message is stored. */
#define COMM_PEERS (MAX_CHATS + 1)
static struct { uint8_t owner, session[COMM_SESSION]; uint16_t id; } delivered[COMM_PEERS];
static uint32_t session;
static const char *message_text; /* caller keeps it until ACK or cancel */
static uint16_t message_sent;
static uint16_t outgoing_id;
static uint8_t communication_outgoing = COMM_IDLE, communication_wire;

uint8_t communication_slot(void) { return communication_outgoing; }
uint16_t communication_id(void) { return outgoing_id; }
uint8_t communication_on_wire(void) { return communication_wire; }

void communication_cancel(void) { communication_outgoing = COMM_IDLE; communication_wire = 0; }
void communication_reset(void) { communication_cancel(); session = 0; }
/* The record of slot, or with take a free one (the first when none is free). */
static uint8_t record(uint8_t slot, uint8_t take) __z88dk_callee
{
    uint8_t i, free = take ? 0 : COMM_PEERS;
    ++slot;
    for (i = COMM_PEERS; i--; ) {
        if (delivered[i].owner == slot) return i;
        if (!delivered[i].owner && take) free = i;
    }
    return free;
}
void communication_forget(uint8_t slot) __z88dk_fastcall
{
    uint8_t i = record(slot, 0);
    if (i != COMM_PEERS) memset(delivered + i, 0, sizeof delivered[0]);
}
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks)
{
    if (slot >= MAX_CONTACTS || communication_outgoing != COMM_IDLE || !id || !text || !text[0] || strlen(text) > TEXT_MAX) return 0;
    communication_outgoing = slot; outgoing_id = id; message_text = text;
    message_sent = ticks - COMM_RETRY; communication_wire = 0;
    return 1;
}
void communication_seed(uint32_t nonce) __z88dk_fastcall { session = nonce; }
uint8_t communication_poll(uint16_t ticks, uint8_t *payload) __z88dk_callee
{
    uint8_t size;
    if (communication_outgoing == COMM_IDLE || (uint16_t)(ticks - message_sent) < COMM_RETRY) return 0;
    if (!session) return COMM_NEED_NONCE;
    size = (uint8_t)strlen(message_text);
    memcpy(payload, &session, COMM_SESSION);
    memcpy(payload + COMM_SESSION, message_text, size);
    message_sent = ticks;
    return COMM_SESSION + size;
}
void communication_sent(uint8_t slot, uint16_t id) __z88dk_callee
{
    if (communication_outgoing == slot && outgoing_id == id) communication_wire = 1;
}
uint8_t communication_ack(uint8_t slot, uint16_t id) __z88dk_callee
{
    if (communication_outgoing == COMM_IDLE || communication_outgoing != slot || outgoing_id != id) return 0;
    communication_cancel();
    return 1;
}
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size)
{
    uint8_t at;
    if (slot >= MAX_CONTACTS || !id || size <= COMM_SESSION || size > COMM_SESSION + TEXT_MAX) return COMM_REJECT;
    for (at = COMM_SESSION; at < size; ++at) if (payload[at] < 32 || payload[at] > 126) return COMM_REJECT;
    payload[size] = 0;
    /* A restarted sender draws a new session; old IDs in this session are repeats. */
    at = record(slot, 0);
    return at != COMM_PEERS && !memcmp(payload, delivered[at].session, COMM_SESSION) && id <= delivered[at].id ?
           COMM_DUPLICATE : COMM_DELIVER;
}
void communication_stored(uint8_t slot, uint16_t id, const uint8_t *payload) __z88dk_callee
{
    uint8_t i = record(slot, 1);
    delivered[i].owner = slot + 1;
    memcpy(delivered[i].session, payload, COMM_SESSION); delivered[i].id = id;
}
