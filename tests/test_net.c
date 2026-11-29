/* Exercise the production MATCH/UDP boundary with scripted cartridge I/O. */
#include "app.h"
#include "history.h"
#include "../src/net.c"
#include "../src/communication.c"
#include "../src/saved.c"
#include <assert.h>
#include <stdio.h>

Contact contacts[MAX_CONTACTS];
Contact *contact_at(uint8_t slot) { return contacts + slot; }
char self_name[13];
void contacts_local_state(uint8_t state) { local_state = state; }
uint8_t connected, local_state, selected, view;
uint8_t trust[MAX_CONTACTS];
static uint8_t default_trust = TRUST_ACCEPTED, request_slot;
static unsigned requests;

typedef struct { uint8_t bytes[192]; uint16_t size; struct spxudp_endpoint endpoint; } Datagram;
static Datagram sent[512], inbound;
static unsigned sent_count, udp_opens, udp_closes, api_starts, api_closes, frames, sent_frame;
static unsigned ready_count, received_count, receive_calls, receipt_count, failed_count, times;
static unsigned notifications, mapped_port = 54321;
static unsigned receive_resets[MAX_CONTACTS];
static char notification[64], failed_reason[64], disconnect_reason[64];
static unsigned time_h, time_m, time_s;
static uint8_t receipt_slot, receive_slot, receive_ok = 1, queued;
static uint16_t receipt_seq, receive_seq;
static char received_text[121], api_body[384], api_instance[65];
static uint16_t api_request;
static int8_t api_result;
static MatchReply api_answer;
static int atomic_failure;
static char saved_favorites[141], saved_blocked[141], *reading;
static int favorite_open, read_fault;
static unsigned favorite_size = 141, read_fragment = 141, read_offset, read_calls, favorite_closes;
static struct spxudp_endpoint peer_a = {{203, 0, 113, 10}, 31000, 0};
static struct spxudp_endpoint peer_b = {{203, 0, 113, 11}, 31001, 0};
static const char id_a[] = "1111111111111111", id_b[] = "2222222222222222";
static const char uuid_a[] = "01234567-89ab-cdef-0123-456789abcdef";
static const char uuid_b[] = "fedcba98-7654-3210-fedc-ba9876543210";
static const uint8_t token_a[16] = {1,35,69,103,137,171,205,239,1,35,69,103,137,171,205,239};
static const uint8_t token_b[16] = {254,220,186,152,118,84,50,16,254,220,186,152,118,84,50,16};
static const char *cartridge_name = "Cart\"\\!\x7f_123456";
static const char *expected_name = OUIJA_NAME[0] ? OUIJA_NAME : "Cart__!__123";
static int match_name_failure;

