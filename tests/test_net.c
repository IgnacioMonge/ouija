/* Exercise the production MATCH/UDP boundary with scripted cartridge I/O. */
#include "../src/net.c"
#include "communication.h"
#include "saved.h"
#include <assert.h>
#include <stdio.h>
#include "receive_transcript.h"

#include "net_fixture.h"
/* The link a slot owns, taken on first use: tests stage links directly. */
#define LINK(slot) (*link_take(slot))
static char drafts[MAX_CONTACTS][TEXT_MAX + 1];

/* The real communication unit is linked, not included: its receive dedup is observed
   through its public classifier, with the fixture peer's session nonce. */
static uint8_t payload_of(uint8_t *payload, const char *text)
{
    uint8_t n = (uint8_t)strlen(text);
    memcpy(payload, peer_session, COMM_SESSION); memcpy(payload + COMM_SESSION, text, n);
    return COMM_SESSION + n;
}
static uint8_t seen_before(uint8_t slot, uint16_t id)
{
    uint8_t payload[COMM_SESSION + TEXT_MAX + 1];
    return communication_accept(slot, id, payload, payload_of(payload, "x")) == COMM_DUPLICATE;
}
static void remember(uint8_t slot, uint16_t id)
{
    uint8_t payload[COMM_SESSION + TEXT_MAX + 1];
    payload_of(payload, "x"); communication_stored(slot, id, payload);
}
static uint32_t last_nonce(void)
{
    unsigned i = sent_count;
    uint32_t nonce;
    while (i--) if (sent[i].size >= HEADER + COMM_SESSION && sent[i].bytes[3] == 'M') break;
    assert(i < sent_count);
    memcpy(&nonce, sent[i].bytes + HEADER, COMM_SESSION);
    return nonce;
}

/* A receipt needs a successful send and the paired endpoint, token, slot and id. */
static void acknowledged_send_only(void)
{
    uint8_t state = 1;
    struct spxudp_endpoint wrong = peer_a;
    unsigned attempts;
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    assert(net_send_message(0, 42, "pending"));
    wire(&peer_a, token_a, 'A', 42, 0, 0); /* queued, handshake still pending */
    assert(!receipt_count && communication_slot() == 0 && !communication_on_wire());
    udp_message_failure = 1;
    wire(&peer_a, token_a, 'H', 0, &state, 1);
    assert(udp_message_attempts == 1 && !count_type('M') && !communication_on_wire());
    wire(&peer_a, token_a, 'A', 42, 0, 0); /* sendto failed */
    assert(!receipt_count && communication_slot() == 0);
    udp_message_failure = 0; attempts = udp_message_attempts;
    while (udp_message_attempts == attempts) net_poll();
    assert(count_type('M') == 1 && communication_on_wire());
    wrong.port++; wire(&wrong, token_a, 'A', 42, 0, 0);
    wrong = peer_a; wrong.ip4be[3]++; wire(&wrong, token_a, 'A', 42, 0, 0);
    wire(&peer_a, token_b, 'A', 42, 0, 0);
    wire(&peer_a, token_a, 'A', 41, 0, 0);
    app_peer(id_b, "Bruno", 1); LINK(1).stage = 2;
    LINK(1).seen = LINK(1).sent = ticks; LINK(1).endpoint = peer_b; memcpy(LINK(1).token, token_b, 16);
    wire(&peer_b, token_b, 'A', 42, 0, 0);
    assert(!receipt_count && communication_slot() == 0);
    wire(&peer_a, token_a, 'A', 42, 0, 0);
    assert(receipt_count == 1 && receipt_slot == 0 && receipt_seq == 42 && communication_slot() == COMM_IDLE);
    wire(&peer_a, token_a, 'A', 42, 0, 0);
    assert(receipt_count == 1);
    net_close();
}

/* A stalled leave must not re-enter net_close through the SDK's UDP idle callback. */
static void close_during_send_idle(void)
{
    unsigned starts;
    reset(); answer_stun(); starts = api_starts;
    api_idle_during_start = udp_bad_poll = 1;
    net_close();
    assert(!active && !udp.open && !api_start_depth && api_starts == starts + 1);
    api_idle_during_start = udp_bad_poll = 0;
}

/* A dead UDP socket during an outbound MATCH yield must not start a nested LEAVE
   or let the failed outer request replace OFFLINE with RETRYING. */
static void socket_lost_during_send_idle(void)
{
    uint8_t request_action, ready;
    unsigned starts, closes, i;
    for (ready = 0; ready < 2; ++ready) for (request_action = ADVERTISE; request_action <= COMPLETE; ++request_action) {
        reset(); answer_stun();
        app_peer(id_a, "Ada", 1);
        if (ready) {
            api_answer.status = 200; api_answer.type = MATCH_REPLY_PEERS; answer_api();
            LINK(0).stage = 2;
            LINK(0).endpoint = peer_a; memcpy(LINK(0).token, token_a, 16);
        }
        select_slot = 0; strcpy(pair_id, uuid_a); action = request_action;
        starts = api_starts; closes = udp_closes;
        api_idle_during_start = udp_bad_poll = api_start_failure = 1;
        issue_request();
        assert(api_starts == starts + 1 && !strstr(api_body, "\"leave\""));
        assert(!api_start_depth && !active && !udp.open && !phase);
        assert(!connected && lobby_state == LOBBY_OFFLINE && udp_closes == closes + 1);
        assert(!strcmp(disconnect_reason, "UDP socket lost; use STATUS > ONLINE"));
        for (i = 0; i < 100; ++i) net_poll();
        assert(api_starts == starts + 1 && lobby_state == LOBBY_OFFLINE);
        api_idle_during_start = udp_bad_poll = api_start_failure = 0;
        start_session(); answer_stun();
        api_answer.status = 200; api_answer.type = MATCH_REPLY_PEERS; answer_api();
        assert(active && udp.open && connected && lobby_state == LOBBY_READY);
        net_close();
    }
}

static void chat_during_send_idle(void)
{
    uint8_t data[HEADER + COMM_SESSION + 4], state = 1;
    unsigned starts, acknowledgements;
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state, 1);
    memcpy(data, "OZ1M", 4); memcpy(data + 4, token_a, 16);
    data[20] = 73; data[21] = 0;
    payload_of(data + HEADER, "live"); queue(data, sizeof data, &peer_a);
    starts = api_starts; acknowledgements = count_type('A');
    api_idle_during_start = 1; action = ADVERTISE; issue_request();
    assert(!queued && received_count == 1 && !strcmp(received_text, "live"));
    assert(count_type('A') == acknowledgements + 1 && LINK(0).stage == 2);
    assert(active && connected && udp.open && !udp_closes && phase == 2 && api_starts == starts + 1);
    api_idle_during_start = 0; net_close();
}

static void lobby_lifecycle(void)
{
    unsigned i, notices, changes;
    reset(); assert(lobby_state == LOBBY_STUN && !connected && !ready_count);
    api_start_failure = 1; answer_stun();
    assert(phase == 3 && lobby_state == LOBBY_RETRYING && !connected);
    api_start_failure = 0; next_api();
    assert(phase == 2 && lobby_state == LOBBY_JOINING && !connected);
    api_result = -1; net_poll();
    for (i = 0; i < 50; ++i) net_poll();
    assert(lobby_state == LOBBY_RETRYING && notifications == 1 && !connected && !udp_closes);
    next_api(); api_answer.status = 503; api_answer.type = MATCH_REPLY_ERROR; answer_api();
    assert(lobby_state == LOBBY_RETRYING && notifications == 1 && !connected);
    next_api(); memset(&api_answer, 0, sizeof api_answer);
    api_answer.status = 200; api_answer.type = MATCH_REPLY_PEERS; answer_api();
    assert(lobby_state == LOBBY_READY && connected && ready_count == 1);
    app_peer(id_a, "Ada", 1); LINK(0).stage = 2; LINK(0).endpoint = peer_a;
    LINK(0).seen = LINK(0).sent = ticks; memcpy(LINK(0).token, token_a, 16);
    notices = notifications; changes = lobby_changes;
    for (i = 1; i <= FAIL_SILENT; ++i) {
        next_api(); api_answer.status = 503; api_answer.type = MATCH_REPLY_ERROR; answer_api();
        wire(&peer_a, token_a, 'M', i, "chat during outage", 18);
        assert(connected && LINK(0).stage == 2 && !udp_closes && received_count == i && count_type('A') == i);
        assert(lobby_state == (i == FAIL_SILENT ? LOBBY_RETRYING : LOBBY_READY));
        assert(lobby_changes == changes + (i == FAIL_SILENT));
    }
    assert(notifications == notices + 1);
    next_api(); api_answer.status = 200; api_answer.type = MATCH_REPLY_PEERS; answer_api();
    assert(lobby_state == LOBBY_READY && ready_count == 2 && connected && LINK(0).stage == 2 && !failures);
    next_api(); answer_api(); assert(ready_count == 2); /* routine polling has no visible transition */
    wanted = 0; fail(NET_EVENT_STUN_RETRY); /* a failed peer request is not yet a lobby outage */
    assert(lobby_state == LOBBY_READY && !notified && failures == 1);
    fail(NET_EVENT_STUN_RETRY); assert(lobby_state == LOBBY_READY);
    fail(NET_EVENT_STUN_RETRY); assert(lobby_state == LOBBY_RETRYING && notified);
    net_close();
    reset(); for (i = 0; i < 100; ++i) net_poll();
    assert(lobby_state == LOBBY_RETRYING && notifications == 1 && !connected && !udp_closes);
    net_close();
}

