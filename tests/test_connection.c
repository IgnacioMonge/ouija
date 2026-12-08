/* Separate-TU black-box test for net.c with scripted cartridge/MATCH/directory/protocol ports. */
#include "net.h"
#include "communication.h"
#include "peer_directory.h"
#include "session_events.h"
#include "link_events.h"
#include "match_api.h"
#include "frame.h"
#include "client_config.h"
#include "contact_profile.h"
#include "spxn.h"
#include "spxinfo.h"
#include "spxudp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct {
    ContactProfile peer;
    char serial[17];
} peers[MAX_CONTACTS];
static uint8_t connected, local_state, trust[MAX_CONTACTS], lobby_state;
void app_lobby_phase(uint8_t value) { lobby_state = value; }
static const char *cartridge_name = "Cart\"\\!\x7f_123456";
static const char *expected_name = OUIJA_NAME[0] ? OUIJA_NAME : "Cart__!__123";
static int detect_result = 1, identity_failure, udp_open_failure;

typedef struct {
    uint8_t bytes[192];
    uint16_t size;
    struct spxudp_endpoint endpoint;
} Datagram;
static Datagram sent[128], inbound;
static struct spxudp_socket *opened_socket;
static struct spxudp_endpoint stun_endpoint, peer_a = {{203, 0, 113, 10}, 31000, 0}, peer_b = {{203, 0, 113, 11}, 31001, 0};
static uint8_t stun_tx_id[16], queued;
static unsigned sent_count, udp_opens, udp_closes, api_starts, stun_requests, frames, sent_frame;
static unsigned ready_count, linked, received_count, receipt_count, link_events;
static uint8_t last_event, receive_slot, receipt_slot;
static uint16_t receive_seq, receipt_seq;
static char received_text[128], api_body[384], api_instance[65];
static int8_t api_result;
static MatchReply api_answer;
static char api_scratch[MATCH_API_REQUEST_BYTES];

static const char id_a[] = "1111111111111111", id_b[] = "2222222222222222";
static const char uuid_a[] = "01234567-89ab-cdef-0123-456789abcdef";
static const char uuid_b[] = "fedcba98-7654-3210-fedc-ba9876543210";
static const uint8_t token_a[16] = {1,35,69,103,137,171,205,239,1,35,69,103,137,171,205,239};
static const uint8_t token_b[16] = {254,220,186,152,118,84,50,16,254,220,186,152,118,84,50,16};

static uint8_t same_ep(const struct spxudp_endpoint *a, const struct spxudp_endpoint *b)
{
    return a->port == b->port && !memcmp(a->ip4be, b->ip4be, 4);
}

/* Mock SDK boundary */
int16_t spxn_detect(void) { return (int16_t)detect_result; }
int16_t spxinfo_string(uint8_t id, char *out, uint8_t cap)
{
    assert(cap == 65);
    if (id == SPXINFO_STRING_SERIAL) {
        if (identity_failure) return -1;
        strcpy(out, "ABCDEF0123456789");
        return 0;
    }
    assert(id == SPXINFO_STRING_MATCH_NAME);
    strcpy(out, cartridge_name);
    return 0;
}
int16_t spxn_resolve(const char *host, uint8_t *out)
{
    static const uint8_t time_ip[] = {192, 0, 2, 123}, stun_ip[] = {192, 0, 2, 1};
    assert(lobby_state == LOBBY_STUN);
    memcpy(out, !strcmp(host, "time.google.com") ? time_ip : stun_ip, 4);
    return 0;
}
int16_t spxudp_open(struct spxudp_socket *socket)
{
    if (udp_open_failure) return -1;
    opened_socket = socket;
    socket->fd = 3; socket->open = 1; socket->poll_in = 0;
    ++udp_opens;
    return 0;
}
void spxudp_close(struct spxudp_socket *socket)
{
    assert(!opened_socket || socket == opened_socket);
    if (socket->open) ++udp_closes;
    socket->open = 0;
}
int16_t spxudp_sendto(struct spxudp_socket *socket, const void *data, uint16_t size,
                    const struct spxudp_endpoint *endpoint)
{
    const uint8_t *bytes = (const uint8_t *)data;
    assert(socket == opened_socket && socket->open && socket->fd == 3);
    assert(size <= sizeof sent[0].bytes && sent_count < 128);
    assert(!sent_count || frames != sent_frame || same_ep(endpoint, &sent[sent_count - 1].endpoint));
    sent_frame = frames;
    if (size == 20 && bytes[0] == 0 && bytes[1] == 1) {
        memcpy(stun_tx_id, bytes + 4, 16);
        stun_endpoint = *endpoint;
        ++stun_requests;
    }
    memcpy(sent[sent_count].bytes, data, size);
    sent[sent_count].size = size;
    sent[sent_count++].endpoint = *endpoint;
    return (int16_t)size;
}
int16_t spxudp_poll(struct spxudp_socket *socket)
{
    assert(socket == opened_socket && socket->open);
    return queued ? SPXN_POLLIN : 0;
}
int16_t spxudp_recvfrom(struct spxudp_socket *socket, void *data, uint16_t max,
                      struct spxudp_endpoint *endpoint)
{
    assert(socket == opened_socket && queued && inbound.size <= max);
    memcpy(data, inbound.bytes, inbound.size);
    *endpoint = inbound.endpoint;
    queued = 0;
    return (int16_t)inbound.size;
}