int16_t spxn_detect(void) { return 1; }
int16_t spxinfo_string(uint8_t id, char *out, uint8_t cap)
{
    assert(cap == 65);
    if (id == SPXINFO_STRING_SERIAL) {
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
    memcpy(out, !strcmp(host, "time.google.com") ? time_ip : stun_ip, 4);
    return 0;
}
int16_t spxudp_open(struct spxudp_socket *socket)
{
    assert(socket == &udp);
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
int8_t match_api_start(const char *text, const char *identity, uint16_t request)
{
    assert(strlen(text) < sizeof api_body && strlen(identity) < sizeof api_instance);
    strcpy(api_body, text); strcpy(api_instance, identity); api_request = request;
    api_result = 0; ++api_starts;
    return 0;
}
int8_t match_api_poll(void) { int8_t result = api_result; api_result = 0; return result; }
const MatchReply *match_api_reply(void) { return &api_answer; }
void match_api_close(void) { ++api_closes; }
uint8_t history_init(void) { return 1; }
static int slot_failure;
/* As in the ROM bridge, the error byte only changes on a carry; open_errno 0 is a refusal before the ROM. */
static uint8_t rom_error, open_errno = ROM_ERR_ENOENT;
uint8_t spxn_rom_error(void) { return rom_error; }
void spxn_rom_error_clear(void) { rom_error = 0; }
int16_t spxf_select_slot(uint8_t slot) { assert(!slot); return slot_failure ? -1 : 0; }
int16_t spxf_open(const char *path, uint16_t flags, uint16_t mode)
{
    assert((!strcmp(path, "/OUIJAZX.FAV") || !strcmp(path, "/OUIJAZX.BLK")) && flags == SPXF_RDONLY && !mode);
    reading = path[9] == 'B' ? saved_blocked : saved_favorites;
    read_offset = read_calls = favorite_closes = 0;
    if (favorite_open) return 4;
    if (open_errno) rom_error = open_errno;
    return -1;
}
int16_t spxf_read(uint8_t fd, void *data, uint16_t size)
{
    unsigned n = favorite_size - read_offset;
    assert(fd == 4 && favorite_open); ++read_calls;
    if (read_fault && read_offset >= read_fragment) return (int16_t)read_fault;
    if (n > read_fragment) n = read_fragment;
    if (n > size) n = size;
    memcpy(data, reading + read_offset, n); read_offset += n;
    return (int16_t)n;
}
int16_t spxf_close(uint8_t fd) { assert(fd == 4); ++favorite_closes; return 0; }
int16_t spxf_replace_atomic(const char *target, const char *temp, const void *data, uint16_t size)
{
    uint8_t blocked_file = !strcmp(target, "/OUIJAZX.BLK");
    assert(blocked_file ? !strcmp(temp, "/OUIJAZX.BTMP")
                        : !strcmp(target, "/OUIJAZX.FAV") && !strcmp(temp, "/OUIJAZX.FTMP"));
    assert(size == sizeof saved_favorites);
    if (atomic_failure) return -1;
    memcpy(blocked_file ? saved_blocked : saved_favorites, data, size); return 0;
}
void app_disconnect(const char *reason)
{ strncpy(disconnect_reason, reason ? reason : "", sizeof disconnect_reason - 1); connected = 0; }
void app_ready(const char *display) { assert(!strcmp(display, expected_name)); connected = 1; ++ready_count; }
uint8_t app_peer(const char *id, const char *display, uint8_t online)
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; ++i) if (!strcmp(contacts[i].serial, id)) break;
    if (i == MAX_CONTACTS) {
        for (i = 0; i < MAX_CONTACTS; ++i) if (!contacts[i].id) break;
        if (i == MAX_CONTACTS) return i;
        trust[i] = default_trust;
    }
    contacts[i].id = i + 1;
    strcpy(contacts[i].serial, id);
    strncpy(contacts[i].name, display, 12); contacts[i].name[12] = 0;
    contacts[i].online = online;
    return i;
}
void app_peer_state(uint8_t slot, uint8_t state, uint8_t online)
{ assert(slot < MAX_CONTACTS); contacts[slot].state = state; contacts[slot].online = online; }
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
{ assert(slot < MAX_CONTACTS); ++answers; strncpy(answer_text, text, sizeof answer_text - 1); }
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
{ ++failed_count; strncpy(failed_reason, reason ? reason : "", sizeof failed_reason - 1); }
void app_time(uint8_t h, uint8_t m, uint8_t s)
{ ++times; time_h = h; time_m = m; time_s = s; }
void app_notice(const char *s)
{ ++notifications; strncpy(notification, s, sizeof notification - 1); notification[sizeof notification - 1] = 0; }
uint8_t contacts_blocked_serial(const char *serial) { return saved_is_blocked(serial); }
uint8_t app_prepare_storage(char *scratch)
{
    if (!saved_load_all(scratch)) {
        app_disconnect("Saved lists unreadable; retry ONLINE"); return 0;
    }
    if (!history_init()) { app_disconnect("Cannot open the XFS history"); return 0; }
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
    memcpy(out + 4, transaction + 4, 16);
    out[21] = 0x20; out[23] = 8; out[25] = 1;
    out[26] = (uint8_t)((mapped_port ^ 0x2112u) >> 8); out[27] = (uint8_t)(mapped_port ^ 0x2112u);
    for (i = 0; i < 4; ++i) out[28 + i] = ((const uint8_t[]){198,51,100,7})[i] ^ transaction[4 + i];
}
static void answer_stun(void)
{
    uint8_t response[32];
    stun_response(response); queue(response, sizeof response, &stun); net_poll();
}
static void answer_api(void)
{ api_result = 1; net_poll(); }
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
    strcpy(api_answer.connection, uuid);
    api_answer.address = *endpoint; answer_api();
}
static void next_api(void)
{
    unsigned old = api_starts, limit = 300;
    while (phase != 1 && --limit) net_poll();
    assert(limit);
    answer_stun(); assert(api_starts == old + 1);
}
static void reset(void)
{
    net_close();
    memset(contacts, 0, sizeof contacts); memset(trust, 0, sizeof trust);
    default_trust = TRUST_ACCEPTED; requests = linked = answers = gones = 0; answer_text[0] = 0;
    memset(prev_id, 0, sizeof prev_id); memset(prev_session, 0, sizeof prev_session);
    memcpy(peer_session, "\1\2\3\4", COMM_SESSION);
    memset(receive_resets, 0, sizeof receive_resets);
    connected = local_state = selected = view = queued = 0;
    sent_count = udp_opens = udp_closes = api_starts = api_closes = 0;
    ready_count = received_count = receive_calls = receipt_count = failed_count = times = 0;
    notifications = 0; notification[0] = 0; mapped_port = 54321;
    api_result = atomic_failure = favorite_open = read_fault = 0; receive_ok = 1;
    favorite_size = read_fragment = sizeof saved_favorites;
    net_connect();
    assert(udp_opens == 1 && !udp_closes && sent_count == 1 && sent[0].size == 20);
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
        assert(!receive_calls && !count_type('A') && !prev_id[0]);
    }
    wire(&peer_a, token_a, 'M', 1, "ok x", 4);
    assert(received_count == 1 && !strcmp(received_text, "ok x") && count_type('A') == 1);
    acknowledgements = count_type('A'); payload[2] = 0;
    wire(&peer_a, token_a, 'M', 1, payload, sizeof payload);
    assert(count_type('A') == acknowledgements && received_count == 1);
    net_close();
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
        while (elapsed(links[0].seen) < DEADLINE - (backoff ? 25u : 0u)) net_poll();
        api_result = -1; net_poll();
        for (i = 0; i < 50; ++i) net_poll();
        assert(!links[0].stage && pair_slot == NO_PEER && phase == 2);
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
    while (phase != 1) net_poll();
    assert(action == COMPLETE);
    ticks = (uint16_t)(links[0].seen + DEADLINE - 1u);
    net_poll(); answer_stun();
    assert(action == ADVERTISE && api_request == 1);
    assert(strstr(api_body, "\"name\":") && !strstr(api_body, "\"connected\":true"));
    net_close();
}