static void invalid_message_bytes(void)
{
    unsigned value, acknowledgements;
    uint8_t state_byte = 1, payload[] = {'o', 'k', 0, 'x'};
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    assert(receive_resets[0] == 1);
    for (value = 0; value <= 255; ++value) if (value < 32 || value > 126) {
        payload[2] = (uint8_t)value;
        wire(&peer_a, token_a, 'M', 1, payload, sizeof payload);
        assert(!receive_calls && !count_type('A') && !seen_before(0, 1));
    }
    wire(&peer_a, token_a, 'M', 1, "ok x", 4);
    assert(received_count == 1 && !strcmp(received_text, "ok x") && count_type('A') == 1);
    acknowledgements = count_type('A'); payload[2] = 0;
    wire(&peer_a, token_a, 'M', 1, payload, sizeof payload);
    assert(count_type('A') == acknowledgements && received_count == 1);
    net_close();
}

static void rebuilt_retry(void)
{
    unsigned request, i, old;
    char body[384], identity[65];
    uint16_t id;
    uint8_t state = 1;
    for (request = ADVERTISE; request <= COMPLETE; ++request) {
        reset(); answer_stun();
        app_peer(id_a, "Ada", 1); app_peer(id_b, "Bruno", 1);
        if (request == SELECT) {
            memset(&api_answer, 0, sizeof api_answer);
            api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; answer_api();
            assert(net_request(0)); next_api();
        } else if (request == COMPLETE) {
            pair_answer(id_a, uuid_a, &peer_a);
            wire(&peer_a, token_a, 'H', 0, &state, 1); next_api();
        }
        assert(action == request && phase == 2);
        strcpy(body, api_body); strcpy(identity, api_instance); id = api_request;
        net_set_alias("Changed");
        assert(!strcmp(net_name(), "Changed"));
        LINK(1).stage = 2; LINK(1).seen = LINK(1).sent = ticks;
        LINK(1).endpoint = peer_b; memcpy(LINK(1).token, token_b, 16);
        assert(set_presence(2));
        wire(&peer_b, token_b, 'M', 1, "while HTTP is partial", 21);
        assert(received_count == 1 && receive_slot == 1 && count_type('A') == 1);
        api_result = -1; net_poll(); old = api_starts;
        assert(phase == 3 && set_presence(1));
        for (i = 0; i < 50; ++i) net_poll();
        assert(phase == 2 && api_starts == old + 1 && api_request == id);
        assert(!strcmp(api_body, body) && !strcmp(api_instance, identity));
        assert(!udp_closes && LINK(1).stage == 2 && peer_local_state() == 1);
        net_close();
    }
    /* Largest fixed fields; guards around MATCH scratch catch a missing NUL byte. */
    reset(); answer_stun();
    memset(public_address.ip4be, 255, sizeof public_address.ip4be); public_address.port = 65535;
    strcpy(discovery_request.name, "123456789012"); strcpy(pair_id, uuid_a);
    app_peer(id_a, "Ada", 1); select_slot = 0;
    for (action = ADVERTISE; action <= COMPLETE; ++action) {
        assert(send_request() == 0);
        assert(strlen(api_body) < 159u + sizeof(OUIJA_SERVICE));
        assert(strstr(api_body, "255.255.255.255") && strstr(api_body, "65535"));
    }
    net_close();
}

/* A local alias changes the next advertisement without touching the cartridge or live chats. */
static void live_alias(void)
{
    const char *original_expected = expected_name, *original_cartridge = cartridge_name;
    Link previous;
    char identity[33], device[17];
    unsigned starts, closes;
    uint16_t request;
    reset(); answer_stun();
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.status = 200; api_answer.type = MATCH_REPLY_PEERS; answer_api();
    app_peer(id_a, "Ada", 1);
    LINK(0).stage = 2; LINK(0).endpoint = peer_a;
    LINK(0).seen = LINK(0).sent = ticks; memcpy(LINK(0).token, token_a, 16);
    strcpy(drafts[0], "pending draft");
    assert(net_send_message(0, 77, drafts[0]) && set_presence(2));
    previous = LINK(0); strcpy(identity, instance); strcpy(device, serial);
    starts = api_starts; closes = udp_closes; request = request_id;
    net_set_alias("My Name_12!?"); expected_name = "My Name_12!?";
    assert(!strcmp(net_name(), expected_name));
    assert(active && connected && peer_local_state() == 2 && !memcmp(&previous, &LINK(0), sizeof previous));
    assert(communication_slot() == 0 && communication_id() == 77 && !strcmp(drafts[0], "pending draft"));
    assert(!strcmp(instance, identity) && !strcmp(serial, device) && request_id == request);
    assert(api_starts == starts && udp_closes == closes);
    next_api();
    assert(strstr(api_body, "\"name\":\"2|My Name_12!?\"") && !strcmp(api_instance, identity));
    cartridge_name = "New firmware";
    net_set_alias(""); expected_name = original_expected;
    assert(!strcmp(net_name(), original_expected)); /* Cached cartridge name, not a new firmware query. */
    answer_api(); next_api();
    assert(strstr(api_body, original_expected) && !strstr(api_body, "My Name_12!?"));
    assert(communication_slot() == 0 && communication_id() == 77 && !udp_closes && LINK(0).stage == 2);
    net_close();
    assert(net_identify());
    assert(!strcmp(net_name(), OUIJA_NAME[0] ? OUIJA_NAME : "New firmware"));
    net_set_alias("Other"); net_set_alias("");
    assert(!strcmp(net_name(), OUIJA_NAME[0] ? OUIJA_NAME : "New firmware"));
    cartridge_name = original_cartridge;
}

static void expiry_during_http(void)
{
    unsigned backoff, i;
    uint8_t state_byte = 1;
    char old_body[384], old_instance[65];
    uint16_t old_request;
    for (backoff = 0; backoff <= 1; ++backoff) {
        reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
        wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
        next_api(); assert(action == COMPLETE && phase == 2);
        strcpy(old_body, api_body); strcpy(old_instance, api_instance); old_request = api_request;
        while (elapsed(LINK(0).seen) < DEADLINE - (backoff ? 25u : 0u)) net_poll();
        api_result = -1; net_poll();
        for (i = 0; i < 50; ++i) net_poll();
        assert(!LINK(0).stage && pair_slot == NO_PEER && phase == 2);
        assert(!strcmp(api_body, old_body) && !strcmp(api_instance, old_instance));
        assert(api_request == old_request && api_request && !udp_closes);
        memset(&api_answer, 0, sizeof api_answer);
        api_answer.type = MATCH_REPLY_EMPTY; api_answer.status = 200;
        answer_api(); next_api();
        assert(strcmp(api_instance, old_instance) && api_request == 1);
        assert(strstr(api_body, "\"name\":") && !strstr(api_body, "\"connected\":true"));
        assert(!udp_closes);
        net_close();
    }
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    stun_fresh = 0; /* the link expires while STUN is still outstanding */
    while (phase != 1) net_poll();
    assert(action == COMPLETE);
    ticks = (uint16_t)(LINK(0).seen + DEADLINE - 1u);
    net_poll(); answer_stun();
    assert(action == ADVERTISE && api_request == 1);
    assert(strstr(api_body, "\"name\":") && !strstr(api_body, "\"connected\":true"));
    net_close();
}

/* Saved-list parsing and rollback live in test_saved.c. Here: an unreadable list keeps the
   network closed and asks for a retry, and list edits never start the network. */
static void saved_lists_gate_network(void)
{
    uint8_t l;
    char original[2][SAVED_LIST_BYTES];
    unsigned starts, opens;
    for (l = 0; l < 2; ++l) {
        reset();
        assert(saved_set_favorite(id_a, 1) && saved_set_blocked(id_b, 1));
        memcpy(original[0], saved_favorites, SAVED_LIST_BYTES); memcpy(original[1], saved_blocked, SAVED_LIST_BYTES);
        net_close(); starts = api_starts; opens = udp_opens;
        assert(saved_set_favorite(id_b, 1) && saved_remove(1, 0) && saved_set_blocked(id_b, 1));
        assert(!active && !udp.open && api_starts == starts && udp_opens == opens);
        memcpy(saved_favorites, original[0], SAVED_LIST_BYTES); memcpy(saved_blocked, original[1], SAVED_LIST_BYTES);
        (l ? saved_blocked : saved_favorites)[SAVED_LIST_BYTES - 1] ^= 1; favorite_open = 1; net_close();
        udp_opens = api_starts = 0; start_session();
        assert(saved_ready(!l) && !saved_ready(l) && !active && !connected && !udp_opens && !api_starts);
        assert(strstr(disconnect_reason, "Saved lists unreadable") && strstr(disconnect_reason, "retry ONLINE"));
        favorite_open = 0; open_errno = ROM_ERR_ENOENT;
    }
    /* A cartridge with two empty packed lists can reach the first NTP request. */
    reset(); net_close();
    memset(saved_favorites, 0, 261); memcpy(saved_favorites, "OZF2", 4);
    memset(saved_blocked, 0, 261); memcpy(saved_blocked, "OZB2", 4);
    saved_favorites[260] = 'O' ^ 'Z' ^ 'F' ^ '2';
    saved_blocked[260] = 'O' ^ 'Z' ^ 'B' ^ '2';
    favorite_size = blocked_size = 261; favorite_open = 1;
    start_session(); assert(active && saved_ready(0) && saved_ready(1));
    net_poll();
    assert(sent[sent_count - 1].size == 48 && sent[sent_count - 1].bytes[0] == 0x23 &&
           same_endpoint(&sent[sent_count - 1].endpoint, &ntp));
    net_close();
    memcpy(saved_favorites, original[0], SAVED_LIST_BYTES); memcpy(saved_blocked, original[1], SAVED_LIST_BYTES);
    favorite_size = blocked_size = SAVED_LIST_BYTES; favorite_open = 0;
}