/* Mock MATCH API */
char *match_api_request_buffer(void) { return api_scratch; }
int8_t match_api_start(const char *text, const char *identity, uint16_t request)
{
    (void)request;
    assert(strlen(text) < sizeof api_body && strlen(identity) < sizeof api_instance);
    strcpy(api_body, text); strcpy(api_instance, identity);
    api_result = 0; ++api_starts;
    return 0;
}
/* The production parser streams lobby rows through MATCH_API_PEER; the fake does too. */
typedef struct { char device[17], name[24]; } FakePeer;
static FakePeer fake_peers[64];
static uint8_t fake_peer_count, fake_peer_next;
int8_t match_api_poll(void)
{
    int8_t result;
    if (api_result == 1 && api_answer.type == MATCH_REPLY_PEERS && fake_peer_next < fake_peer_count) {
        strcpy(api_answer.device, fake_peers[fake_peer_next].device);
        strcpy(api_answer.name, fake_peers[fake_peer_next].name);
        api_answer.count = ++fake_peer_next;
        return MATCH_API_PEER;
    }
    result = api_result; api_result = 0;
    if (result) fake_peer_next = fake_peer_count = 0;
    return result;
}
const MatchReply *match_api_reply(void) { return &api_answer; }
void match_api_close(void) {}

/* Mock frame timing */
volatile uint8_t rom_frames;
void frame_wait(void) { ++frames; ++rom_frames; }

/* Mock peer directory & session events */
const char *peer_serial(uint8_t slot) { return peers[slot].serial; }
uint8_t peer_presence(uint8_t slot)
{
    return (peers[slot].peer.id ? PEER_KNOWN : 0) | (peers[slot].peer.online ? PEER_ONLINE : 0)
           | (trust[slot] == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
uint8_t peer_state(uint8_t slot) { return peers[slot].peer.state; }
uint8_t peer_blocked(const char *serial) { (void)serial; return 0; }
uint8_t peer_local_state(void) { return local_state; }
uint8_t app_is_ready(void) { return connected; }
void app_ready(const char *display)
{
    assert(!strcmp(display, expected_name));
    if (connected && lobby_state == LOBBY_READY) return;
    connected = 1; ++ready_count; app_lobby_phase(LOBBY_READY);
}
uint8_t app_peer(const char *id, const char *display, uint8_t online)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) if (!strcmp(peers[i].serial, id)) break;
    if (i == MAX_CONTACTS) {
        for (i = 0; i < MAX_CONTACTS; ++i) if (!peers[i].peer.id) break;
        if (i == MAX_CONTACTS) return i;
        trust[i] = TRUST_ACCEPTED;
    }
    peers[i].peer.id = i + 1;
    strcpy(peers[i].serial, id);
    strncpy(peers[i].peer.name, display, 12); peers[i].peer.name[12] = 0;
    peers[i].peer.online = online;
    return i;
}
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online)
{ assert(slot < MAX_CONTACTS); peers[slot].peer.state = state; peers[slot].peer.online = online; }
void app_reset_receive(uint8_t slot) { assert(slot < MAX_CONTACTS); }
void app_request(uint8_t slot) { (void)slot; assert(0); }
void app_request_gone(uint8_t slot) { (void)slot; }
void app_lobby_complete(void) {}
void peer_list_begin(void) {}
uint8_t app_link_allowed(uint8_t slot) { return slot < MAX_CONTACTS; }
void app_linked(uint8_t slot) { assert(slot < MAX_CONTACTS); ++linked; }
void app_answer(uint8_t slot, const char *text) { (void)slot; (void)text; }
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text)
{
    ++received_count; receive_slot = slot; receive_seq = seq;
    strcpy(received_text, text);
    return 1;
}
void app_receipt(uint8_t slot, uint16_t seq) { ++receipt_count; receipt_slot = slot; receipt_seq = seq; }
void app_send_failed(const char *reason) { (void)reason; }
void app_time(uint8_t h, uint8_t m, uint8_t s) { (void)h; (void)m; (void)s; }
void app_disconnect(const char *reason) { (void)reason; connected = 0; }
void app_notice(const char *message) { (void)message; }
void app_idle(void) { frame_wait(); }
void app_link_event(uint8_t slot, uint8_t event)
{ assert(slot == 255 || slot < MAX_CONTACTS); ++link_events; last_event = event; }