static void favorite_reads(void)
{
    char original[141], ram[141];
    uint8_t l;
    for (l = 0; l < 2; ++l) {
        char *saved = l ? saved_blocked : saved_favorites;
        reset(); app_peer(id_a, "Ada", 1);
        assert(list_set(l, contacts[0].serial, 1));
        memcpy(original, saved, sizeof original); memcpy(ram, LIST(l), sizeof ram);
        favorite_open = 1; read_fragment = 17; load_list(l, (char *)packet);
        assert(read_calls == 9 && favorite_closes == 1 && list_has(l, id_a));
        read_fault = -1; load_list(l, (char *)packet);
        assert(!saved_ready(l) && favorite_closes == 1 && !list_set(l, contacts[0].serial, 0));
        assert(!memcmp(original, saved, sizeof original) && !memcmp(ram, LIST(l), sizeof ram));
        assert(!saved_entry(l, 0) && !saved_remove(l, 0));
        read_fault = 142; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !memcmp(ram, LIST(l), sizeof ram));
        read_fault = 0; favorite_size = 140; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !list_set(l, contacts[0].serial, 0) && !memcmp(original, saved, sizeof original));
        assert(!memcmp(ram, LIST(l), sizeof ram));
        favorite_size = 0; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !list_set(l, contacts[0].serial, 1));
        favorite_size = 141;
        saved[140] ^= 1; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !list_set(l, contacts[0].serial, 0) && saved[140] != original[140]);
        assert(!memcmp(ram, LIST(l), sizeof ram));
        memcpy(saved, original, sizeof original); saved[0] = 'x'; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !list_set(l, contacts[0].serial, 1) && saved[0] == 'x');
        memcpy(saved, original, sizeof original); saved[4] = 'g'; saved[140] = list_checksum(saved); load_list(l, (char *)packet);
        assert(!saved_ready(l) && !memcmp(ram, LIST(l), sizeof ram));
        memcpy(saved, original, sizeof original); saved[20] = 'a'; saved[140] = list_checksum(saved); load_list(l, (char *)packet);
        assert(!saved_ready(l) && !memcmp(ram, LIST(l), sizeof ram));
        memcpy(saved, original, sizeof original); load_list(l, (char *)packet);
        assert(saved_ready(l) && !strcmp(saved_entry(l, 0), id_a));
        strcpy(saved + 4, id_b); saved[140] = list_checksum(saved); load_list(l, (char *)packet);
        assert(list_has(l, id_b) && !list_has(l, id_a));
        memcpy(saved, original, sizeof original); load_list(l, (char *)packet);
        favorite_open = 0; open_errno = ROM_ERR_EIO; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !list_set(l, contacts[0].serial, 0));
        assert(!memcmp(original, saved, sizeof original) && !memcmp(ram, LIST(l), sizeof ram));
        rom_error = ROM_ERR_ENOENT; open_errno = 0; load_list(l, (char *)packet);
        assert(!saved_ready(l) && !list_set(l, contacts[0].serial, 0));
        slot_failure = 1; open_errno = ROM_ERR_ENOENT; load_list(l, (char *)packet); slot_failure = 0;
        assert(!saved_ready(l) && !memcmp(ram, LIST(l), sizeof ram));
        load_list(l, (char *)packet); /* Only a current ENOENT supplies a known empty list. */
        assert(saved_ready(l) && !saved_entry(l, 0) && list_set(l, contacts[0].serial, 1));
        net_close();
    }
    /* An unknown list prevents discovery and explicitly asks for a retry. */
    for (l = 0; l < 2; ++l) {
        reset();
        memcpy(saved_favorites, favorites, LIST_BYTES); memcpy(saved_blocked, blocked, LIST_BYTES);
        (l ? saved_blocked : saved_favorites)[140] ^= 1; favorite_open = 1; net_close();
        udp_opens = api_starts = 0; net_connect();
        assert(saved_ready(!l) && !saved_ready(l) && !active && !connected && !udp_opens && !api_starts);
        assert(strstr(disconnect_reason, "Saved lists unreadable") && strstr(disconnect_reason, "retry ONLINE"));
        favorite_open = 0; open_errno = ROM_ERR_ENOENT;
    }
}

static void saved_entries(void)
{
    uint8_t l, i;
    char id[17], original[141];
    unsigned starts, opens;
    for (l = 0; l < 2; ++l) {
        reset();
        for (i = 0; i < SAVED_LIMIT; ++i) {
            sprintf(id, "%016x", i + 1);
            assert(app_peer(id, "Saved", 1) == i && list_set(l, contacts[i].serial, 1));
        }
        for (; i < MAX_CONTACTS; ++i) {
            sprintf(id, "%016x", i + 1);
            assert(app_peer(id, "Live", 1) == i && !list_set(l, contacts[i].serial, 1));
        }
        assert(!saved_ready(2) && !saved_entry(2, 0) && !saved_entry(l, SAVED_LIMIT));
        assert(!saved_remove(2, 0) && !saved_remove(l, SAVED_LIMIT));
        memcpy(original, LIST(l), sizeof original);
        net_close(); starts = api_starts; opens = udp_opens;
        atomic_failure = 1;
        assert(!saved_remove(l, 0) && !memcmp(original, LIST(l), sizeof original));
        assert(!memcmp(original, l ? saved_blocked : saved_favorites, sizeof original));
        atomic_failure = 0;
        assert(saved_remove(l, 7) && !saved_entry(l, 7) && !saved_remove(l, 7));
        assert(saved_entry(l, 0) && saved_ready(l));
        assert(list_set(l, contacts[15].serial, 1) && list_has(l, contacts[15].serial));
        assert(saved_entry(l, 7) && !strcmp(saved_entry(l, 7), contacts[15].serial));
        favorite_open = 1;
        load_list(l, (char *)packet);
        assert(list_has(l, contacts[15].serial));
        assert(!memcmp(LIST(l), l ? saved_blocked : saved_favorites, LIST_BYTES));
        assert(!active && !udp.open && api_starts == starts && udp_opens == opens);
    }
    net_close();
}