static void peers_answer(const char *id)
{
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 1;
    strcpy(fake_peers[0].device, id); strcpy(fake_peers[0].name, "1|Bruno");
    answer_api();
}

static void listed_peers(void)
{
    unsigned i, old;
    char id[17], expected[64];
    uint8_t state_byte = 1;
    reset(); old = lobby_begins; answer_stun();
    assert(lobby_begins == old + 1);
    /* Two rows arrive, then the stream breaks. The retry starts a fresh set of seen rows. */
    api_answer.type = MATCH_REPLY_PEERS; api_result = 1; fake_peer_count = 2;
    strcpy(fake_peers[0].device, id_a); strcpy(fake_peers[1].device, id_b);
    net_poll();
    assert(fake_peer_next == 2 && phase == 2);
    api_result = -1; net_poll(); assert(phase == 3);
    next_api(); assert(lobby_begins == old + 2 && api_request == 1);
    reset(); answer_stun();
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 16;
    for (i = 0; i < MAX_CONTACTS; ++i) {
        sprintf(fake_peers[i].device, "%016x", i + 1000);
        sprintf(fake_peers[i].name, "%u|Peer_%u", i % 3, i);
    }
    old = lobby_completes; answer_api();
    assert(lobby_completes == old + 1); /* the whole lobby arrived */
    assert(connected && contacts[15].peer.id == 16 && !strcmp(contacts[15].peer.name, "Peer_15"));
    assert(contacts[14].peer.state == 2 && contacts[15].peer.online);
    strcpy(id, contacts[15].serial); strcpy(drafts[15], "high slot");
    assert(net_send_message(15, 77, drafts[15])); next_api();
    sprintf(expected, "\"connect_to\":\"%s\"", id);
    assert(strstr(api_body, expected) && select_slot == 15);
    /* With every chat taken, MATCH's PAIR is released and nothing links. */
    chats_full = 1; old = notifications; strcpy(expected, instance);
    pair_answer(id, uuid_a, &peer_a);
    assert(!LINK(15).stage && strcmp(instance, expected) && notifications == old + 1);
    assert(!strcmp(notification, "12 chats open: USER > CLOSE one"));
    chats_full = 0;
    assert(net_request(15)); next_api();
    sprintf(expected, "\"connect_to\":\"%s\"", id); assert(strstr(api_body, expected));
    pair_answer(id, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    assert(LINK(15).stage == 2 && !LINK(0).stage && linked_slot == 15 && receive_resets[15]);
    assert(count_type('M') == 1);
    wire(&peer_b, token_a, 'A', 77, 0, 0); assert(!receipt_count);
    wire(&peer_a, token_a, 'A', 77, 0, 0);
    assert(receipt_count == 1 && receipt_slot == 15 && receipt_seq == 77 && communication_slot() == NO_PEER);
    old = count_type('A');
    wire(&peer_a, token_a, 'M', 1, "upper receive", 13);
    wire(&peer_a, token_a, 'M', 1, "upper receive", 13);
    assert(received_count == 1 && receive_slot == 15 && seen_before(15, 1) && !seen_before(0, 1));
    assert(count_type('A') == old + 2 && !strcmp(received_text, "upper receive"));
    assert(set_presence(2)); old = count_type('K'); i = sent_count; net_poll();
    assert(count_type('K') == old + 1);
    for (; i < sent_count; ++i)
        if (sent[i].size >= HEADER && sent[i].bytes[3] == 'K') assert(sent[i].bytes[HEADER] == 2);
    net_forget(15);
    assert(!LINK(15).stage && !seen_before(15, 1) && !LINK(0).stage);
    net_close();
}

static void consent_and_block(void)
{
    char old[33];
    uint8_t state = 1;
    /* An unaccepted initiator rings: MATCH repeats its PAIR and nothing links meanwhile. */
    reset(); answer_stun(); default_trust = TRUST_NONE; strcpy(old, instance);
    pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && request_slot == 0 && trust[0] == TRUST_REQUEST && contacts[0].peer.id && connected);
    assert(!LINK(0).stage && pair_slot == NO_PEER && ring_slot == 0 && !strcmp(instance, old));
    next_api(); pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && ring_slot == 0 && !LINK(0).stage && !strcmp(instance, old));
    /* Unanswered for RING_TIME, a new instance releases MATCH; a new attempt rings again. */
    ring_at = (uint16_t)(ticks - RING_TIME + 400u);
    next_api(); pair_answer(id_a, uuid_a, &peer_a); assert(ring_slot == 0);
    ring_at = (uint16_t)(ticks - RING_TIME);
    next_api(); pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && ring_slot == NO_PEER && strcmp(instance, old) && !request_id && gones == 1);
    next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(requests == 2 && ring_slot == 0 && !LINK(0).stage);
    /* ACEPT completes the same ringing PAIR on the next advertise. */
    trust[0] = TRUST_ACCEPTED; next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(requests == 2 && LINK(0).stage == 1 && pair_slot == 0 && ring_slot == NO_PEER);
    net_close();

    /* The initiator gave up: its single 409 peer_cancelled ends the ring, and the row stops asking. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    strcpy(old, instance); notifications = 0; next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.type = MATCH_REPLY_ERROR; api_answer.status = 409;
    answer_api(); assert(!notifications && ring_slot == NO_PEER && !strcmp(instance, old) && gones == 1);
    net_close();

    /* Replying to a ringing request advertises instead of selecting, then sends on the link. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    trust[0] = TRUST_ACCEPTED; strcpy(drafts[0], "hola");
    assert(ring_slot == 0 && net_send_message(0, 1, drafts[0]));
    next_api(); assert(action == ADVERTISE);
    pair_answer(id_a, uuid_a, &peer_a); assert(LINK(0).stage == 1 && pair_slot == 0);
    wire(&peer_a, token_a, 'H', 0, &state, 1); assert(count_type('M') == 1);
    net_cancel_send(); net_close();

    /* Our own SELECT completes; a stranger's PAIR in its place is still a request. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_b);
    strcpy(drafts[0], "hola"); assert(net_send_message(0, 1, drafts[0]));
    next_api(); assert(action == SELECT && select_slot == 0);
    pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && request_slot == 1 && !LINK(1).stage && pair_slot == NO_PEER && ring_slot == 1);
    next_api(); assert(action == SELECT && select_slot == 0);
    pair_answer(id_b, uuid_b, &peer_b);
    assert(requests == 1 && LINK(0).stage == 1 && pair_slot == 0);
    net_cancel_send(); net_close();

    /* Blocked serials persist and stay listed from PEERS, but their PAIR never links or asks. */
    reset(); answer_stun(); peers_answer(id_b);
    assert(contacts[0].peer.id && !saved_set_blocked(contacts[1].serial, 1));
    atomic_failure = 1; assert(!saved_set_blocked(contacts[0].serial, 1) && !saved_is_blocked(id_b)); atomic_failure = 0;
    assert(saved_set_blocked(contacts[0].serial, 1) && saved_is_blocked(id_b) && !memcmp(saved_blocked, "OZB2", 4));
    next_api(); /* A normal lobby request is in flight when this row is blocked. */
    {
        unsigned closes = api_closes;
        Link *link = link_take(0);
        link->stage = 2; link->endpoint = peer_b; memcpy(link->token, token_b, sizeof link->token);
        strcpy(old, instance);
        net_block(0);
        assert(!link->stage && api_closes == closes && phase == 2 && !strcmp(instance, old));
        wire(&peer_b, token_b, 'H', 0, &state, 1);
        assert(!link->stage && !count_type('R'));
        pair_answer(id_b, uuid_b, &peer_b);
        assert(!requests && !LINK(0).stage && pair_slot == NO_PEER);
    }
    memset(contacts, 0, sizeof contacts); favorite_open = 1;
    assert(saved_load_all()); /* Keep BLK readable for rollback of the failed unblock below. */
    assert(saved_ready(1) && saved_is_blocked(id_b) && !saved_is_favorite(id_b));
    next_api(); peers_answer(id_b); assert(contacts[0].peer.id && !strcmp(contacts[0].serial, id_b));
    next_api(); strcpy(old, instance); pair_answer(id_b, uuid_b, &peer_b);
    assert(!requests && !LINK(0).stage && pair_slot == NO_PEER && strcmp(instance, old));
    /* A failed unblock keeps the block in RAM; UNBLCK lets the same device pair again. */
    atomic_failure = 1; assert(!saved_set_blocked(contacts[0].serial, 0) && saved_is_blocked(id_b)); atomic_failure = 0;
    assert(saved_set_blocked(contacts[0].serial, 0) && !saved_is_blocked(id_b));
    next_api(); pair_answer(id_b, uuid_b, &peer_b); assert(LINK(0).stage == 1 && pair_slot == 0);
    net_close();

    /* A blocked device absent from the lobby: its PAIR takes no slot and raises nothing, with
       the lobby empty or with all 16 slots taken (it used to report a full directory). */
    for (unsigned full = 0; full < 2; ++full) {
        char id[17];
        uint8_t n;
        unsigned notices;
        reset(); answer_stun(); assert(saved_set_blocked(id_b, 1));
        for (n = 0; full && n < MAX_CONTACTS; ++n) { sprintf(id, "%016x", n + 1); assert(app_peer(id, "Live", 1) == n); }
        strcpy(old, instance); notices = notifications;
        pair_answer(id_b, uuid_b, &peer_b);
        assert(strcmp(instance, old) && pair_slot == NO_PEER && !requests && !failed_count);
        assert(notifications == notices);
        for (n = 0; n < MAX_CONTACTS; ++n) assert(strcmp(contacts[n].serial, id_b) && !LINK(n).stage);
        assert(full || !contacts[0].peer.id);
        assert(saved_set_blocked(id_b, 0)); net_close();
    }
}