/* Mock communication protocol verifying outbound + inbound handshakes */
static uint8_t mock_slot = 255, mock_wire;
static uint16_t mock_id;
uint8_t communication_slot(void) { return mock_slot; }
uint16_t communication_id(void) { return mock_id; }
uint8_t communication_on_wire(void) { return mock_wire; }
static const char *mock_text;
static uint32_t mock_nonce;
static uint16_t mock_stored_id;
static unsigned protocol_resets, protocol_forgets, protocol_accepts;

void communication_cancel(void) { mock_slot = 255; mock_wire = 0; }
void communication_reset(void) { communication_cancel(); mock_nonce = 0; ++protocol_resets; }
void communication_forget(uint8_t slot) { assert(slot < MAX_CONTACTS); ++protocol_forgets; }
void communication_forget_all(void) {}
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks)
{
    (void)ticks;
    if (communication_slot() != 255) return 0;
    mock_slot = slot; mock_id = id; mock_text = text; mock_wire = 0;
    return 1;
}
uint8_t communication_poll(uint16_t ticks, uint8_t *payload)
{
    uint8_t n;
    (void)ticks;
    if (communication_slot() == 255 || communication_on_wire()) return 0;
    if (!mock_nonce) return COMM_NEED_NONCE;
    n = (uint8_t)strlen(mock_text);
    memcpy(payload, &mock_nonce, COMM_SESSION);
    memcpy(payload + COMM_SESSION, mock_text, n);
    return (uint8_t)(COMM_SESSION + n);
}
void communication_seed(uint32_t nonce) { assert(nonce); mock_nonce = nonce; }
void communication_sent(uint8_t slot, uint16_t id)
{
    assert(slot == mock_slot && id == mock_id);
    mock_wire = 1;
}
uint8_t communication_ack(uint8_t slot, uint16_t id)
{
    if (!mock_wire || communication_slot() != slot || communication_id() != id) return 0;
    communication_cancel();
    return 1;
}
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size)
{
    (void)slot;
    ++protocol_accepts;
    assert(size > COMM_SESSION);
    payload[size] = 0;
    return id == mock_stored_id ? COMM_DUPLICATE : COMM_DELIVER;
}
void communication_stored(uint8_t slot, uint16_t id, const uint8_t *payload)
{
    (void)slot; (void)payload;
    mock_stored_id = id;
}

