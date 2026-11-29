/* Exercise the message protocol with an in-memory link and conversation. */
#include "communication.h"
#include "connection.h"
#include "net.h"
#include "session_events.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t packet[COMM_SESSION + TEXT_MAX + 1], allow_store;
static unsigned writes, sends, receipts;
static uint16_t size;

uint32_t connection_nonce(uint8_t slot) { assert(slot == 15); return 0x12345678; }

uint8_t connection_send_peer(uint8_t slot, uint8_t type, uint16_t id, uint8_t payload_size)
{
    assert(slot == 15 && type == 'M' && id == 21);
    size = payload_size;
    ++sends;
    return 1;
}

uint8_t app_receive(uint8_t slot, uint16_t id, const char *text)
{
    assert(slot == 15 && id == 21 && !strcmp(text, "HELLO"));
    ++writes;
    return allow_store;
}

void app_receipt(uint8_t slot, uint16_t id) { assert(slot == 15 && id == 21); ++receipts; }

int main(void)
{
    communication_reset();
    assert(communication_queue(15, 21, "HELLO", 65530));
    communication_poll(65530, packet);
    assert(sends == 1 && size == COMM_SESSION + 5);
    communication_poll(18, packet);
    assert(sends == 1);
    communication_poll(19, packet);
    assert(sends == 2 && !memcmp(packet, "\x78\x56\x34\x12" "HELLO", size));
    assert(!communication_ack(14, 21) && !communication_ack(15, 20) && !receipts);
    assert(communication_ack(15, 21) && !communication_ack(15, 21) && receipts == 1);
    assert(!communication_accept(15, 21, packet, size) && writes == 1);
    allow_store = 1;
    assert(communication_accept(15, 21, packet, size) && writes == 2);
    communication_reset();
    assert(communication_accept(15, 21, packet, size) && writes == 2);
    communication_forget(15);
    assert(communication_accept(15, 21, packet, size) && writes == 3);
    puts("PASS: standalone peer retries, storage failure and duplicate ACK eligibility");
    return 0;
}