static ReceiveResult transcript_datagram(uint16_t id, const char *text, uint8_t ok)
{
    unsigned calls = receive_calls, acks = count_type('A');
    ReceiveResult r;
    receive_ok = ok;
    wire(&peer_a, token_a, 'M', id, text, strlen(text));
    r.store_attempts = receive_calls - calls;
    r.acks = count_type('A') - acks;
    return r;
}

static uint32_t first_send_session(const char *uuid, const uint8_t *token)
{
    uint8_t state = 1;
    uint32_t first;
    reset(); answer_stun();
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 1;
    strcpy(fake_peers[0].device, id_a); strcpy(fake_peers[0].name, "Ada");
    answer_api(); strcpy(drafts[0], "first");
    assert(net_send_message(0, 1, drafts[0]) && !count_type('M'));
    next_api(); pair_answer(id_a, uuid, &peer_a);
    /* Repeat every local input: only the real pairing token differs. */
    random_state = 0x12345678; ticks = 100;
    wire(&peer_a, token, 'H', 0, &state, 1);
    assert(count_type('M') == 1); first = last_nonce(); assert(first);
    ticks += COMM_RETRY; net_poll();
    assert(count_type('M') == 2 && last_nonce() == first);
    net_cancel_send();
    return first;
}

static void session_pairing(void)
{
    uint32_t first = first_send_session(uuid_a, token_a);
    uint32_t second = first_send_session(uuid_b, token_b);
    uint8_t state = 1;
    assert(first != second);
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state, 1);
    memcpy(peer_session, &first, COMM_SESSION);
    wire(&peer_a, token_a, 'M', 1, "first", 5);
    next_api(); memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_EMPTY; api_answer.status = 200; answer_api();
    next_api(); pair_answer(id_a, uuid_b, &peer_a);
    wire(&peer_a, token_b, 'H', 0, &state, 1);
    memcpy(peer_session, &second, COMM_SESSION);
    wire(&peer_a, token_b, 'M', 1, "first", 5);
    assert(received_count == 2 && count_type('A') == 2);
    random_state = 0;
    assert(random_word() != 0 && random_state != 0);
    net_close();
}

static void forget_during_http(void)
{
    unsigned request;
    uint8_t state = 1;
    Link other;
    for (request = ADVERTISE; request <= COMPLETE; request++) {
        reset(); answer_stun();
        app_peer(id_a, "Ada", 1); app_peer(id_b, "Bruno", 1);
        if (request == SELECT) {
            memset(&api_answer, 0, sizeof api_answer);
            api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; answer_api();
            strcpy(drafts[0], "pending");
            assert(net_send_message(0, 1, drafts[0])); next_api(); net_cancel_send();
        } else if (request == COMPLETE) {
            pair_answer(id_a, uuid_a, &peer_a);
            wire(&peer_a, token_a, 'H', 0, &state, 1); next_api();
        }
        assert(action == request && phase == 2);
        LINK(1).stage = 2; LINK(1).seen = LINK(1).sent = ticks;
        LINK(1).endpoint = peer_b; memcpy(LINK(1).token, token_b, 16);
        other = LINK(1); remember(0, 9); remember(1, 7);
        net_forget(0); memset(&contacts[0], 0, sizeof contacts[0]);
        assert(!LINK(0).stage && !seen_before(0, 9));
        assert(!memcmp(&LINK(1), &other, sizeof other) && seen_before(1, 7) && !seen_before(1, 8) && udp.open);
        assert(pair_slot == NO_PEER && select_slot == NO_PEER && !phase);
        /* A stale successful PAIR cannot recreate the forgotten contact. */
        pair_answer(id_a, uuid_a, &peer_a);
        assert(!contacts[0].peer.id && !LINK(0).stage);
        wire(&peer_a, token_a, 'M', 1, "forgotten", 9);
        assert(!received_count);
        wire(&peer_b, token_b, 'M', 8, "still live", 10);
        assert(received_count == 1 && receive_slot == 1);
        net_close();
    }
    /* Forgetting another contact does not abandon this pairing's completion. */
    reset(); answer_stun(); app_peer(id_a, "Ada", 1);
    pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &state, 1); next_api();
    assert(action == COMPLETE && pair_slot == 1);
    net_forget(0); memset(&contacts[0], 0, sizeof contacts[0]);
    assert(pair_slot == 1 && LINK(1).stage == 2);
    next_api();
    assert(action == COMPLETE && strstr(api_body, uuid_b) && strstr(api_body, "\"connected\":true"));
    net_close();
}

/* ENTER pairs with no message, and what became of the request reaches the requester. */
static void chat_request(void)
{
    char old[33];
    uint8_t state = 1;
    unsigned n;
    uint16_t start;
    /* The request selects like a send, but no message follows the link. */
    reset(); answer_stun(); peers_answer(id_a);
    assert(net_request(0) && wanted == 0 && !due);
    next_api(); assert(action == SELECT && select_slot == 0 && strstr(api_body, "\"connect_to\":\"1111"));
    pair_answer(id_a, uuid_a, &peer_a);
    assert(LINK(0).stage == 1 && pair_slot == 0 && wanted == NO_PEER && !linked && !answers);
    wire(&peer_a, token_a, 'H', 0, &state, 1);
    assert(LINK(0).stage == 2 && linked == 1 && linked_slot == 0 && !count_type('M') && communication_slot() == NO_PEER);
    assert(net_request(0) && wanted == NO_PEER); /* already linked: nothing to ask */
    wire(&peer_a, token_a, 'X', 0, 0, 0); assert(LINK(0).stage == 2 && !answers); /* a live link ignores 'X' */
    /* Its expiry is silent: the request was answered long ago. */
    ticks = (uint16_t)(LINK(0).seen + DEADLINE - 1u); net_poll();
    assert(!LINK(0).stage && !answers);
    net_close(); assert(!net_request(0)); /* no session */

    /* A rejection ends the wait at once and releases MATCH. Repeats and forgeries do nothing. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    pair_answer(id_a, uuid_a, &peer_a); strcpy(old, instance);
    wire(&peer_a, token_b, 'X', 0, 0, 0); assert(LINK(0).stage == 1 && !answers);
    wire(&peer_b, token_a, 'X', 0, 0, 0); assert(LINK(0).stage == 1 && !answers);
    wire(&peer_a, token_a, 'X', 0, 0, 0);
    assert(!LINK(0).stage && pair_slot == NO_PEER && answers == 1 && !strcmp(answer_text, " rejected your request"));
    assert(strcmp(instance, old) && action == ADVERTISE && !linked);
    wire(&peer_a, token_a, 'X', 0, 0, 0); assert(answers == 1);
    net_close();

    /* A send waiting on that link gets its draft back: no further SELECT rings again. */
    reset(); answer_stun(); peers_answer(id_a); strcpy(drafts[0], "hola");
    assert(net_send_message(0, 1, drafts[0])); next_api(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'X', 0, 0, 0);
    assert(communication_slot() == NO_PEER && failed_count == 1 && answers == 1 && !count_type('M'));
    net_close();

    /* N: 'X' goes to the held PAIR's address with its token, repeated, and MATCH is released. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    assert(ring_slot == 0 && !LINK(0).stage); n = sent_count; strcpy(old, instance);
    net_reject(0);
    assert(sent_count == n + 3 && count_type('X') == 3 && sent[n].size == HEADER + 2);
    assert(!memcmp(sent[n].bytes + 4, token_a, 16) && same_endpoint(&sent[n].endpoint, &peer_a));
    assert(!LINK(0).stage && pair_slot == NO_PEER && strcmp(instance, old) && !answers);
    net_close();

    /* MATCH refuses the request: it says so once, and does not retry. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.type = MATCH_REPLY_ERROR; api_answer.status = 409;
    notifications = 0; answer_api();
    assert(answers == 1 && !strcmp(answer_text, " is not available") && wanted == NO_PEER && !notifications);
    assert(!net_hold(0));
    next_api(); assert(action == ADVERTISE);
    assert(!net_hold(0));
    net_close();

    /* Nobody answers: the wait ends at ASK_DEADLINE, not at the live link's DEADLINE. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    pair_answer(id_a, uuid_a, &peer_a);
    ticks = (uint16_t)(LINK(0).seen + DEADLINE - 1u); net_poll();
    assert(LINK(0).stage == 1 && !answers);
    ticks = (uint16_t)(LINK(0).seen + ASK_DEADLINE - 1u); net_poll();
    assert(!LINK(0).stage && answers == 1 && !strcmp(answer_text, " did not answer") && pair_slot == NO_PEER);
    net_close();

    /* Completing a PAIR that someone else opened leaves nobody waiting on a question: a silent
       handshake ends at DEADLINE. An accepted contact first, then the Y to a ringing request. */
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a); start = ticks;
    assert(LINK(0).stage == 1 && pair_slot == 0);
    ticks = (uint16_t)(start + DEADLINE - 2u); net_poll(); assert(LINK(0).stage == 1 && !answers);
    net_poll();
    assert(!LINK(0).stage && answers == 1 && !strcmp(answer_text, " did not answer") && pair_slot == NO_PEER);
    net_close();
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    assert(ring_slot == 0 && !LINK(0).stage);
    trust[0] = TRUST_ACCEPTED; next_api(); pair_answer(id_a, uuid_a, &peer_a); start = ticks;
    assert(LINK(0).stage == 1 && pair_slot == 0);
    ticks = (uint16_t)(start + DEADLINE - 2u); net_poll(); assert(LINK(0).stage == 1 && !answers);
    net_poll();
    assert(!LINK(0).stage && answers == 1 && !strcmp(answer_text, " did not answer") && pair_slot == NO_PEER);
    net_close();
    /* A message to an accepted contact opens its PAIR with a SELECT as well: the other end may
       have restarted and be ringing, so it keeps ASK_DEADLINE. */
    reset(); answer_stun(); peers_answer(id_a); strcpy(drafts[0], "hola");
    assert(net_send_message(0, 1, drafts[0])); next_api(); pair_answer(id_a, uuid_a, &peer_a);
    ticks = (uint16_t)(LINK(0).seen + DEADLINE); net_poll(); assert(LINK(0).stage == 1);
    net_close();

    /* One request at a time; forgetting it or a failed round drops it. */
    reset(); answer_stun(); peers_answer(id_a); app_peer(id_b, "Bruno", 1);
    assert(net_request(0) && !net_request(1) && net_request(0) && wanted == 0);
    contacts[1].peer.online = 0; net_forget(0); assert(wanted == NO_PEER && !net_request(1));
    contacts[1].peer.online = 1; assert(net_request(1) && wanted == 1);
    fail(NET_EVENT_MATCH_RETRY); assert(wanted == NO_PEER);
    net_close();
}