static unsigned count_type(uint8_t type)
{
    unsigned i, n = 0;
    for (i = 0; i < sent_count; ++i)
        if (sent[i].size >= 22 && !memcmp(sent[i].bytes, "OZ1", 3) && sent[i].bytes[3] == type) ++n;
    return n;
}
static void queue_inbound(const void *data, unsigned size, const struct spxudp_endpoint *endpoint)
{
    assert(!queued && size <= sizeof inbound.bytes);
    memcpy(inbound.bytes, data, size); inbound.size = (uint16_t)size;
    inbound.endpoint = *endpoint; queued = 1;
}
static void answer_stun(void)
{
    uint8_t out[32];
    unsigned i;
    memset(out, 0, sizeof out);
    out[0] = 1; out[1] = 1; out[3] = 12;
    memcpy(out + 4, stun_tx_id, 16);
    out[21] = 0x20; out[23] = 8; out[25] = 1;
    out[26] = (uint8_t)((54321u ^ 0x2112u) >> 8); out[27] = (uint8_t)(54321u ^ 0x2112u);
    for (i = 0; i < 4; ++i) out[28 + i] = ((const uint8_t[]){198,51,100,7})[i] ^ stun_tx_id[i];
    queue_inbound(out, sizeof out, &stun_endpoint);
    net_poll();
}
static unsigned answered_starts;
static void answer_api(void)
{
    /* net_poll takes LOBBY_PEERS rows a frame: poll until the reply itself is taken. */
    uint8_t frames = 0;
    answered_starts = api_starts; api_result = 1;
    do net_poll(); while (api_result && ++frames < 100);
}
static void next_api(void)
{
    unsigned before_stun = stun_requests, before_api = api_starts, limit = 300;
    /* A fresh STUN answer is reused: the request may already be out, or go out without a
       STUN round. */
    if (api_starts > answered_starts) return;
    while (stun_requests == before_stun && api_starts == before_api && --limit) net_poll();
    assert(limit);
    if (stun_requests != before_stun) answer_stun();
    assert(api_starts == before_api + 1);
}
static void pair_answer(const char *id, const char *uuid, const struct spxudp_endpoint *endpoint)
{
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PAIR; api_answer.status = 200;
    strcpy(api_answer.device, id); strcpy(api_answer.name, "1|Ada");
    strcpy(api_answer.u.pair.connection, uuid);
    api_answer.u.pair.address = *endpoint;
    answer_api();
}
static void wire(const struct spxudp_endpoint *endpoint, const uint8_t *token,
                 uint8_t type, uint16_t seq, const void *payload, unsigned size)
{
    uint8_t data[192], at = 22;
    memcpy(data, "OZ1", 3); data[3] = type; memcpy(data + 4, token, 16);
    data[20] = (uint8_t)seq; data[21] = (uint8_t)(seq >> 8);
    if (type == 'M') { memcpy(data + at, "\xaa\xbb\xcc\xdd", COMM_SESSION); at += COMM_SESSION; }
    if (size) memcpy(data + at, payload, size);
    queue_inbound(data, at + size, endpoint);
    net_poll();
}

int main(void)
{
    uint8_t presence = 1;
    unsigned old_k;

    detect_result = 0;
    assert(!net_identify() && last_event == NET_EVENT_NO_CARTRIDGE && !udp_opens);
    detect_result = 1; identity_failure = 1;
    assert(!net_identify() && last_event == NET_EVENT_NO_IDENTITY && !udp_opens);
    identity_failure = 0;
    assert(net_identify()); udp_open_failure = 1; net_connect();
    assert(last_event == NET_EVENT_UDP_START_FAILED && !udp_opens && !opened_socket);
    udp_open_failure = 0;

    assert(net_identify());
    net_connect();
    assert(protocol_resets == 1 && !connected && !api_starts && stun_requests == 1);
    answer_stun();
    assert(strstr(api_body, "\"port\":54321") && strstr(api_body, expected_name));

    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; fake_peer_count = 2;
    strcpy(fake_peers[0].device, id_a); strcpy(fake_peers[0].name, "0|Ada");
    strcpy(fake_peers[1].device, id_b); strcpy(fake_peers[1].name, "2|Bruno");
    answer_api();
    assert(connected && ready_count == 1 && peer_presence(0) == 7 && peer_state(1) == 2);

    assert(net_request(0));
    next_api();
    assert(strstr(api_body, id_a));
    pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &presence, 1);
    assert(linked == 1 && peer_state(0) == 1 && count_type('R') == 1);

    old_k = count_type('K');
    assert(net_set_state(1) && !local_state);
    local_state = 2;
    net_poll();
    assert(count_type('K') == old_k + 1);

    next_api();
    assert(strstr(api_body, "\"connected\":true") && strstr(api_body, uuid_a));
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_EMPTY; api_answer.status = 200;
    answer_api();

    /* Outbound + inbound messages go through the mock communication port. */
    assert(net_send_message(0, 7, "hello via port"));
    net_poll();
    assert(count_type('M') == 1 && communication_on_wire() == 1 && mock_nonce);
    wire(&peer_a, token_a, 'A', 7, 0, 0);
    assert(receipt_count == 1 && receipt_slot == 0 && receipt_seq == 7 && communication_slot() == 255);
    wire(&peer_a, token_a, 'M', 9, "inbound via port", 16);
    assert(protocol_accepts == 1 && received_count == 1 && receive_slot == 0 && receive_seq == 9);
    assert(!strcmp(received_text, "inbound via port") && count_type('A') == 1);

    assert(net_request(1));
    next_api();
    pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &presence, 1);
    net_forget(0);
    assert(protocol_forgets == 1);
    net_close();
    assert(!opened_socket->open && udp_closes == 1 && link_events == 3 && communication_slot() == 255);
    puts("connection headless: separate-TU identity, STUN, discovery, pairing, protocol port and close PASS");
    return 0;
}