static void peers_answer(const char *id)
{
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; api_answer.count = 1;
    strcpy(api_answer.peers[0].device, id); strcpy(api_answer.peers[0].name, "1|Bruno");
    answer_api();
}

static void sixteen_peers(void)
{
    unsigned i, old;
    char id[17], expected[64];
    uint8_t state_byte = 1;
    reset(); answer_stun();
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; api_answer.count = 16;
    for (i = 0; i < MAX_CONTACTS; ++i) {
        sprintf(api_answer.peers[i].device, "%016x", i + 1000);
        sprintf(api_answer.peers[i].name, "%u|Peer_%u", i % 3, i);
    }
    answer_api();
    assert(connected && contacts[15].id == 16 && !strcmp(contacts[15].name, "Peer_15"));
    assert(contacts[14].state == 2 && contacts[15].online);
    strcpy(id, contacts[15].serial); strcpy(contacts[15].draft, "high slot");
    assert(net_send_message(15, 77, contacts[15].draft)); next_api();
    sprintf(expected, "\"connect_to\":\"%s\"", id);
    assert(strstr(api_body, expected) && select_slot == 15);
    pair_answer(id, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    assert(links[15].stage == 2 && !links[0].stage && linked_slot == 15 && receive_resets[15]);
    assert(count_type('M') == 1);
    wire(&peer_b, token_a, 'A', 77, 0, 0); assert(!receipt_count);
    wire(&peer_a, token_a, 'A', 77, 0, 0);
    assert(receipt_count == 1 && receipt_slot == 15 && receipt_seq == 77 && communication_outgoing == NO_PEER);
    old = count_type('A');
    wire(&peer_a, token_a, 'M', 1, "upper receive", 13);
    wire(&peer_a, token_a, 'M', 1, "upper receive", 13);
    assert(received_count == 1 && receive_slot == 15 && prev_id[15] == 1 && !prev_id[0]);
    assert(count_type('A') == old + 2 && !strcmp(received_text, "upper receive"));
    assert(net_set_state(2)); old = count_type('K'); i = sent_count; net_poll();
    assert(count_type('K') == old + 1);
    for (; i < sent_count; ++i)
        if (sent[i].size >= HEADER && sent[i].bytes[3] == 'K') assert(sent[i].bytes[HEADER] == 2);
    net_forget(15);
    assert(!links[15].stage && !prev_id[15] && !links[0].stage);
    net_close();
}

static void consent_and_block(void)
{
    char old[33];
    uint8_t state = 1, i;
    /* An unaccepted initiator rings: MATCH repeats its PAIR and nothing links meanwhile. */
    reset(); answer_stun(); default_trust = TRUST_NONE; strcpy(old, instance);
    pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && request_slot == 0 && trust[0] == TRUST_REQUEST && contacts[0].id && connected);
    assert(!links[0].stage && pair_slot == NO_PEER && ring_slot == 0 && !strcmp(instance, old));
    next_api(); pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && ring_slot == 0 && !links[0].stage && !strcmp(instance, old));
    /* Unanswered after RING replies, a new instance releases MATCH; a new attempt rings again. */
    for (i = 2; i < RING; ++i) { next_api(); pair_answer(id_a, uuid_a, &peer_a); assert(ring_slot == 0); }
    next_api(); pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && ring_slot == NO_PEER && strcmp(instance, old) && !request_id && gones == 1);
    next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(requests == 2 && ring_slot == 0 && !links[0].stage);
    /* ACEPT completes the same ringing PAIR on the next advertise. */
    trust[0] = TRUST_ACCEPTED; next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(requests == 2 && links[0].stage == 1 && pair_slot == 0 && ring_slot == NO_PEER);
    net_close();

    /* The initiator gave up: its single 409 peer_cancelled ends the ring, and the row stops asking. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    strcpy(old, instance); notifications = 0; next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.type = MATCH_REPLY_ERROR; api_answer.status = 409;
    answer_api(); assert(!notifications && ring_slot == NO_PEER && !strcmp(instance, old) && gones == 1);
    net_close();

    /* Replying to a ringing request advertises instead of selecting, then sends on the link. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    trust[0] = TRUST_ACCEPTED; strcpy(contacts[0].draft, "hola");
    assert(ring_slot == 0 && net_send_message(0, 1, contacts[0].draft));
    next_api(); assert(action == ADVERTISE);
    pair_answer(id_a, uuid_a, &peer_a); assert(links[0].stage == 1 && pair_slot == 0);
    wire(&peer_a, token_a, 'H', 0, &state, 1); assert(count_type('M') == 1);
    net_cancel_send(); net_close();

    /* Our own SELECT completes; a stranger's PAIR in its place is still a request. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_b);
    strcpy(contacts[0].draft, "hola"); assert(net_send_message(0, 1, contacts[0].draft));
    next_api(); assert(action == SELECT && select_slot == 0);
    pair_answer(id_a, uuid_a, &peer_a);
    assert(requests == 1 && request_slot == 1 && !links[1].stage && pair_slot == NO_PEER && ring_slot == 1);
    next_api(); assert(action == SELECT && select_slot == 0);
    pair_answer(id_b, uuid_b, &peer_b);
    assert(requests == 1 && links[0].stage == 1 && pair_slot == 0);
    net_cancel_send(); net_close();

    /* Blocked serials persist and stay listed from PEERS, but their PAIR never links or asks. */
    reset(); answer_stun(); peers_answer(id_b);
    assert(contacts[0].id && !saved_set_blocked(contacts[1].serial, 1));
    atomic_failure = 1; assert(!saved_set_blocked(contacts[0].serial, 1) && !saved_is_blocked(id_b)); atomic_failure = 0;
    assert(saved_set_blocked(contacts[0].serial, 1) && saved_is_blocked(id_b) && !memcmp(saved_blocked, "OZB1", 4));
    memset(contacts, 0, sizeof contacts); favorite_open = 1; load_list(1, (char *)packet); favorite_open = 0;
    assert(lists_ready[1] && list_has(1, id_b) && !list_has(0, id_b));
    next_api(); peers_answer(id_b); assert(contacts[0].id && !strcmp(contacts[0].serial, id_b));
    next_api(); strcpy(old, instance); pair_answer(id_b, uuid_b, &peer_b);
    assert(!requests && !links[0].stage && pair_slot == NO_PEER && strcmp(instance, old));
    /* A failed unblock keeps the block in RAM; UNBLCK lets the same device pair again. */
    atomic_failure = 1; assert(!saved_set_blocked(contacts[0].serial, 0) && saved_is_blocked(id_b)); atomic_failure = 0;
    assert(saved_set_blocked(contacts[0].serial, 0) && !saved_is_blocked(id_b));
    next_api(); pair_answer(id_b, uuid_b, &peer_b); assert(links[0].stage == 1 && pair_slot == 0);
    net_close();
}

