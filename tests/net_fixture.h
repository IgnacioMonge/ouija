/* Shared scripted cartridge/MATCH and application boundary; no production layers. */
#include "contact_profile.h"
#include "memory.h"
static struct {
    ContactProfile peer;
    char serial[17];
} contacts[MAX_CONTACTS];
static uint8_t connected, local_state, lobby_state;
static unsigned lobby_changes;
void app_lobby_phase(uint8_t value)
{ if (lobby_state != value) { lobby_state = value; ++lobby_changes; } }
static void contacts_local_state(uint8_t state) { local_state = state; }
uint8_t app_is_ready(void) { return connected; }
uint8_t trust[MAX_CONTACTS];
#ifndef OUIJA_CONNECTION_ONLY
#include "saved_fixture.h"
#endif

static uint8_t default_trust = TRUST_ACCEPTED, request_slot;
static unsigned requests;

typedef struct { uint8_t bytes[192]; uint16_t size; struct spxudp_endpoint endpoint; } Datagram;
static Datagram sent[512], inbound;
static unsigned sent_count, udp_opens, udp_closes, api_starts, api_closes, frames, sent_frame;
static unsigned ready_count, received_count, receive_calls, receipt_count, failed_count, times;
static unsigned notifications, mapped_port = 54321, udp_message_attempts;
static int api_start_failure, udp_message_failure, api_idle_during_start, udp_bad_poll;
static unsigned api_start_depth;
static unsigned receive_resets[MAX_CONTACTS];
static char notification[64], failed_reason[64], disconnect_reason[64];
static unsigned time_h, time_m, time_s;
static uint8_t receipt_slot, receive_slot, receive_ok = 1, queued;
static uint16_t receipt_seq, receive_seq;
static char received_text[121], api_body[384], api_instance[65];
static uint16_t api_request;
static int8_t api_result;
static MatchReply api_answer;
static struct { uint8_t before; char bytes[MATCH_API_REQUEST_BYTES]; uint8_t after; } api_scratch;
static struct spxudp_endpoint peer_a = {{203, 0, 113, 10}, 31000, 0};
static struct spxudp_endpoint peer_b = {{203, 0, 113, 11}, 31001, 0};
static const char id_a[] = "1111111111111111", id_b[] = "2222222222222222";
static const char uuid_a[] = "01234567-89ab-cdef-0123-456789abcdef";
static const char uuid_b[] = "fedcba98-7654-3210-fedc-ba9876543210";
static const uint8_t token_a[16] = {1,35,69,103,137,171,205,239,1,35,69,103,137,171,205,239};
static const uint8_t token_b[16] = {254,220,186,152,118,84,50,16,254,220,186,152,118,84,50,16};
static const char *cartridge_name = "Cart\"\\!\x7f_123456";
static const char *expected_name = OUIJA_NAME[0] ? OUIJA_NAME : "Cart__!__123";
static int match_name_failure, identity_failure, detect_result = 1, udp_open_failure;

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
    if (match_name_failure) return -1;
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
    assert(socket == &udp);
    if (udp_open_failure) return -1;
    socket->fd = 3; socket->open = 1; socket->poll_in = 0;
    ++udp_opens;
    return 0;
}
void spxudp_close(struct spxudp_socket *socket)
{
    assert(socket == &udp);
    if (socket->open) ++udp_closes;
    socket->open = 0;
}
int16_t spxudp_sendto(struct spxudp_socket *socket, const void *data, uint16_t size,
                    const struct spxudp_endpoint *endpoint)
{
    assert(socket == &udp && socket->open && socket->fd == 3);
    assert(size <= sizeof sent[0].bytes && sent_count < 512);
    if (size >= HEADER && ((const uint8_t *)data)[3] == 'M') {
        ++udp_message_attempts; if (udp_message_failure) return -1;
    }
    /* The controller reads the destination late: every flow here keeps a frame before a new one. */
    assert(!sent_count || frames != sent_frame || same_endpoint(endpoint, &sent[sent_count - 1].endpoint));
    sent_frame = frames;
    memcpy(sent[sent_count].bytes, data, size);
    sent[sent_count].size = size;
    sent[sent_count++].endpoint = *endpoint;
    return (int16_t)size;
}
int16_t spxudp_poll(struct spxudp_socket *socket)
{
    assert(socket == &udp && socket->open);
    if (udp_bad_poll) return SPXN_POLLNVAL;
    return queued ? SPXN_POLLIN : 0;
}
int16_t spxudp_recvfrom(struct spxudp_socket *socket, void *data, uint16_t max,
                      struct spxudp_endpoint *endpoint)
{
    assert(socket == &udp && queued && inbound.size <= max);
    memcpy(data, inbound.bytes, inbound.size);
    *endpoint = inbound.endpoint;
    queued = 0;
    return (int16_t)inbound.size;
}
char *match_api_request_buffer(void)
{
    api_scratch.before = 0xA5; api_scratch.after = 0x5A;
    return api_scratch.bytes;
}
int8_t match_api_start(const char *text, const char *identity, uint16_t request)
{
    if (!connected && !strstr(text, "\"leave\"")) assert(lobby_state == LOBBY_JOINING);
    assert(text == api_scratch.bytes && api_scratch.before == 0xA5 && api_scratch.after == 0x5A);
    assert(strlen(text) < MATCH_API_REQUEST_BYTES);
    assert(strlen(text) < sizeof api_body && strlen(identity) < sizeof api_instance);
    strcpy(api_body, text); strcpy(api_instance, identity); api_request = request;
    api_result = 0; ++api_starts;
    ++api_start_depth; assert(api_start_depth <= 2);
    if (api_idle_during_start) spxn_send_idle();
    --api_start_depth;
    return api_start_failure ? -1 : 0;
}
/* The production parser streams lobby rows through MATCH_API_PEER; the fake does too. */
typedef struct { char device[17], name[24]; } FakePeer;
static FakePeer fake_peers[MAX_CONTACTS];
static uint8_t fake_peer_count, fake_peer_next;
int8_t match_api_poll(void)
{
    int8_t result;
    memset(api_scratch.bytes, '#', sizeof api_scratch.bytes); /* Receiving replaces request scratch. */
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
void match_api_close(void) { ++api_closes; }
uint8_t history_init(void) { return 1; }
void app_disconnect(const char *reason)
{ strncpy(disconnect_reason, reason ? memory_text(reason) : "", sizeof disconnect_reason - 1); connected = 0; app_lobby_phase(LOBBY_OFFLINE); }
void app_ready(const char *display)
{
    assert(!strcmp(display, expected_name));
    if (connected && lobby_state == LOBBY_READY) return;
    connected = 1; ++ready_count; app_lobby_phase(LOBBY_READY);
}
uint8_t app_peer(const char *id, const char *display, uint8_t online)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) if (!strcmp(contacts[i].serial, id)) break;
    if (i == MAX_CONTACTS) {
        for (i = 0; i < MAX_CONTACTS; ++i) if (!contacts[i].peer.id) break;
        if (i == MAX_CONTACTS) return i;
        trust[i] = default_trust;
    }
    contacts[i].peer.id = i + 1;
    strcpy(contacts[i].serial, id);
    strncpy(contacts[i].peer.name, display, 12); contacts[i].peer.name[12] = 0;
    contacts[i].peer.online = online;
    return i;
}
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online)
{ assert(slot < MAX_CONTACTS); contacts[slot].peer.state = state; contacts[slot].peer.online = online; }
static unsigned lobby_completes, lobby_begins, chats_full;
void peer_list_begin(void) { ++lobby_begins; }
void app_lobby_complete(void) { ++lobby_completes; }
uint8_t app_link_allowed(uint8_t slot) { assert(slot < MAX_CONTACTS); return !chats_full; }
void app_request(uint8_t slot)
{ assert(slot < MAX_CONTACTS); ++requests; request_slot = slot; trust[slot] = TRUST_REQUEST; }
static unsigned gones;
void app_request_gone(uint8_t slot)
{ if (slot < MAX_CONTACTS && trust[slot] == TRUST_REQUEST) { ++gones; trust[slot] = TRUST_NONE; } }
static unsigned linked, answers;
static uint8_t linked_slot;
static char answer_text[32];
void app_linked(uint8_t slot) { assert(slot < MAX_CONTACTS); ++linked; linked_slot = slot; }
void app_answer(uint8_t slot, const char *text)
{ assert(slot < MAX_CONTACTS); ++answers; strncpy(answer_text, memory_text(text), sizeof answer_text - 1); }
void app_reset_receive(uint8_t slot)
{ assert(slot < MAX_CONTACTS); ++receive_resets[slot]; }
uint8_t app_receive(uint8_t slot, uint16_t seq, const char *text)
{
    ++receive_calls;
    if (!receive_ok) return 0;
    ++received_count; receive_slot = slot; receive_seq = seq;
    strcpy(received_text, text); return 1;
}
void app_receipt(uint8_t slot, uint16_t seq)
{ ++receipt_count; receipt_slot = slot; receipt_seq = seq; }
void app_send_failed(const char *reason)
{ ++failed_count; strncpy(failed_reason, reason ? memory_text(reason) : "", sizeof failed_reason - 1); }
void app_time(uint8_t h, uint8_t m, uint8_t s)
{ ++times; time_h = h; time_m = m; time_s = s; }
void app_notice(const char *s)
{ ++notifications; strncpy(notification, memory_text(s), sizeof notification - 1); notification[sizeof notification - 1] = 0; }
#ifndef OUIJA_CONNECTION_ONLY
/* The composition answers blocks from the saved list, as app_ports.c does. */
uint8_t peer_blocked(const char *serial) { return saved_is_blocked(serial); }
uint8_t app_prepare_storage(void)
{
    if (!saved_load_all()) {
        app_disconnect("Saved lists unreadable; retry ONLINE"); return 0;
    }
    if (!history_init()) { app_disconnect("Cannot open the XFS history"); return 0; }
    return 1;
}
#else
uint8_t peer_blocked(const char *serial) { (void)serial; return 0; }
uint8_t app_prepare_storage(void) { return 1; }
#endif
static void start_session(void)
{
    if (net_identify() && app_prepare_storage()) net_connect();
}