static void error_answer(uint16_t status)
{
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_ERROR; api_answer.status = status; answer_api();
}

/* ENTER always learns what became of its request, and only the end of a PAIR ends its ring. */
static void request_outcomes(void)
{
    char old[33];
    unsigned i, n;
    /* A list or a failing MATCH instead of a PAIR: told once, not retried. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    peers_answer(id_a); assert(wanted == NO_PEER && answers == 1 && !notifications);
    net_close();
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    error_answer(503); assert(wanted == NO_PEER && answers == 1 && !notifications);
    net_close();
    /* A failure already told stays quiet, unless a request falls with it. */
    reset(); notified = 1; fail(NET_EVENT_MATCH_RETRY); assert(!notifications);
    wanted = 0; fail(NET_EVENT_STUN_RETRY); assert(notifications == 1 && !strcmp(notification, "No STUN reply; retrying") && wanted == NO_PEER);
    net_close();

    /* Crossed ENTERs: the peer's PAIR is the one asked for, not a request to answer. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_a); next_api();
    assert(action == ADVERTISE && net_request(0));
    pair_answer(id_a, uuid_a, &peer_a);
    assert(!requests && LINK(0).stage == 1 && pair_slot == 0 && wanted == NO_PEER);
    net_close();

    /* Another contact rings: MATCH returns that PAIR to our SELECT, which stands and retries;
       a refusal is told and the ring goes on. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_a); next_api();
    pair_answer(id_b, uuid_b, &peer_b); assert(requests == 1 && ring_slot == 1);
    assert(net_request(0)); next_api(); assert(action == SELECT && select_slot == 0);
    pair_answer(id_b, uuid_b, &peer_b);
    assert(wanted == 0 && !answers && ring_slot == 1 && requests == 1 && !gones);
    next_api(); assert(action == SELECT); error_answer(409);
    assert(wanted == NO_PEER && answers == 1 && ring_slot == 1 && !gones && trust[1] == TRUST_REQUEST);
    net_close(); assert(ring_slot == NO_PEER && gones == 1 && trust[1] == TRUST_NONE); /* no session, no ring */

    /* While another contact rings, a refused SELECT for our send returns the draft at once;
       the ring and its instance stay, and the next request advertises. A stale refusal is quiet. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_a); next_api();
    pair_answer(id_b, uuid_b, &peer_b); assert(ring_slot == 1); strcpy(old, instance);
    strcpy(drafts[0], "hola"); assert(net_send_message(0, 1, drafts[0]));
    next_api(); assert(action == SELECT && select_slot == 0); error_answer(409);
    assert(failed_count == 1 && !strcmp(failed_reason, "Contact busy; draft kept") && communication_slot() == NO_PEER);
    assert(ring_slot == 1 && !gones && !notifications && !strcmp(instance, old));
    assert(net_send_message(0, 2, drafts[0])); next_api(); assert(action == SELECT);
    net_cancel_send(); error_answer(409);
    assert(failed_count == 1 && ring_slot == 1 && !gones && !notifications && !strcmp(instance, old));
    next_api(); assert(action == ADVERTISE);
    net_close();

    /* No MATCH reply twice: the new instance releases the ringing PAIR, so the row stops asking. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_b, uuid_b, &peer_b);
    assert(ring_slot == 0); next_api(); strcpy(old, instance);
    for (i = 0; i < 2; ++i) { api_result = -1; net_poll(); for (n = 0; n < 50; ++n) net_poll(); }
    assert(strcmp(instance, old) && ring_slot == NO_PEER && gones == 1 && trust[0] == TRUST_NONE);
    net_close();

    /* A failing MATCH says nothing about the ring, and one 503 shows no notice; a plain list
       means the PAIR is gone. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    next_api(); error_answer(503);
    assert(ring_slot == 0 && !gones && trust[0] == TRUST_REQUEST && !notifications);
    next_api(); peers_answer(id_b);
    assert(ring_slot == NO_PEER && gones == 1 && trust[0] == TRUST_NONE);
    /* A new attempt asks again. */
    next_api(); pair_answer(id_a, uuid_b, &peer_a); assert(requests == 2 && ring_slot == 0);
    /* Accepted in time: the ring ends in a link and nothing expires. */
    trust[0] = TRUST_ACCEPTED; next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(LINK(0).stage == 1 && gones == 1);
    net_close();

    /* FORGET or BLOCK of another contact leaves the ring and its instance alone. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_a); next_api();
    pair_answer(id_b, uuid_b, &peer_b); strcpy(old, instance);
    net_forget(0); assert(ring_slot == 1 && !strcmp(instance, old));
    next_api(); pair_answer(id_b, uuid_b, &peer_b); assert(ring_slot == 1 && requests == 1);
    net_block(1); assert(ring_slot == NO_PEER && strcmp(instance, old) && !gones);
    net_close();
}

/* A peer that completed first and re-registered makes MATCH refuse our COMPLETE: the link stays, quietly. */
/* Two contacts: the new state reaches each endpoint in a 'K' of its own poll (T-36).
   net_set_state waits for no frame; after the main loop's frame neither does the poll,
   and without one a new destination still waits (the stub's gate checks every send). */
static void state_broadcast(void)
{
    unsigned n, before;
    reset(); answer_stun();
    LINK(0).stage = 2; LINK(1).stage = 2;
    LINK(0).endpoint = peer_a; LINK(1).endpoint = peer_b;
    memcpy(LINK(0).token, token_a, 16); memcpy(LINK(1).token, token_b, 16);
    n = sent_count; before = frames;
    assert(set_presence(1) && sent_count == n && frames == before);
    frame_wait(); before = frames; net_poll();
    assert(sent_count == n + 1 && frames == before && sent[n].bytes[3] == 'K' && sent[n].bytes[HEADER] == 1);
    assert(!memcmp(sent[n].bytes + 4, token_a, 16) && same_endpoint(&sent[n].endpoint, &peer_a));
    frame_wait(); before = frames; net_poll();
    assert(sent_count == n + 2 && frames == before && sent[n + 1].bytes[3] == 'K' && sent[n + 1].bytes[HEADER] == 1);
    assert(!memcmp(sent[n + 1].bytes + 4, token_b, 16) && same_endpoint(&sent[n + 1].endpoint, &peer_b));
    assert(set_presence(2)); before = frames; net_poll(); /* right after the send to B */
    assert(sent_count == n + 3 && frames == before + 1 && same_endpoint(&sent[n + 2].endpoint, &peer_a));
    frame_wait(); net_poll(); frame_wait(); net_poll();
    assert(sent_count == n + 4 && sent[n + 3].bytes[HEADER] == 2); /* B hears it once, then nothing is due */
    /* A-1: in-place endpoint update in handle_reply after an 'H' send in the same frame still waits before net_reject. */
    default_trust = TRUST_NONE;
    trust[0] = TRUST_NONE;
    LINK(0).stage = 1; LINK(0).seen = ticks; LINK(0).sent = ticks - COMM_RETRY; LINK(0).endpoint = peer_a;
    phase = 2; action = ADVERTISE; pair_id[0] = 0;
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PAIR; api_answer.status = 200;
    strcpy(api_answer.device, id_a); strcpy(api_answer.name, "0|Ada");
    strcpy(api_answer.u.pair.connection, uuid_b); api_answer.u.pair.address = peer_b;
    api_result = 1;
    frame_wait(); before = frames; n = sent_count;
    net_poll();
    assert(sent_count == n + 1 && frames == before && sent[n].bytes[3] == 'H' && same_endpoint(&sent[n].endpoint, &peer_a));
    assert(ring_slot == 0 && trust[0] == TRUST_REQUEST && same_endpoint(&LINK(0).endpoint, &peer_b));
    net_reject(0);
    assert(frames == before + 1 && sent_count == n + 4 && sent[n + 1].bytes[3] == 'X' && same_endpoint(&sent[n + 1].endpoint, &peer_b));
    default_trust = TRUST_ACCEPTED;
    net_close();
}

static void complete_recovery(void)
{
    uint8_t error, state = 1;
    for (error = 0; error < 2; ++error) {
        reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
        wire(&peer_a, token_a, 'H', 0, &state, 1); next_api();
        assert(action == COMPLETE); app_lobby_phase(LOBBY_RETRYING);
        api_answer.status = error ? 503 : 204;
        api_answer.type = error ? MATCH_REPLY_ERROR : MATCH_REPLY_EMPTY; answer_api();
        assert(connected && LINK(0).stage == 2 && !udp_closes);
        assert(lobby_state == (error ? LOBBY_RETRYING : LOBBY_READY));
        net_close();
    }
}

static void complete_refused(void)
{
    uint8_t state = 1; char old[65];
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state, 1); next_api();
    assert(action == COMPLETE && pair_slot == 0);
    strcpy(old, instance); notifications = 0;
    memset(&api_answer, 0, sizeof api_answer); api_answer.type = MATCH_REPLY_ERROR; api_answer.status = 409;
    answer_api();
    assert(!notifications && pair_slot == NO_PEER && LINK(0).stage == 2 && strcmp(instance, old));
    next_api(); assert(action == ADVERTISE && !strstr(api_body, "\"connected\":true"));
    net_close();
}

