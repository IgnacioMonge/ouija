/* Protocol alone: no application, directory, connection or transport stubs linked. */
#include "communication.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "receive_transcript.h"

static uint8_t packet[COMM_SESSION + TEXT_MAX + 1];
static unsigned writes, receipts;

/* A second adapter chooses when to store, acknowledge and notify. */
static uint8_t deliver(uint8_t slot, uint16_t id, uint8_t size, uint8_t store_ok)
{
    uint8_t action = communication_accept(slot, id, packet, size);
    if (action == COMM_REJECT) return 0;
    if (action == COMM_DELIVER) {
        ++writes;
        if (!store_ok) return 0;
        communication_stored(slot, id, packet);
    }
    return 1;
}

static ReceiveResult transcript_message(uint16_t id, const char *text, uint8_t ok)
{
    unsigned before = writes;
    ReceiveResult r;
    memcpy(packet, "TEST", COMM_SESSION);
    strcpy((char *)packet + COMM_SESSION, text);
    r.acks = deliver(0, id, COMM_SESSION + (uint8_t)strlen(text), ok);
    r.store_attempts = writes - before;
    return r;
}

int main(void)
{
    uint8_t size;
    char long_text[TEXT_MAX + 2];
    memset(long_text, 'X', sizeof long_text); long_text[sizeof long_text - 1] = 0;
    communication_reset();
    assert(!communication_poll(65530, packet));
    assert(!communication_queue(MAX_CONTACTS, 21, "HELLO", 65530));
    assert(!communication_queue(15, 0, "HELLO", 65530));
    assert(!communication_queue(15, 21, "", 65530));
    assert(!communication_queue(15, 21, 0, 65530));
    assert(!communication_queue(15, 21, long_text, 65530));
    assert(communication_queue(15, 21, "HELLO", 65530));
    assert(!communication_queue(14, 22, "OTHER", 65530));
    assert(communication_poll(65530, packet) == COMM_NEED_NONCE);
    communication_seed(0x12345678);
    size = communication_poll(65530, packet);
    assert(size == COMM_SESSION + 5 && !communication_on_wire());
    assert(!communication_ack(15, 21)); /* Queued/prepared bytes are not a successful send. */
    assert(!memcmp(packet, "\x78\x56\x34\x12" "HELLO", size));
    /* Preparation advances time even if transport fails or immediately re-enters. */
    assert(!communication_poll(65530, packet));
    assert(!communication_poll(18, packet));
    assert(communication_poll(19, packet) == size);
    assert(!memcmp(packet, "\x78\x56\x34\x12" "HELLO", size));
    communication_sent(14, 21); communication_sent(15, 20);
    assert(!communication_on_wire());
    communication_sent(15, 21); assert(communication_on_wire());
    assert(!communication_ack(14, 21) && !communication_ack(15, 20));
    if (communication_ack(15, 21)) {
        assert(communication_slot() == 255 && !communication_on_wire());
        ++receipts;
        /* A receipt callback can immediately queue another peer's same ID. */
        assert(communication_queue(14, 21, "NEXT", 19));
    }
    assert(receipts == 1 && !communication_ack(15, 21));
    communication_sent(15, 21); assert(!communication_on_wire());
    communication_cancel();
    communication_sent(14, 21); assert(!communication_on_wire());
    assert(!communication_poll(44, packet));
    assert(!deliver(15, 21, size, 0) && writes == 1);
    assert(deliver(15, 21, size, 1) && writes == 2);
    assert(deliver(15, 21, size, 1) && writes == 2);
    assert(deliver(15, 20, size, 1) && writes == 2);
    /* IDs are per peer, and equal IDs in a fresh session are new deliveries. */
    assert(deliver(14, 21, size, 1) && writes == 3);
    ++packet[0];
    assert(deliver(15, 21, size, 1) && writes == 4);
    communication_reset();
    assert(deliver(15, 21, size, 1) && writes == 4);
    communication_forget(15);
    assert(deliver(15, 21, size, 1) && writes == 5);
    assert(communication_accept(MAX_CONTACTS, 21, packet, size) == COMM_REJECT);
    assert(communication_accept(15, 0, packet, size) == COMM_REJECT);
    assert(communication_accept(15, 22, packet, COMM_SESSION) == COMM_REJECT);
    assert(communication_accept(15, 22, packet, COMM_SESSION + TEXT_MAX + 1) == COMM_REJECT);
    packet[COMM_SESSION] = 31;
    assert(communication_accept(15, 22, packet, size) == COMM_REJECT);
    packet[COMM_SESSION] = 127;
    assert(communication_accept(15, 22, packet, size) == COMM_REJECT);
    /* A reconnect restarts the sender nonce without erasing successful receives. */
    assert(communication_queue(15, 22, "HELLO", 44));
    assert(communication_poll(44, packet) == COMM_NEED_NONCE);
    communication_seed(0x87654321);
    assert(communication_poll(44, packet) == size);
    assert(!memcmp(packet, "\x21\x43\x65\x87" "HELLO", size));
    assert(communication_accept(15, 21, packet, size) == COMM_DELIVER);
    /* A closed session forgets every delivery. Its records would stay with slots that the next
       session gives to other contacts, and a full table shares one record: a retry shows twice. */
    {
        uint8_t slot; unsigned before;
        for (slot = 20; slot < 20 + MAX_CHATS + 1; ++slot) assert(deliver(slot, 5, size, 1));
        communication_forget_all();
        before = writes;
        assert(deliver(40, 7, size, 1) && deliver(41, 7, size, 1) && writes == before + 2);
        assert(deliver(40, 7, size, 1) && writes == before + 2);
    }
    run_receive_transcript(transcript_message);
    puts("PASS: standalone protocol actions and shared receive transcript");
    return 0;
}