const char *peer_serial(uint8_t slot) { return contacts[slot].serial; }
uint8_t peer_presence(uint8_t slot)
{
    return (contacts[slot].peer.id ? PEER_KNOWN : 0) | (contacts[slot].peer.online ? PEER_ONLINE : 0)
           | (trust[slot] == TRUST_ACCEPTED ? PEER_ACCEPTED : 0);
}
uint8_t peer_state(uint8_t slot) { return contacts[slot].peer.state; }
uint8_t peer_local_state(void) { return local_state; }
static uint8_t set_presence(uint8_t state)
{
    if (!net_set_state(state)) return 0;
    contacts_local_state(state);
    return 1;
}
void app_idle(void) { frame_wait(); }
volatile uint8_t rom_frames; /* FRAMES: the ROM ISR advances it at each frame */
void frame_wait(void) { ++frames; ++rom_frames; }

static void queue(const void *data, unsigned size, const struct spxudp_endpoint *endpoint)
{
    assert(!queued && size <= sizeof inbound.bytes);
    memcpy(inbound.bytes, data, size); inbound.size = (uint16_t)size;
    inbound.endpoint = *endpoint; queued = 1;
}
static unsigned count_type(uint8_t type)
{
    unsigned i, n = 0;
    for (i = 0; i < sent_count; ++i)
        if (sent[i].size >= 22 && !memcmp(sent[i].bytes, "OZ1", 3) && sent[i].bytes[3] == type) ++n;
    return n;
}
static void stun_response(uint8_t *out)
{
    unsigned i;
    memset(out, 0, 32);
    out[0] = 1; out[1] = 1; out[3] = 12;
    memcpy(out + 4, discovery_request.stun + 4, 16);
    out[21] = 0x20; out[23] = 8; out[25] = 1;
    out[26] = (uint8_t)((mapped_port ^ 0x2112u) >> 8); out[27] = (uint8_t)(mapped_port ^ 0x2112u);
    for (i = 0; i < 4; ++i) out[28 + i] = ((const uint8_t[]){198,51,100,7})[i] ^ discovery_request.stun[4 + i];
}
static void answer_stun(void)
{
    uint8_t response[32];
    stun_response(response); queue(response, sizeof response, &stun); net_poll();
}
static unsigned answered_starts;
static void answer_api(void)
{
    /* net_poll takes LOBBY_PEERS rows a frame: poll until the reply itself is taken. */
    uint8_t frames = 0;
    answered_starts = api_starts; api_result = 1;
    do net_poll(); while (api_result && ++frames < 100);
}
static uint8_t peer_session[COMM_SESSION] = {1, 2, 3, 4};
static void wire(const struct spxudp_endpoint *endpoint, const uint8_t *token,
                 uint8_t type, uint16_t seq, const void *payload, unsigned size)
{
    uint8_t data[192], at = 22;
    memcpy(data, "OZ1", 3); data[3] = type; memcpy(data + 4, token, 16);
    data[20] = (uint8_t)seq; data[21] = (uint8_t)(seq >> 8);
    if (type == 'M') { memcpy(data + at, peer_session, COMM_SESSION); at += COMM_SESSION; }
    if (size) memcpy(data + at, payload, size);
    queue(data, at + size, endpoint); net_poll();
}
static void pair_answer(const char *id, const char *uuid, const struct spxudp_endpoint *endpoint)
{
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PAIR; api_answer.status = 200;
    strcpy(api_answer.device, id); strcpy(api_answer.name, "1|Ada");
    strcpy(api_answer.u.pair.connection, uuid);
    api_answer.u.pair.address = *endpoint; answer_api();
}
static void next_api(void)
{
    unsigned old = api_starts, limit = 300;
    /* Up to the next request. A fresh STUN answer is reused, so it may already be out, or go
       out without a STUN round. */
    if (phase == 2 && api_starts > answered_starts) return;
    while (phase != 1 && api_starts == old && --limit) net_poll();
    assert(limit);
    if (phase == 1) answer_stun();
    assert(phase == 2 && api_starts == old + 1);
}
static void reset(void)
{
    net_close();
    memset(contacts, 0, sizeof contacts); memset(trust, 0, sizeof trust);
    default_trust = TRUST_ACCEPTED; requests = linked = answers = gones = 0; answer_text[0] = 0;
#ifndef OUIJA_CONNECTION_ONLY
    { uint8_t slot; for (slot = 0; slot < MAX_CONTACTS; ++slot) communication_forget(slot); }
#endif
    memcpy(peer_session, "\1\2\3\4", COMM_SESSION);
    memset(receive_resets, 0, sizeof receive_resets);
    connected = local_state = queued = lobby_state = 0; lobby_changes = 0;
    api_start_failure = udp_message_failure = api_idle_during_start = udp_bad_poll = 0;
    api_start_depth = udp_message_attempts = 0;
    sent_count = udp_opens = udp_closes = api_starts = api_closes = answered_starts = 0;
    ready_count = received_count = receive_calls = receipt_count = failed_count = times = 0;
    notifications = 0; notification[0] = 0; mapped_port = 54321;
    api_result = 0; receive_ok = 1;
#ifndef OUIJA_CONNECTION_ONLY
    atomic_failure = favorite_open = read_fault = close_failure = 0;
    favorite_size = blocked_size = read_fragment = SAVED_LIST_BYTES;
#endif
    start_session();
    assert(udp_opens == 1 && !udp_closes && sent_count == 1 && sent[0].size == 20);
}