/* DISCNT: each live link hears 'Q' twice, then MATCH gets {"leave":true}. A 'Q' from a live
   link takes it down and its contact offline at once; with the wrong token it is ignored. */
static void leave_and_quit(void)
{
    uint8_t state_byte = 1;
    unsigned n, request;
    reset(); answer_stun();
    LINK(0).stage = 2; LINK(0).seen = LINK(0).sent = ticks; LINK(0).endpoint = peer_a; memcpy(LINK(0).token, token_a, 16);
    LINK(1).stage = 2; LINK(1).seen = LINK(1).sent = ticks; LINK(1).endpoint = peer_b; memcpy(LINK(1).token, token_b, 16);
    contacts[0].peer.online = contacts[1].peer.online = 1;
    wire(&peer_a, token_b, 'Q', 0, &state_byte, 1);
    assert(LINK(0).stage == 2 && LINK(1).stage == 2 && contacts[1].peer.online);
    wire(&peer_b, token_b, 'Q', 0, &state_byte, 1);
    assert(!LINK(1).stage && !contacts[1].peer.online && LINK(0).stage == 2 && contacts[0].peer.online);
    n = count_type('Q'); request = api_request;
    net_close();
    assert(count_type('Q') == n + 2 && !LINK(0).stage);
    assert(strstr(api_body, "\"leave\":true}") && strstr(api_body, serial) && !strstr(api_body, "\"name\""));
    assert(api_request == request + 1);
    n = count_type('Q'); request = api_request;
    net_close(); /* closed: nothing more is sent */
    assert(count_type('Q') == n && api_request == request);
}

/* As chat_request: contact 0 listed, asked for and paired, its 'H' carrying these two bytes. */
static void request_link(const char *control)
{
    next_api(); peers_answer(id_a); assert(net_request(0)); next_api();
    pair_answer(id_a, uuid_a, &peer_a); wire(&peer_a, token_a, 'H', 0, control, 2);
    assert(LINK(0).stage == 2);
}

/* Every control carries the sender's favourite byte after the state. The first one a link hears
   sets the stored value quietly; from then on each step from 0 to 1 tells the user. */
static void favorite_byte(void)
{
    unsigned n;
    reset(); answer_stun();
    LINK(0).stage = 2; LINK(0).seen = ticks; LINK(0).endpoint = peer_a; memcpy(LINK(0).token, token_a, 16);
    contacts[0].peer.favorite = 1; LINK(0).sent = ticks - 249u; n = sent_count; net_poll();
    assert(sent_count == n + 1 && sent[n].bytes[3] == 'K' && sent[n].size == HEADER + 2 && sent[n].bytes[HEADER + 1] == 1);
    contacts[0].peer.favorite = 0; LINK(0).sent = ticks - 249u; n = sent_count; net_poll();
    assert(sent_count == n + 1 && sent[n].bytes[3] == 'K' && sent[n].size == HEADER + 2 && !sent[n].bytes[HEADER + 1]);

    wire(&peer_a, token_a, 'K', 0, "\1\0", 2); assert(LINK(0).peer_fav == 1 && !answers);
    /* Points 1 and 3: the 'O' of a joined datagram and a control with no byte (an older client)
       keep the value. This client's own 'K' leaves a 1 in that byte first: only the size guards it. */
    wire(&peer_a, token_a, 'K', 0, "\1OZ1", 4);
    contacts[0].peer.favorite = 1; LINK(0).sent = ticks - 249u; net_poll(); assert(packet[HEADER + 1] == 1);
    wire(&peer_a, token_a, 'K', 0, "\1", 1);
    assert(LINK(0).peer_fav == 1 && !answers);
    wire(&peer_a, token_a, 'K', 0, "\1\1", 2);
    assert(LINK(0).peer_fav == 2 && answers == 1 && !strcmp(answer_text, " added you to favourites"));
    /* Removing the favourite is silent; adding it again tells again. */
    wire(&peer_a, token_a, 'K', 0, "\1\0", 2); assert(LINK(0).peer_fav == 1 && answers == 1);
    wire(&peer_a, token_a, 'K', 0, "\1\1", 2); assert(answers == 2);

    /* 'X' and 'Q' carry the byte too. */
    n = sent_count; net_reject(0);
    assert(count_type('X') == 3 && sent[n].size == HEADER + 2 && sent[n].bytes[HEADER + 1] == 1);
    LINK(0).stage = 2; LINK(0).seen = LINK(0).sent = ticks; LINK(0).endpoint = peer_a; memcpy(LINK(0).token, token_a, 16);
    n = sent_count; net_close();
    assert(count_type('Q') == 2 && sent[n].bytes[3] == 'Q' && sent[n].size == HEADER + 2 && sent[n].bytes[HEADER + 1] == 1);
    app_link_event(0, NET_EVENT_PEER_CLOSED); assert(!strcmp(answer_text, " closed the chat"));

    /* Point 2: a link that drops and pairs again starts unknown, so its first byte never tells,
       also when the dropped one ended at "not a favourite". */
    reset(); answer_stun();
    request_link("\1\1"); assert(LINK(0).peer_fav == 2);
    wire(&peer_a, token_a, 'Q', 0, "\1\1", 2); assert(!LINK(0).stage);
    request_link("\1\1"); assert(!answers);
    wire(&peer_a, token_a, 'K', 0, "\1\0", 2); wire(&peer_a, token_a, 'Q', 0, "\1\0", 2);
    request_link("\1\1"); assert(LINK(0).peer_fav == 2 && !answers);
    net_close();

    /* A new PAIR over a link still live is a new link too: its first byte never tells. */
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, "\1\0", 2); assert(LINK(0).stage == 2 && LINK(0).peer_fav == 1);
    next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 200; api_answer.type = MATCH_REPLY_EMPTY;
    answer_api(); next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(LINK(0).stage == 1 && !LINK(0).peer_fav);
    wire(&peer_a, token_b, 'H', 0, "\1\1", 2);
    assert(LINK(0).stage == 2 && LINK(0).peer_fav == 2 && !answers);
    net_close();
}

static void close_packet(void)
{
    unsigned n, resets, branch;
    for (branch = 0; branch < 3; ++branch) {
        reset(); answer_stun(); request_link("\1\0");
        pair_slot = branch == 2 ? 0 : NO_PEER;
        n = sent_count;
        if (branch) net_block(0); else net_forget(0);
        assert(sent_count == n + 3 && !link_at(0)->stage);
        for (; n < sent_count; ++n)
            assert(sent[n].bytes[3] == 'C' && same_endpoint(&sent[n].endpoint, &peer_a) &&
                   !memcmp(sent[n].bytes + 4, token_a, 16));
    }

    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'C', 0, 0, 0);
    assert(LINK(0).stage == 1 && !answers);
    net_forget(0); assert(!count_type('C'));

    reset(); answer_stun(); request_link("\1\0");
    wire(&peer_a, token_b, 'C', 0, 0, 0);
    assert(LINK(0).stage == 2 && !answers);
    assert(net_send_message(0, 1, "pending")); net_poll();
    resets = receive_resets[0];
    wire(&peer_a, token_a, 'C', 0, 0, 0);
    assert(!LINK(0).stage && contacts[0].peer.online && receive_resets[0] == resets + 1);
    assert(communication_slot() == NO_PEER && failed_count == 1);
    assert(answers == 1 && !strcmp(answer_text, " closed the chat"));
    wire(&peer_a, token_a, 'C', 0, 0, 0); assert(answers == 1);
    assert(net_send_message(0, 2, "again") && communication_slot() == 0);
    net_close();
}