static uint32_t first_send_session(const char *uuid, const uint8_t *token)
{
    uint8_t state = 1;
    uint32_t first;
    reset(); answer_stun();
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; api_answer.count = 1;
    strcpy(api_answer.peers[0].device, id_a); strcpy(api_answer.peers[0].name, "Ada");
    answer_api(); strcpy(contacts[0].draft, "first");
    assert(net_send_message(0, 1, contacts[0].draft) && !session);
    next_api(); pair_answer(id_a, uuid, &peer_a);
    /* Repeat every local input: only the real pairing token differs. */
    random_state = 0x12345678; ticks = 100;
    wire(&peer_a, token, 'H', 0, &state, 1);
    first = session; assert(first && count_type('M') == 1);
    assert(!memcmp(sent[sent_count - 1].bytes + HEADER, &first, COMM_SESSION));
    ticks += COMM_RETRY; net_poll();
    assert(session == first && count_type('M') == 2);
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
            strcpy(contacts[0].draft, "pending");
            assert(net_send_message(0, 1, contacts[0].draft)); next_api(); net_cancel_send();
        } else if (request == COMPLETE) {
            pair_answer(id_a, uuid_a, &peer_a);
            wire(&peer_a, token_a, 'H', 0, &state, 1); next_api();
        }
        assert(action == request && phase == 2);
        links[1].stage = 2; links[1].seen = links[1].sent = ticks;
        links[1].endpoint = peer_b; memcpy(links[1].token, token_b, 16);
        other = links[1]; prev_id[0] = 9; prev_id[1] = 7;
        memset(prev_session[0], 1, COMM_SESSION); listed[0] = (uint16_t)(ticks - 3000u);
        net_forget(0); assert(listed[0] == ticks); memset(&contacts[0], 0, sizeof contacts[0]);
        assert(!links[0].stage && !prev_id[0] && !prev_session[0][0]);
        assert(!memcmp(&links[1], &other, sizeof other) && prev_id[1] == 7 && udp.open);
        assert(pair_slot == NO_PEER && select_slot == NO_PEER && !phase);
        /* A stale successful PAIR cannot recreate the forgotten contact. */
        pair_answer(id_a, uuid_a, &peer_a);
        assert(!contacts[0].id && !links[0].stage);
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
    assert(pair_slot == 1 && links[1].stage == 2);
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
    /* The request selects like a send, but no message follows the link. */
    reset(); answer_stun(); peers_answer(id_a);
    assert(net_request(0) && wanted == 0 && !due);
    next_api(); assert(action == SELECT && select_slot == 0 && strstr(api_body, "\"connect_to\":\"1111"));
    pair_answer(id_a, uuid_a, &peer_a);
    assert(links[0].stage == 1 && pair_slot == 0 && wanted == NO_PEER && !linked && !answers);
    wire(&peer_a, token_a, 'H', 0, &state, 1);
    assert(links[0].stage == 2 && linked == 1 && linked_slot == 0 && !count_type('M') && communication_outgoing == NO_PEER);
    assert(net_request(0) && wanted == NO_PEER); /* already linked: nothing to ask */
    wire(&peer_a, token_a, 'X', 0, 0, 0); assert(links[0].stage == 2 && !answers); /* a live link ignores 'X' */
    /* Its expiry is silent: the request was answered long ago. */
    ticks = (uint16_t)(links[0].seen + DEADLINE - 1u); net_poll();
    assert(!links[0].stage && !answers);
    net_close(); assert(!net_request(0)); /* no session */

    /* A rejection ends the wait at once and releases MATCH. Repeats and forgeries do nothing. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    pair_answer(id_a, uuid_a, &peer_a); strcpy(old, instance);
    wire(&peer_a, token_b, 'X', 0, 0, 0); assert(links[0].stage == 1 && !answers);
    wire(&peer_b, token_a, 'X', 0, 0, 0); assert(links[0].stage == 1 && !answers);
    wire(&peer_a, token_a, 'X', 0, 0, 0);
    assert(!links[0].stage && pair_slot == NO_PEER && answers == 1 && !strcmp(answer_text, " rejected your request"));
    assert(strcmp(instance, old) && action == ADVERTISE && !linked);
    wire(&peer_a, token_a, 'X', 0, 0, 0); assert(answers == 1);
    net_close();

    /* A send waiting on that link gets its draft back: no further SELECT rings again. */
    reset(); answer_stun(); peers_answer(id_a); strcpy(contacts[0].draft, "hola");
    assert(net_send_message(0, 1, contacts[0].draft)); next_api(); pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'X', 0, 0, 0);
    assert(communication_outgoing == NO_PEER && failed_count == 1 && answers == 1 && !count_type('M'));
    net_close();

    /* N: 'X' goes to the held PAIR's address with its token, repeated, and MATCH is released. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    assert(ring_slot == 0 && !links[0].stage); n = sent_count; strcpy(old, instance);
    net_reject(0);
    assert(sent_count == n + 3 && count_type('X') == 3 && sent[n].size == HEADER + 1);
    assert(!memcmp(sent[n].bytes + 4, token_a, 16) && same_endpoint(&sent[n].endpoint, &peer_a));
    assert(!links[0].stage && pair_slot == NO_PEER && strcmp(instance, old) && !answers);
    net_close();

    /* MATCH refuses the request: it says so once, and does not retry. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.type = MATCH_REPLY_ERROR; api_answer.status = 409;
    notifications = 0; answer_api();
    assert(answers == 1 && !strcmp(answer_text, " is not available") && wanted == NO_PEER && !notifications);
    next_api(); assert(action == ADVERTISE);
    net_close();

    /* Nobody answers: the wait ends at the deadline. */
    reset(); answer_stun(); peers_answer(id_a); assert(net_request(0)); next_api();
    pair_answer(id_a, uuid_a, &peer_a);
    ticks = (uint16_t)(links[0].seen + DEADLINE - 1u); net_poll();
    assert(!links[0].stage && answers == 1 && !strcmp(answer_text, " did not answer") && pair_slot == NO_PEER);
    net_close();

    /* One request at a time; forgetting it or a failed round drops it. */
    reset(); answer_stun(); peers_answer(id_a); app_peer(id_b, "Bruno", 1);
    assert(net_request(0) && !net_request(1) && net_request(0) && wanted == 0);
    contacts[1].online = 0; net_forget(0); assert(wanted == NO_PEER && !net_request(1));
    contacts[1].online = 1; assert(net_request(1) && wanted == 1);
    fail("x"); assert(wanted == NO_PEER);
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
    reset(); notified = 1; fail("first"); assert(!notifications);
    wanted = 0; fail("second"); assert(notifications == 1 && !strcmp(notification, "second") && wanted == NO_PEER);
    net_close();

    /* Crossed ENTERs: the peer's PAIR is the one asked for, not a request to answer. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_a); next_api();
    assert(action == ADVERTISE && net_request(0));
    pair_answer(id_a, uuid_a, &peer_a);
    assert(!requests && links[0].stage == 1 && pair_slot == 0 && wanted == NO_PEER);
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
    strcpy(contacts[0].draft, "hola"); assert(net_send_message(0, 1, contacts[0].draft));
    next_api(); assert(action == SELECT && select_slot == 0); error_answer(409);
    assert(failed_count == 1 && !strcmp(failed_reason, "Contact busy; draft kept") && communication_outgoing == NO_PEER);
    assert(ring_slot == 1 && !gones && !notifications && !strcmp(instance, old));
    assert(net_send_message(0, 2, contacts[0].draft)); next_api(); assert(action == SELECT);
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

    /* A failing MATCH says nothing about the ring; a plain list means the PAIR is gone. */
    reset(); answer_stun(); default_trust = TRUST_NONE; pair_answer(id_a, uuid_a, &peer_a);
    next_api(); error_answer(503);
    assert(ring_slot == 0 && !gones && trust[0] == TRUST_REQUEST && notifications == 1);
    next_api(); peers_answer(id_b);
    assert(ring_slot == NO_PEER && gones == 1 && trust[0] == TRUST_NONE);
    /* A new attempt asks again. */
    next_api(); pair_answer(id_a, uuid_b, &peer_a); assert(requests == 2 && ring_slot == 0);
    /* Accepted in time: the ring ends in a link and nothing expires. */
    trust[0] = TRUST_ACCEPTED; next_api(); pair_answer(id_a, uuid_b, &peer_a);
    assert(links[0].stage == 1 && gones == 1);
    net_close();

    /* FORGET or BLOCK of another contact leaves the ring and its instance alone. */
    reset(); answer_stun(); default_trust = TRUST_NONE; peers_answer(id_a); next_api();
    pair_answer(id_b, uuid_b, &peer_b); strcpy(old, instance);
    net_forget(0); assert(ring_slot == 1 && !strcmp(instance, old));
    next_api(); pair_answer(id_b, uuid_b, &peer_b); assert(ring_slot == 1 && requests == 1);
    net_forget(1); assert(ring_slot == NO_PEER && strcmp(instance, old) && !gones);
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
    links[0].stage = links[1].stage = 2;
    links[0].endpoint = peer_a; links[1].endpoint = peer_b;
    memcpy(links[0].token, token_a, 16); memcpy(links[1].token, token_b, 16);
    n = sent_count; before = frames;
    assert(net_set_state(1) && sent_count == n && frames == before);
    frame_wait(); before = frames; net_poll();
    assert(sent_count == n + 1 && frames == before && sent[n].bytes[3] == 'K' && sent[n].bytes[HEADER] == 1);
    assert(!memcmp(sent[n].bytes + 4, token_a, 16) && same_endpoint(&sent[n].endpoint, &peer_a));
    frame_wait(); before = frames; net_poll();
    assert(sent_count == n + 2 && frames == before && sent[n + 1].bytes[3] == 'K' && sent[n + 1].bytes[HEADER] == 1);
    assert(!memcmp(sent[n + 1].bytes + 4, token_b, 16) && same_endpoint(&sent[n + 1].endpoint, &peer_b));
    assert(net_set_state(2)); before = frames; net_poll(); /* right after the send to B */
    assert(sent_count == n + 3 && frames == before + 1 && same_endpoint(&sent[n + 2].endpoint, &peer_a));
    frame_wait(); net_poll(); frame_wait(); net_poll();
    assert(sent_count == n + 4 && sent[n + 3].bytes[HEADER] == 2); /* B hears it once, then nothing is due */
    /* A-1: in-place endpoint update in handle_reply after an 'H' send in the same frame still waits before net_reject. */
    default_trust = TRUST_NONE;
    trust[0] = TRUST_NONE;
    links[0].stage = 1; links[0].seen = ticks; links[0].sent = ticks - COMM_RETRY; links[0].endpoint = peer_a;
    phase = 2; action = ADVERTISE; info[0] = 0;
    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PAIR; api_answer.status = 200;
    strcpy(api_answer.device, id_a); strcpy(api_answer.name, "0|Ada");
    strcpy(api_answer.connection, uuid_b); api_answer.address = peer_b;
    api_result = 1;
    frame_wait(); before = frames; n = sent_count;
    net_poll();
    assert(sent_count == n + 1 && frames == before && sent[n].bytes[3] == 'H' && same_endpoint(&sent[n].endpoint, &peer_a));
    assert(ring_slot == 0 && trust[0] == TRUST_REQUEST && same_endpoint(&links[0].endpoint, &peer_b));
    net_reject(0);
    assert(frames == before + 1 && sent_count == n + 4 && sent[n + 1].bytes[3] == 'X' && same_endpoint(&sent[n + 1].endpoint, &peer_b));
    default_trust = TRUST_ACCEPTED;
    net_close();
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
    assert(!notifications && pair_slot == NO_PEER && links[0].stage == 2 && strcmp(instance, old));
    next_api(); assert(action == ADVERTISE && !strstr(api_body, "\"connected\":true"));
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
    answer_stun();
    assert(api_starts == 1 && !udp_closes && udp_opens == 1);
    sprintf(expected, "{\"service\":\"%s\",\"device\":\"abcdef0123456789\",\"name\":\"0|%s\",\"transport\":\"udp\",\"address\":{\"ip\":\"198.51.100.7\",\"port\":54321}}", OUIJA_SERVICE, expected_name);
    assert(!strcmp(api_body, expected) && api_request == 1 && strlen(api_instance) == 32);
    for (i = 0; i < 32; ++i) assert(hex_value(api_instance[i]) < 16);

    /* NTP shares the persistent descriptor, and validates source and nonce. */
    memset(response, 0, sizeof response); response[0] = 0x24; response[1] = 1;
    memcpy(response + 24, clock_request + 40, 8);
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
    assert(times == 1 && time_h == (unsigned)(12 + OUIJA_UTC_OFFSET / 60) && !time_m && !time_s);

    memset(&api_answer, 0, sizeof api_answer);
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; api_answer.count = 2;
    strcpy(api_answer.peers[0].device, id_a); strcpy(api_answer.peers[0].name, "1|Ada");
    strcpy(api_answer.peers[1].device, id_b); strcpy(api_answer.peers[1].name, "2|Bruno");
    answer_api();
    assert(connected && ready_count == 1 && !strcmp(contacts[0].name, "Ada") && contacts[1].state == 2);
    strcpy(contacts[0].draft, "Hello A");
    assert(net_send_message(0, 7, contacts[0].draft));
    while (phase != 1) net_poll();
    /* Cancel after choosing the target, while STUN is still outstanding. */
    net_cancel_send(); answer_stun();
    assert(strstr(api_body, "\"connect_to\":\"1111111111111111\"") && !strstr(api_body, "Bruno"));
    pair_answer(id_a, uuid_a, &peer_a);
    wire(&peer_a, token_a, 'H', 0, &state_byte, 1);
    assert(count_type('R') == 1 && contacts[0].online);
    assert(net_send_message(0, 8, contacts[0].draft)); net_poll();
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
    wire(&peer_a, token_a, 'K', 0, "\2OZ1A", 5); assert(contacts[0].state == 2);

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
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; api_answer.count = 1;
    strcpy(api_answer.peers[0].device, id_b); strcpy(api_answer.peers[0].name, "2|Bruno"); answer_api();
    assert(udp_opens == 1 && !udp_closes && contacts[0].online);
    strcpy(contacts[1].draft, "Hello B");
    assert(net_send_message(1, 9, contacts[1].draft)); next_api();
    assert(strstr(api_body, "\"connect_to\":\"2222222222222222\""));
    pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &state_byte, 1);
    wire(&peer_a, token_a, 'A', 9, 0, 0); assert(receipt_count == 1);
    wire(&peer_b, token_b, 'A', 9, 0, 0); assert(receipt_count == 2 && receipt_slot == 1);
    old = count_type('K');
    assert(net_set_state(2)); net_poll(); net_poll(); /* one 'K' per poll carries the state */
    assert(count_type('K') == old + 2 && sent[sent_count - 1].bytes[HEADER] == 2 && !count_type('P'));

    /* A stale background reply must leave a ready conversation's send alive. */
    next_api();
    assert(net_send_message(0, 12, contacts[0].draft));
    old_failed = failed_count;
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 409; api_answer.type = MATCH_REPLY_ERROR;
    answer_api(); assert(failed_count == old_failed);
    old = count_type('M');
    for (i = 0; i < 26; ++i) net_poll();
    assert(count_type('M') > old);
    wire(&peer_a, token_a, 'A', 12, 0, 0); assert(receipt_count == 3 && !receipt_slot);
    assert(!udp_closes);

    assert(saved_set_favorite(contacts[0].serial, 1) && saved_is_favorite(id_a));
    atomic_failure = 1;
    assert(!saved_set_favorite(contacts[1].serial, 1) && !saved_is_favorite(id_b) && saved_is_favorite(id_a));
    assert(!saved_set_favorite(contacts[0].serial, 0) && saved_is_favorite(id_a));
    atomic_failure = 0;
    assert(saved_set_favorite(contacts[0].serial, 0) && !saved_is_favorite(id_a));
    /* Unknown file state (slot 0 unavailable at load) never overwrites the file. */
    slot_failure = 1; load_list(0, (char *)packet); slot_failure = 0;
    assert(!saved_set_favorite(contacts[0].serial, 1) && !saved_is_favorite(id_a));
    load_list(0, (char *)packet); assert(saved_set_favorite(contacts[0].serial, 1) && saved_set_favorite(contacts[0].serial, 0));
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
    strcpy(contacts[0].draft, "session replacement");
    assert(net_send_message(0, 21, contacts[0].draft)); net_poll();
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
    net_close(); net_connect(); answer_stun(); pair_answer(id_a, uuid_b, &peer_a);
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
    api_answer.type = MATCH_REPLY_PEERS; api_answer.status = 200; api_answer.count = 2;
    strcpy(api_answer.peers[0].device, id_a); strcpy(api_answer.peers[0].name, "Ada");
    strcpy(api_answer.peers[1].device, id_b); strcpy(api_answer.peers[1].name, "Bruno");
    answer_api();
    strcpy(contacts[0].draft, "cancel A"); strcpy(contacts[1].draft, "send B");
    assert(net_send_message(0, 1, contacts[0].draft)); next_api();
    assert(strstr(api_body, "\"connect_to\":\"1111111111111111\""));
    net_cancel_send(); assert(net_send_message(1, 2, contacts[1].draft));
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 409; api_answer.type = MATCH_REPLY_ERROR;
    answer_api(); assert(!failed_count);
    next_api(); assert(strstr(api_body, "\"connect_to\":\"2222222222222222\""));
    /* 409 before any UDP send marks the send failed without a duplicate MATCH notification. */
    notifications = 0; notification[0] = 0;
    answer_api();
    assert(failed_count == 1 && !strcmp(failed_reason, "Contact busy; draft kept"));
    assert(!notifications && communication_outgoing == NO_PEER);
    /* Once 'M' went on the wire, link expiry + SELECT 409 must not claim known failure (!). */
    next_api(); pair_answer(id_b, uuid_b, &peer_b);
    wire(&peer_b, token_b, 'H', 0, &state_byte, 1);
    next_api();
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 500; api_answer.type = MATCH_REPLY_ERROR;
    strcpy(retry_instance, api_instance);
    answer_api();
    assert(pair_slot == NO_PEER && strcmp(instance, retry_instance));
    assert(net_send_message(1, 3, contacts[1].draft)); net_poll();
    assert(count_type('M') == 1 && communication_wire == 1);
    ticks = (uint16_t)(links[1].seen + DEADLINE - 1u); net_poll();
    assert(!links[1].stage);
    next_api(); assert(action == SELECT);
    memset(&api_answer, 0, sizeof api_answer); api_answer.status = 409; api_answer.type = MATCH_REPLY_ERROR;
    answer_api();
    assert(failed_count == 1 && communication_outgoing == 1);
    /* Rejected PAIR rotates instance and throttles repeated failure notifications. */
    net_cancel_send(); next_api();
    strcpy(retry_instance, api_instance); notifications = 0; notified = 0;
    pair_answer("abcdef0123456789", uuid_a, &peer_a);
    assert(notifications == 1 && notified == 1 && strcmp(instance, retry_instance));
    next_api();
    pair_answer("abcdef0123456789", uuid_a, &peer_a);
    assert(notifications == 1);
    net_close();
    invalid_message_bytes();
    expiry_during_http();
    favorite_reads();
    saved_entries();
    sixteen_peers();
    consent_and_block();
    session_pairing();
    forget_during_http();
    complete_refused();
    state_broadcast();
    chat_request();
    request_outcomes();
    puts("MATCH/STUN/UDP network boundary PASS");
    return 0;
}
