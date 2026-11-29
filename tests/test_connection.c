/* Real connection/discovery, with all other domain implementations absent. */
#include "app.h"
#include "contacts.h"
#include "history.h"
#include "../src/net.c"
#include <assert.h>
#include <stdio.h>
#define OUIJA_CONNECTION_ONLY
#include "net_fixture.h"

/* Delivery remains idle. These bindings reject work rather than implementing a protocol. */
uint8_t communication_outgoing = 255, communication_wire;
uint16_t communication_id;
static unsigned protocol_resets, protocol_forgets, link_events;
static uint8_t last_event;
void communication_cancel(void) { communication_outgoing = 255; }
void communication_reset(void) { assert(communication_outgoing == 255); ++protocol_resets; }
void communication_forget(uint8_t slot) { assert(slot < MAX_CONTACTS); ++protocol_forgets; }
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks)
{ (void)slot; (void)id; (void)text; (void)ticks; assert(0); return 0; }
uint8_t communication_poll(uint16_t ticks, uint8_t *payload)
{ (void)ticks; (void)payload; assert(0); return 0; }
void communication_seed(uint32_t nonce) { (void)nonce; assert(0); }
void communication_sent(uint8_t slot, uint16_t id) { (void)slot; (void)id; assert(0); }
uint8_t communication_ack(uint8_t slot, uint16_t id) { (void)slot; (void)id; assert(0); return 0; }
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size)
{ (void)slot; (void)id; (void)payload; (void)size; assert(0); return 0; }
void communication_stored(uint8_t slot, uint16_t id, const uint8_t *payload)
{ (void)slot; (void)id; (void)payload; assert(0); }
void app_link_event(uint8_t slot, uint8_t event)
{ assert(slot == 255 || slot < MAX_CONTACTS); ++link_events; last_event = event; }

int main(void)
{
    uint8_t presence = 1;
    unsigned old;
    detect_result = 0;
    assert(!net_identify() && last_event == NET_EVENT_NO_CARTRIDGE && !udp_opens);
    detect_result = 1; identity_failure = 1;
    assert(!net_identify() && last_event == NET_EVENT_NO_IDENTITY && !udp_opens);
    identity_failure = 0;
    assert(net_identify()); udp_open_failure = 1; net_connect();
    assert(last_event == NET_EVENT_UDP_START_FAILED && !udp_opens && !active);
    udp_open_failure = 0;
    reset(); assert(protocol_resets == 1 && !connected && !api_starts);
    answer_stun();
    assert(strstr(api_body, "\"port\":54321") && strstr(api_body, expected_name));
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200;
    api_answer.count = 2;
    strcpy(api_answer.peers[0].device, id_a); strcpy(api_answer.peers[0].name, "0|Ada");
    strcpy(api_answer.peers[1].device, id_b); strcpy(api_answer.peers[1].name, "2|Bruno");
    answer_api();
    assert(connected && ready_count == 1 && peer_presence(0) == 7 && peer_state(1) == 2);
    assert(net_request(0)); next_api();
    assert(strstr(api_body, id_a)); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &presence, 1);
    assert(links[0].stage == 2 && linked && peer_state(0) == 1 && count_type('R'));
    old = count_type('K'); assert(net_set_state(1) && !local_state);
    assert(set_presence(2)); net_poll();
    assert(peer_local_state() == 2 && count_type('K') == old + 1);
    next_api(); assert(action == COMPLETE);
    memset(&api_answer, 0, sizeof api_answer); api_answer.type = MATCH_REPLY_EMPTY; api_answer.status = 200;
    answer_api();
    assert(net_request(1)); next_api(); pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &presence, 1);
    assert(links[1].stage == 2 && !received_count && !receipt_count);
    net_forget(0); assert(protocol_forgets == 1 && !links[0].stage && links[1].stage == 2);
    net_close(); assert(!active && !udp.open && udp_closes == 1 && link_events == 3);
    assert(!communication_wire && communication_outgoing == 255);
    /* COMPLETE is the longest JSON request, even with the longest IPv4 text and port. */
    memset(public_address.ip4be, 255, sizeof public_address.ip4be);
    public_address.port = 65535;
    strcpy(pair_id, uuid_b);
    action = COMPLETE; build_request();
    assert(strlen(discovery_request.json) + 1 == sizeof discovery_request.json);
    assert(strstr(discovery_request.json, "\"255.255.255.255\",\"port\":65535}}"));
    puts("connection headless: identity, STUN, discovery, pairing, presence and close PASS");
    return 0;
}