static void prerelease_regressions(void)
{
    char old[65];
    uint8_t state_byte = 1;
    unsigned n;

    /* A-01: forgetting another contact preserves outgoing PAIR (pair_slot) and MATCH instance. */
    reset(); answer_stun();
    app_peer(id_a, "Ada", 1); app_peer(id_b, "Bruno", 1);
    pair_answer(id_b, uuid_b, &peer_b);
    assert(pair_slot == 1 && LINK(1).stage == 1);
    strcpy(old, instance);
    net_forget(0);
    assert(pair_slot == 1 && LINK(1).stage == 1 && !strcmp(instance, old));
    net_forget(1);
    assert(pair_slot == NO_PEER && strcmp(instance, old));
    net_close();

    /* A-05: 'M' arriving at stage 1 is ignored until 'R' completes the handshake. */
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    assert(LINK(0).stage == 1);
    wire(&peer_a, token_a, 'M', 1, "early", 5);
    assert(!received_count && !count_type('A') && LINK(0).stage == 1);
    wire(&peer_a, token_a, 'R', 0, &state_byte, 1);
    assert(LINK(0).stage == 2);
    wire(&peer_a, token_a, 'M', 1, "early", 5);
    assert(received_count == 1 && !strcmp(received_text, "early") && count_type('A') == 1);
    net_close();

    /* A-10: ASK_DEADLINE timeout keeps an online lobby contact online; DEADLINE drops a live link offline. */
    reset(); answer_stun(); peers_answer(id_a);
    assert(contacts[0].peer.online && net_request(0));
    next_api(); pair_answer(id_a, uuid_a, &peer_a);
    assert(LINK(0).stage == 1 && contacts[0].peer.online);
    ticks = (uint16_t)(LINK(0).seen + ASK_DEADLINE - 1u); net_poll();
    assert(!LINK(0).stage && answers == 1 && !strcmp(answer_text, " did not answer") && contacts[0].peer.online);
    next_api(); peers_answer(id_a);
    next_api(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    assert(LINK(0).stage == 2 && contacts[0].peer.online);
    ticks = (uint16_t)(LINK(0).seen + DEADLINE - 1u); net_poll();
    assert(!LINK(0).stage && !contacts[0].peer.online);
    net_close();

    /* A-14.5: net_reject(NO_PEER / >= MAX_CONTACTS) is a safe no-op without link_at(255) aliasing. */
    reset(); answer_stun(); default_trust = TRUST_NONE;
    pair_answer(id_a, uuid_a, &peer_a);
    assert(ring_slot == 0 && !LINK(0).stage);
    n = sent_count; strcpy(old, instance);
    net_reject(NO_PEER);
    net_reject(MAX_CONTACTS);
    assert(sent_count == n && !count_type('X') && ring_slot == 0 && !strcmp(instance, old));
    for (n = 0; n < LINKS; ++n) assert(!links[n].stage || links[n].owner);
    default_trust = TRUST_ACCEPTED;
    net_close();
}

int main(void)
{
    uint8_t response[48], bad_token[16], state_byte = 1;
    unsigned i, n, old, old_failed;
    char expected[384], retry_body[384], retry_instance[65];
    uint16_t retry_request;
    struct spxudp_endpoint wrong = {{203,0,113,99}, 55555, 0};
    reset();
    stun_response(response);
    queue(response, 32, &wrong); net_poll(); assert(!api_starts);
    response[8] ^= 1;
    queue(response, 32, &stun); net_poll(); assert(!api_starts);
    response[8] ^= 1;
    queue(response, 31, &stun); net_poll(); assert(!api_starts);
    response[26] = 0x21; response[27] = 0x12;
    queue(response, 32, &stun); net_poll(); assert(!api_starts);
    stun_response(response); queue(response, 32, &stun);
    for (i = 0; i < 36; ++i) net_poll_peers();
    assert(!api_starts); /* STUN was received during a sweep. TLS waits for the gap. */
    net_poll();
    assert(api_starts == 1 && !udp_closes && udp_opens == 1);
    sprintf(expected, "{\"service\":\"%s\",\"device\":\"abcdef0123456789\",\"name\":\"0|%s\",\"transport\":\"udp\",\"address\":{\"ip\":\"198.51.100.7\",\"port\":54321}}", OUIJA_SERVICE, expected_name);
    assert(!strcmp(api_body, expected) && api_request == 1 && strlen(api_instance) == 32);
    for (i = 0; i < 32; ++i) assert(hex_value(api_instance[i]) < 16);

    /* NTP shares the persistent descriptor, and validates source and nonce. */
    memset(response, 0, sizeof response); response[0] = 0x24; response[1] = 1;
    memcpy(response + 24, clock_cookie, 8);
    n = 2208988800u + 43200u;
    response[40] = (uint8_t)(n >> 24); response[41] = (uint8_t)(n >> 16);
    response[42] = (uint8_t)(n >> 8); response[43] = (uint8_t)n;
    queue(response, 48, &wrong); net_poll(); assert(!times);
    response[24] ^= 1;
    queue(response, 48, &ntp); net_poll(); assert(!times);
    response[24] ^= 1; response[1] = 16;
    queue(response, 48, &ntp); net_poll(); assert(!times);
    response[1] = 1; response[0] = 0xe4;
    queue(response, 48, &ntp); net_poll(); assert(!times);
    response[0] = 0x24;
    queue(response, 48, &ntp); net_poll();
    assert(times == 1 && time_h == (unsigned)(12 + OUIJA_UTC_OFFSET / 60) % 24 && !time_m && !time_s);

    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 2;
    strcpy(fake_peers[0].device, id_a); strcpy(fake_peers[0].name, "1|Ada");
    strcpy(fake_peers[1].device, id_b); strcpy(fake_peers[1].name, "2|Bruno");
    answer_api();
    assert(connected && ready_count == 1 && !strcmp(contacts[0].peer.name, "Ada") && contacts[1].peer.state == 2);
    /* A fresh STUN answer is reused: the next request goes out with no STUN datagram. */
    assert(stun_fresh && elapsed(stun_at) < STUN_EVERY);
    {
        unsigned stuns = 0, i;
        uint16_t before = api_request;
        for (i = sent_count; api_request == before; ) net_poll();
        for (; i < sent_count; ++i) stuns += same_endpoint(&sent[i].endpoint, &stun);
        assert(!stuns && phase == 2);
        answer_api();
        ticks = (uint16_t)(stun_at + STUN_EVERY); /* stale: the next request asks STUN first */
    }
    strcpy(drafts[0], "Hello A");
    assert(net_send_message(0, 7, drafts[0]));
    while (phase != 1) net_poll();
    /* Cancel after choosing the target, while STUN is still outstanding. */
    net_cancel_send(); answer_stun();
    assert(strstr(api_body, "\"connect_to\":\"1111111111111111\"") && !strstr(api_body, "Bruno"));
    pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    assert(count_type('R') == 1 && contacts[0].peer.online);
    assert(net_send_message(0, 8, drafts[0])); net_poll();
    assert(count_type('M') == 1);
    memcpy(bad_token, token_a, 16); bad_token[3] ^= 1;
    wire(&wrong, token_a, 'A', 8, 0, 0);
    wire(&peer_a, bad_token, 'A', 8, 0, 0);
    wire(&peer_a, token_a, 'A', 7, 0, 0);
    assert(!receipt_count);
    /* RECVFROM may join the datagrams queued behind this one: the first still counts. */
    wire(&peer_a, token_a, 'A', 8, "OZ1K", 4);
    assert(receipt_count == 1 && !receipt_slot && receipt_seq == 8);
    wire(&peer_a, token_a, 'A', 8, 0, 0); assert(receipt_count == 1);
    wire(&peer_a, token_a, 'K', 0, "\2OZ1A", 5); assert(contacts[0].peer.state == 2);

    old = count_type('A');
    wire(&peer_a, token_a, 'M', 10, "incoming", 8);
    assert(received_count == 1 && receive_calls == 1 && !receive_slot && receive_seq == 10);
    assert(!strcmp(received_text, "incoming") && count_type('A') == old + 1);
    wire(&peer_a, token_a, 'M', 10, "incoming", 8);
    wire(&peer_a, token_a, 'M', 9, "old", 3);
    assert(received_count == 1 && receive_calls == 1 && count_type('A') == old + 3);
    receive_ok = 0; old = count_type('A');
    wire(&peer_a, token_a, 'M', 11, "storage failure", 15);
    assert(received_count == 1 && count_type('A') == old);
    receive_ok = 1;
    wire(&peer_a, token_a, 'M', 11, "storage failure", 15);
    assert(received_count == 2 && count_type('A') == old + 1);

    /* Complete and reannounce without closing the peer UDP descriptor. */
    next_api(); assert(strstr(api_body, "\"connected\":true") && strstr(api_body, uuid_a));
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 200; api_answer.type = MATCH_REPLY_EMPTY;
    answer_api(); next_api(); assert(strstr(api_body, "\"name\":\"0|"));
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 1;
    strcpy(fake_peers[0].device, id_b); strcpy(fake_peers[0].name, "2|Bruno"); answer_api();
    assert(udp_opens == 1 && !udp_closes && contacts[0].peer.online);
    strcpy(drafts[1], "Hello B");
    assert(net_send_message(1, 9, drafts[1])); next_api();
    assert(strstr(api_body, "\"connect_to\":\"2222222222222222\""));
    pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &state_byte, 1);
    wire(&peer_a, token_a, 'A', 9, 0, 0); assert(receipt_count == 1);
    wire(&peer_b, token_b, 'A', 9, 0, 0); assert(receipt_count == 2 && receipt_slot == 1);
    old = count_type('K');
    assert(set_presence(2)); net_poll(); net_poll(); /* one 'K' per poll carries the state */
    assert(count_type('K') == old + 2 && sent[sent_count - 1].bytes[HEADER] == 2 && !count_type('P'));

    /* A stale background reply must leave a ready conversation's send alive. */
    next_api();
    assert(net_send_message(0, 12, drafts[0]));
    old_failed = failed_count;
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 409; api_answer.type = MATCH_REPLY_ERROR;
    answer_api(); assert(failed_count == old_failed);
    old = count_type('M');
    for (i = 0; i < 26; ++i) net_poll();
    assert(count_type('M') > old);
    wire(&peer_a, token_a, 'A', 12, 0, 0); assert(receipt_count == 3 && !receipt_slot);
    assert(!udp_closes);

    assert(saved_set_favorite(contacts[0].serial, 1) && saved_is_favorite(id_a));
    favorite_open = 1; /* A failed replacement reads back the FAV just written. */
    atomic_failure = 1;
    assert(!saved_set_favorite(contacts[1].serial, 1) && !saved_is_favorite(id_b) && saved_is_favorite(id_a));
    assert(!saved_set_favorite(contacts[0].serial, 0) && saved_is_favorite(id_a));
    atomic_failure = 0;
    assert(saved_set_favorite(contacts[0].serial, 0) && !saved_is_favorite(id_a));
    favorite_open = 0; /* The following load simulates a fresh, empty slot. */
    /* Unknown file state (slot 0 unavailable at load) never overwrites the file. */
    slot_failure = 1; assert(!saved_load_all()); slot_failure = 0;
    assert(!saved_set_favorite(contacts[0].serial, 1) && !saved_is_favorite(id_a));
    assert(saved_load_all()); assert(saved_set_favorite(contacts[0].serial, 1) && saved_set_favorite(contacts[0].serial, 0));
    net_close(); assert(udp_closes == 1);

    /* An interrupted HTTPS request retries exactly the same instance/id/body. */
    reset(); answer_stun();
    strcpy(retry_body, api_body); strcpy(retry_instance, api_instance); retry_request = api_request;
    api_result = -1; net_poll(); old = api_starts;
    for (i = 0; i < 50; ++i) net_poll();
    assert(api_starts == old + 1 && !strcmp(api_body, retry_body) && !strcmp(api_instance, retry_instance) && api_request == retry_request);
    assert(!udp_closes);
    net_close();

    /* Same device/frame seed, fresh public UDP port: distinct API instance. */
    reset(); answer_stun(); strcpy(retry_instance, api_instance); net_close();
    reset(); mapped_port = 54322; answer_stun();
    assert(strcmp(api_instance, retry_instance) && strstr(api_body, "\"port\":54322"));
    net_close();
    if (!OUIJA_NAME[0]) {
        match_name_failure = 1; expected_name = "abcdef012345";
        reset(); answer_stun();
        assert(strstr(api_body, "\"name\":\"0|abcdef012345\""));
        memset(&api_answer, 0, sizeof api_answer);
        api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200;
        answer_api(); assert(connected);
        net_close();
        match_name_failure = 0; expected_name = "Cart__!__123";
    }

    /* Re-pairing the same endpoint changes the session nonce. Old ACKs lose. */
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    wire(&peer_a, token_a, 'M', 21, "retry across repair", 19);
    assert(received_count == 1 && receive_calls == 1);
    strcpy(drafts[0], "session replacement");
    assert(net_send_message(0, 21, drafts[0])); net_poll();
    next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 200; api_answer.type = MATCH_REPLY_EMPTY;
    answer_api(); next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(receive_resets[0] == 2);
    wire(&peer_a, token_a, 'A', 21, 0, 0);
    assert(!receipt_count);
    wire(&peer_a, token_b, 'H', 0, &state_byte, 1);
    old = count_type('A');
    wire(&peer_a, token_b, 'M', 21, "retry across repair", 19);
    assert(received_count == 1 && receive_calls == 1 && count_type('A') == old + 1);
    wire(&peer_a, token_b, 'A', 21, 0, 0);
    assert(receipt_count == 1 && !receipt_slot && receipt_seq == 21);
    /* IDs are global across contacts; a live peer can see a large valid gap. */
    wire(&peer_a, token_b, 'M', 32770, "after other chats", 17);
    assert(received_count == 2 && receive_seq == 32770);
    next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 200; api_answer.type = MATCH_REPLY_EMPTY;
    answer_api(); next_api(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    /* Same session: an id below the last delivery is a stale retry, ACK only.
       A restarted peer reuses ids and even texts under a new session: deliver each. */
    old = count_type('A');
    wire(&peer_a, token_a, 'M', 1, "first", 5);
    assert(received_count == 2 && count_type('A') == old + 1);
    peer_session[0] = 2; old = count_type('A');
    wire(&peer_a, token_a, 'M', 1, "first", 5);
    assert(received_count == 3 && receive_seq == 1 && count_type('A') == old + 1);
    peer_session[0] = 3; old = count_type('A');
    wire(&peer_a, token_a, 'M', 1, "first", 5);
    assert(received_count == 4 && count_type('A') == old + 1);
    /* Our own reconnect keeps the record: the peer's unacknowledged retry is not shown twice. */
    net_close(); start_session(); answer_stun(); pair_answer(id_a, uuid_b, &peer_a);
    wire(&peer_a, token_b, 'H', 0, &state_byte, 1);
    old = count_type('A');
    wire(&peer_a, token_b, 'M', 1, "first", 5);
    assert(received_count == 4 && count_type('A') == old + 1);
    wire(&peer_a, token_b, 'M', 2, "second", 6);
    assert(received_count == 5 && receive_seq == 2);
    net_close();

    /* A cancelled SELECT's late 409 cannot cancel the next contact's send. */
    reset(); answer_stun();
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 2;
    strcpy(fake_peers[0].device, id_a); strcpy(fake_peers[0].name, "Ada");
    strcpy(fake_peers[1].device, id_b); strcpy(fake_peers[1].name, "Bruno");
    answer_api();
    strcpy(drafts[0], "cancel A"); strcpy(drafts[1], "send B");
    assert(net_send_message(0, 1, drafts[0])); next_api();
    assert(strstr(api_body, "\"connect_to\":\"1111111111111111\""));
    net_cancel_send(); assert(net_send_message(1, 2, drafts[1]));
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 409; api_answer.type = MATCH_REPLY_ERROR;
    answer_api(); assert(!failed_count);
    next_api(); assert(strstr(api_body, "\"connect_to\":\"2222222222222222\""));
    /* 409 before any UDP send marks the send failed without a duplicate MATCH notification. */
    notifications = 0; notification[0] = 0;
    answer_api();
    assert(failed_count == 1 && !strcmp(failed_reason, "Contact busy; draft kept"));
    assert(!notifications && communication_slot() == NO_PEER);
    /* Once 'M' went on the wire, link expiry + SELECT 409 must not claim known failure (!). */
    next_api(); pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &state_byte, 1);
    next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 500; api_answer.type = MATCH_REPLY_ERROR;
    strcpy(retry_instance, api_instance);
    answer_api();
    assert(pair_slot == NO_PEER && strcmp(instance, retry_instance));
    assert(net_send_message(1, 3, drafts[1])); net_poll();
    assert(count_type('M') == 1 && communication_on_wire() == 1);
    ticks = (uint16_t)(LINK(1).seen + DEADLINE - 1u); net_poll();
    assert(!LINK(1).stage);
    next_api(); assert(action == SELECT);
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 409; api_answer.type = MATCH_REPLY_ERROR;
    answer_api();
    assert(failed_count == 1 && communication_slot() == 1);
    /* Rejected PAIR rotates instance and throttles repeated failure notifications. */
    net_cancel_send(); next_api();
    /* MATCH 503/429 bursts: the first FAIL_SILENT - 1 failures in a row wait longer and stay quiet. */
    strcpy(retry_instance, api_instance); notifications = 0; notified = 0; failures = 0;
    for (unsigned quiet = 1; quiet < FAIL_SILENT; ++quiet) {
        pair_answer("abcdef0123456789", uuid_a, &peer_a);
        assert(!notifications && !notified && failures == quiet && due == POLL * quiet);
        next_api();
    }
    pair_answer("abcdef0123456789", uuid_a, &peer_a);
    assert(notifications == 1 && notified == 1 && strcmp(instance, retry_instance));
    next_api();
    pair_answer("abcdef0123456789", uuid_a, &peer_a);
    assert(notifications == 1);
    net_close();
    close_during_send_idle();
    socket_lost_during_send_idle();
    chat_during_send_idle();
    acknowledged_send_only();
    lobby_lifecycle();
    invalid_message_bytes();
    rebuilt_retry();
    live_alias();
    expiry_during_http();
    saved_lists_gate_network();
    listed_peers();
    consent_and_block();
    session_pairing();
    forget_during_http();
    complete_recovery();
    complete_refused();
    state_broadcast();
    leave_and_quit();
    favorite_byte();
    close_packet();
    chat_request();
    request_outcomes();
    prerelease_regressions();
    reset(); answer_stun(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    run_receive_transcript(transcript_datagram);
    net_close();
    /* COMPLETE is the longest JSON request, even with the longest IPv4 text and port. */
    memset(public_address.ip4be, 255, sizeof public_address.ip4be);
    public_address.port = 65535;
    strcpy(pair_id, uuid_b);
    action = COMPLETE; assert(send_request() == 0);
    assert(strlen(api_body) + 1 == 159u + sizeof(OUIJA_SERVICE));
    assert(strstr(api_body, "\"255.255.255.255\",\"port\":65535}}"));
    puts("MATCH/STUN/UDP network boundary PASS");
    return 0;
}
