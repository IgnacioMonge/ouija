/* Public MATCH discovery + persistent peer UDP. GPL-2.0-only. */
#include "app.h"
#include "ui.h"
#include "client_config.h"
#include "match_api.h"
#include "codec.h"
#include "history.h"
#include "spxn.h"
#include "spxn_rom.h"
#include "spxn_stream.h"
#include "spxudp.h"
#include "spxinfo.h"
#include "spxf.h"
#include <string.h>

#define NO_PEER 255u
#define ADVERTISE 1u
#define SELECT 2u
#define COMPLETE 3u
#define HEADER 22
#define SESSION 4 /* 'M' payload: sender session nonce, then text */
#define RETRY 25u
#define DEADLINE 1500u
#define RING 8 /* advertise replies a request rings if its initiator never cancels */

typedef struct {
    struct spxudp_endpoint endpoint;
    uint8_t token[16], stage;
    uint16_t seen, sent;
} Link;
static Link links[MAX_CONTACTS];
static Link *link_at(uint8_t i) __z88dk_fastcall { return links + i; } /* as contact_at in app.c */
/* Last delivery per contact; kept across re-pairs and our reconnects. */
static uint16_t prev_id[MAX_CONTACTS];
static uint8_t prev_session[MAX_CONTACTS][SESSION];
static uint32_t session;
static const char *message_text; /* caller keeps it until ACK or cancel */
static const char hex_digits[] = "0123456789abcdef";
#define LIST_BYTES 141u
static const char *const list_files[] = {"/OUIJAZX.FAV", "/OUIJAZX.FTMP", "/OUIJAZX.BLK", "/OUIJAZX.BTMP"};
static const char list_magic[2][5] = {"OZF1", "OZB1"}; /* SDCC keeps one copy per literal use */
static struct spxudp_socket udp;
static struct spxudp_endpoint stun, public_address, source, ntp;
static uint8_t packet[192], transaction[20];
/* body fits the longest request: COMPLETE with a 32-character service. */
static char serial[17], name[13], instance[33], body[192], info[65];
static char favorites[LIST_BYTES], blocked[LIST_BYTES];
static uint8_t lists_ready[2]; /* unavailable, writable, or cached read-only */
static uint32_t random_state;
static uint16_t ticks, request_id, due, started, message_id, message_sent;
static uint16_t listed[MAX_CONTACTS];
static uint8_t active, phase, action, retry, stun_attempts, pair_slot = NO_PEER;
static uint8_t wanted; /* ENTER asked for a link: its SELECT has not been answered yet */
static uint8_t outgoing = NO_PEER, select_slot = NO_PEER, message_wire, notified, ring_slot = NO_PEER;
static uint8_t ring;
static uint8_t clock_request[48];
static uint8_t ntp_available;
static uint16_t clock_due;

static uint16_t elapsed(uint16_t then) __z88dk_fastcall { return (uint16_t)(ticks - then); }
static uint32_t random_word(void)
{
    if (!random_state) random_state = 1;
    random_state ^= random_state << 24;
    random_state ^= random_state >> 25;
    random_state ^= random_state << 3;
    return random_state;
}
static void mix_entropy(const uint8_t *bytes) __z88dk_fastcall
{
    uint8_t i;
    for (i = 0; i < 16; i++) { random_state ^= bytes[i]; random_word(); }
}
static uint8_t valid_serial(const char *s) __z88dk_fastcall
{
    uint8_t i;
    if (strlen(s) != 16) return 0;
    for (i = 0; i < 16; i++) if (hex_value(s[i]) > 15) return 0;
    return 1;
}
static void new_instance(void)
{
    uint8_t i; uint32_t value = 0;
    for (i = 0; i < 32; i++) {
        if (!(i & 7)) value = random_word();
        instance[i] = hex_digits[value & 15]; value >>= 4;
    }
    instance[32] = 0; request_id = 0;
}
static uint8_t same_endpoint(const struct spxudp_endpoint *a, const struct spxudp_endpoint *b)
{
    return a->port == b->port && !memcmp(a->ip4be, b->ip4be, 4);
}
static void fail(const char *message) __z88dk_fastcall
{
    /* A chat request does not outlive the failure, and it is always told. */
    if (!notified || wanted != NO_PEER) { ui_notify(message); notified = 1; }
    wanted = NO_PEER;
    phase = 0; due = 100;
}

static uint8_t list_checksum(const char *list) __z88dk_fastcall
{
    uint8_t result = 0, i;
    for (i = 0; i < 140; i++) result ^= list[i];
    return result;
}
/* List 0 = favourites, 1 = blocked devices: magic, eight NUL-terminated serials, XOR. */
#define LIST(l) ((l) ? blocked : favorites)
static uint8_t read_list(uint8_t l) __z88dk_fastcall
{
    char *list = (char *)packet, *entry;
    int16_t fd, n; uint8_t i = 0, done = 0, ok;
    /* Both callers run in the foreground, outside UDP packet processing. */
    memset(list, 0, LIST_BYTES);
    /* Without slot 0 the file state is unknown: refuse writes that would replace it.
       Only ENOENT is an empty list; any other failed open or read keeps the file read-only. */
    ok = spxf_select_slot(0) == SPXN_OK;
    spxn_rom_error_clear();
    fd = ok ? spxf_open(list_files[l << 1], SPXF_RDONLY, 0) : -1;
    if (fd >= 0) {
        while (done < LIST_BYTES) {
            n = spxf_read((uint8_t)fd, list + done, LIST_BYTES - done);
            if (n <= 0 || n > (int16_t)(LIST_BYTES - done)) { ok = 0; break; }
            done += (uint8_t)n;
        }
        if (spxf_close((uint8_t)fd) != SPXN_OK) ok = 0;
        if (ok && !memcmp(list, list_magic[l], 4) && list_checksum(list) == (uint8_t)list[140])
            for (entry = list + 4; i < MAX_CONTACTS && !entry[16] && (!entry[0] || valid_serial(entry)); ++i)
                entry += 17;
        if (i < MAX_CONTACTS) ok = 0;
    } else if (ok && spxn_rom_error() == ROM_ERR_ENOENT) {
        memcpy(list, list_magic[l], 4); list[140] = list_checksum(list);
    } else ok = 0;
    return ok;
}
static void load_list(uint8_t l) __z88dk_fastcall
{
    uint8_t ok = read_list(l);
    if (ok) memcpy(LIST(l), packet, LIST_BYTES);
    lists_ready[l] = ok;
}
static uint8_t list_has(uint8_t l, const char *id)
{
    uint8_t i; const char *entry = LIST(l) + 4;
    if (!lists_ready[l]) return 0;
    for (i = 0; i < MAX_CONTACTS; i++, entry += 17)
        if (!strcmp(entry, id)) return 1;
    return 0;
}
static uint8_t list_change(uint8_t l, uint8_t at, const char *id)
{
    uint8_t read_ok;
    char old[17], *list = LIST(l), *entry = list + 4 + at * 17;
    if (lists_ready[l] != 1) return lists_ready[l];
    memcpy(old, entry, 17);
    if (id) strcpy(entry, id); else memset(entry, 0, 17);
    list[140] = list_checksum(list);
    if (spxf_replace_atomic(list_files[l << 1], list_files[(l << 1) + 1], list, LIST_BYTES) == SPXN_OK)
        return 1;
    /* RENAME may have published NEW even when its verification fails. */
    read_ok = read_list(l);
    if (read_ok && !memcmp(list, packet, LIST_BYTES)) return 1;
    memcpy(entry, old, 17); list[140] = list_checksum(list);
    if (read_ok && !memcmp(list, packet, LIST_BYTES)) return 0;
    lists_ready[l] = SAVED_LIST_UNVERIFIED;
    return SAVED_LIST_UNVERIFIED;
}
uint8_t net_saved_ready(uint8_t l) __z88dk_fastcall { return l < 2 && lists_ready[l]; }
const char *net_saved_entry(uint8_t l, uint8_t index) __z88dk_callee
{
    const char *entry;
    if (!net_saved_ready(l) || index >= MAX_CONTACTS) return 0;
    entry = LIST(l) + 4 + index * 17;
    return *entry ? entry : 0;
}
uint8_t net_saved_remove(uint8_t l, uint8_t index) __z88dk_callee
{
    if (!net_saved_entry(l, index)) return 0;
    return list_change(l, index, 0);
}
static uint8_t list_set(uint8_t l, uint8_t slot, uint8_t value)
{
    uint8_t i, at = NO_PEER; char *list = LIST(l), *entry; const char *id;
    if (slot >= MAX_CONTACTS) return 0;
    if (lists_ready[l] != 1) return lists_ready[l];
    id = contact_at(slot)->serial;
    if (!id[0]) return 0;
    for (i = 0; i < MAX_CONTACTS; i++) {
        entry = list + 4 + i * 17;
        if (!strcmp(entry, id)) { at = i; break; }
        if (!entry[0] && at == NO_PEER) at = i;
    }
    if (at == NO_PEER) return !value;
    return list_change(l, at, value ? id : 0);
}
uint8_t net_is_favorite(const char *id) __z88dk_fastcall { return list_has(0, id); }
uint8_t net_set_favorite(uint8_t slot, uint8_t value) __z88dk_callee { return list_set(0, slot, value); }
/* Blocking matches the serial MATCH reports; MATCH does not authenticate it. */
uint8_t net_is_blocked(const char *id) __z88dk_fastcall { return list_has(1, id); }
uint8_t net_set_blocked(uint8_t slot, uint8_t value) __z88dk_callee { return list_set(1, slot, value); }
void net_cancel_send(void) { outgoing = NO_PEER; message_wire = 0; }
void net_forget(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return;
    memset(link_at(slot), 0, sizeof(Link)); prev_id[slot] = 0;
    listed[slot] = ticks; /* a row that stays (N, BLOCK) is not offline */
    memset(prev_session[slot], 0, SESSION);
    if (pair_slot == slot) pair_slot = NO_PEER;
    if (wanted == slot) wanted = NO_PEER;
    /* A pending discovery reply may name this contact before the slot is reused. */
    match_api_close(); phase = due = 0; select_slot = NO_PEER;
    if (ring_slot == slot) ring_slot = NO_PEER;
    if (ring_slot == NO_PEER) new_instance(); /* a new instance would release another contact's ringing PAIR */
    action = ADVERTISE;
}
void net_close(void)
{
    match_api_close(); spxudp_close(&udp);
    active = phase = 0; pair_slot = NO_PEER;
    net_cancel_send(); memset(links, 0, sizeof links);
    app_request_gone(ring_slot); ring_slot = NO_PEER; /* no session, no PAIR ringing */
}

/* The controller reads the destination when its worker sends, not when SENDTO returns:
   a new destination needs a frame after the last send, or the datagram before it would go
   there too. T-36: any frame counts, so sends in different polls need no wait of their own.
   Compare the endpoint value, because handle_reply can rewrite a slot in place before app_key. */
static struct spxudp_endpoint udp_to;
static uint8_t udp_frame;
static int16_t udp_send(const void *data, uint16_t size, const struct spxudp_endpoint *to)
{
    int16_t sent;
    if (!same_endpoint(to, &udp_to)) { if (rom_frames == udp_frame) frame_wait(); udp_to = *to; }
    sent = spxudp_sendto(&udp, data, size, to);
    udp_frame = rom_frames;
    return sent;
}

static uint8_t send_peer(uint8_t slot, uint8_t type, uint16_t id, const char *text)
{
    uint16_t size = 0;
    if (slot >= MAX_CONTACTS || !link_at(slot)->stage) return 0;
    memcpy(packet, "OZ1", 3); packet[3] = type;
    memcpy(packet + 4, link_at(slot)->token, 16);
    packet[20] = id; packet[21] = id >> 8;
    if (text) {
        size = strlen(text); if (size > TEXT_MAX) return 0;
        memcpy(packet + HEADER, &session, SESSION); memcpy(packet + HEADER + SESSION, text, size);
        size += SESSION;
    }
    else if (type != 'A') packet[HEADER + size++] = local_state;
    return udp_send(packet, HEADER + size, &link_at(slot)->endpoint) == (int16_t)(HEADER + size);
}
uint8_t net_set_state(uint8_t state) __z88dk_fastcall
{
    uint8_t i, j = 0;
    if (state > 2) return 0;
    /* The model applies the state before this returns. T-36: each linked contact hears it in
       the 'K' of its own next poll, one per poll, so no frame is waited for here (with 8
       contacts the 'P' broadcast held the UI for 7..8 frames). Peers read 'K' as 'P'. */
    local_state = state;
    for (i = 0; i < MAX_CONTACTS; i++) if (link_at(i)->stage == 2) link_at(i)->sent = ticks - 249u + j++;
    due = 0; return 1;
}
uint8_t net_send_message(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{
    if (!active || slot >= MAX_CONTACTS || outgoing != NO_PEER || !id || !text[0] || strlen(text) > TEXT_MAX) return 0;
    outgoing = slot; message_id = id; message_text = text; message_sent = ticks - RETRY; message_wire = 0;
    if (!link_at(slot)->stage) due = 0;
    return 1;
}

static uint16_t be16(uint16_t at) __z88dk_fastcall
{
    return ((uint16_t)packet[at] << 8) | packet[at + 1];
}
static uint8_t parse_stun(uint16_t length) __z88dk_fastcall
{
    uint16_t at = 20, size, type, total;
    uint8_t i;
    if (length < 20 || packet[0] != 1 || packet[1] != 1 || memcmp(packet + 4, transaction + 4, 16)) return 0;
    total = be16(2);
    if ((total & 3) || total != length - 20) return 0;
    while (at + 4 <= length) {
        type = be16(at);
        size = be16(at + 2); at += 4;
        if (size > length - at) return 0;
        if (type == 0x20 && size == 8 && !packet[at] && packet[at + 1] == 1) {
            public_address.port = be16(at + 2) ^ 0x2112;
            for (i = 0; i < 4; i++) public_address.ip4be[i] = packet[at + 4 + i] ^ transaction[4 + i];
            return public_address.port != 0;
        }
        at += (size + 3) & (uint16_t)~3;
    }
    return 0;
}
static void start_stun(void)
{
    uint8_t i; uint32_t value = 0;
    memset(transaction, 0, sizeof transaction);
    transaction[1] = 1; memcpy(transaction + 4, "\x21\x12\xa4\x42", 4);
    for (i = 8; i < 20; i++) {
        if (!(i & 3)) value = random_word();
        transaction[i] = value; value >>= 8;
    }
    udp_send(transaction, sizeof transaction, &stun);
    phase = 1; started = ticks; stun_attempts = 1;
}
static char *req_w;
static void add(const char *text) __z88dk_fastcall { while (*text) *req_w++ = *text++; }
static void build_request(void)
{
    uint8_t i;
    req_w = body;
    add("{\"service\":\"" OUIJA_SERVICE "\",\"device\":\"");
    add(serial); add("\"");
    if (action == SELECT) { add(",\"connect_to\":\""); add(contact_at(select_slot)->serial); add("\""); }
    else if (action == COMPLETE) { add(",\"connection\":\""); add(info); add("\",\"connected\":true"); }
    else {
        add(",\"name\":\"0|"); req_w[-2] += local_state;
        add(name); add("\",\"transport\":\"udp\"");
    }
    add(",\"address\":{\"ip\":\"");
    for (i = 0; i < 4; i++) { req_w = decimal_digits(req_w, public_address.ip4be[i]); *req_w++ = i == 3 ? '"' : '.'; }
    add(",\"port\":"); req_w = decimal_digits(req_w, public_address.port); add("}}"); *req_w = 0;
}
static void issue_request(void)
{
    if (!request_id || (request_id >= 65000 && action == ADVERTISE)) {
        random_state ^= ((uint32_t)public_address.port << 16) | ticks;
        new_instance();
    }
    ++request_id; build_request(); retry = 0;
    phase = 2;
    if (match_api_start(body, instance, request_id) < 0) { phase = 3; started = ticks; }
}
static void peer_name(const char *advertised, const char **out, uint8_t *state)
{
    *state = 0; *out = advertised;
    if (advertised[0] >= '0' && advertised[0] <= '2' && advertised[1] == '|') {
        *state = advertised[0] - '0'; *out += 2;
    }
}
static void decode_token(const char *uuid, uint8_t *out)
{
    uint8_t i;
    /* MATCH validates the canonical UUID before exposing a PAIR reply. */
    for (i = 0; i < 16; i++) {
        if (*uuid == '-') uuid++;
        out[i] = (hex_value(uuid[0]) << 4) | hex_value(uuid[1]); uuid += 2;
    }
}
/* The pairing with this contact is over without a link; a new instance releases MATCH. */
static void end_pair(uint8_t slot) __z88dk_fastcall
{
    link_at(slot)->stage = 0;
    if (pair_slot == slot) {
        pair_slot = NO_PEER;
        /* An in-flight HTTP request keeps its exact retry identity. */
        if (phase != 2 && phase != 3) { new_instance(); action = ADVERTISE; }
        due = 1;
    }
}
static void handle_reply(const MatchReply *reply) __z88dk_fastcall
{
    uint8_t i, slot, state, held = ring_slot, asked = action == SELECT && wanted == select_slot;
    const char *display; Link *link;
    phase = 0; due = 100; ring_slot = NO_PEER;
    /* The UDP link is already up, so any COMPLETE reply ends the pairing alike. A peer that completed
       first and re-registered makes MATCH answer 409 peer_cancelled (work/t24/match-complete.json). */
    if (action == COMPLETE) { notified = 0; pair_slot = NO_PEER; new_instance(); due = 1; return; }
    /* A PAIR settles ENTER's SELECT or, when it names someone else, leaves it standing. */
    if (asked && reply->type != MATCH_REPLY_PAIR) { wanted = NO_PEER; app_answer(select_slot, " is not available"); }
    if (reply->type == MATCH_REPLY_ERROR) {
        /* A refused SELECT or a failing MATCH says nothing about the PAIR that rings. */
        if (action == SELECT || reply->status != 409) ring_slot = held;
        if (reply->status == 409) {
            if (held == NO_PEER) { pair_slot = NO_PEER; new_instance(); } /* a new one would release the ring */
            /* Our send's SELECT is refused now, ringing or not: no 30 s wait for its ACK. */
            if (action == SELECT && outgoing != NO_PEER && outgoing == select_slot &&
                !link_at(outgoing)->stage && !message_wire) {
                net_cancel_send(); app_send_failed("Contact busy; draft kept"); return;
            }
            /* The initiator gave up: MATCH answers 409 peer_cancelled once, then lists again. */
            if (held != NO_PEER) return;
        }
        if (asked) return;
        fail("MATCH unavailable; retrying"); return;
    }
    if (reply->type == MATCH_REPLY_PEERS) {
        notified = 0;
        for (i = 0; i < reply->count; i++) {
            /* Blocked devices stay listed so USERS > UNBLCK can reach them; their PAIR is dropped. */
            if (!strcmp(reply->peers[i].device, serial)) continue;
            peer_name(reply->peers[i].name, &display, &state);
            slot = app_peer(reply->peers[i].device, display, 1);
            if (slot < MAX_CONTACTS) { listed[slot] = ticks; app_peer_state(slot, state, 1); }
        }
        if (!connected) app_ready(name);
        if (wanted != NO_PEER || (outgoing != NO_PEER && !link_at(outgoing)->stage)) due = 1;
    } else if (reply->type == MATCH_REPLY_PAIR) {
        if (!strcmp(reply->device, serial)) { new_instance(); fail("MATCH returned this device"); return; }
        /* An uncompleted PAIR stays at MATCH (others then get 409 peer_busy) and returns on
           every advertise until this client re-registers; a new instance releases it. */
        if (list_has(1, reply->device)) { new_instance(); return; }
        peer_name(reply->name, &display, &state);
        slot = app_peer(reply->device, display, 1);
        if (slot == MAX_CONTACTS) {
            new_instance(); fail("No room for another chat"); return;
        }
        listed[slot] = ticks; app_peer_state(slot, state, 1);
        if (!connected) app_ready(name);
        link = link_at(slot);
        decode_token(reply->connection, link->token);
        link->endpoint = reply->address;
        /* Two crossed ENTERs: this PAIR is the one this client asked for, whoever opened it. */
        if ((action != SELECT || slot != select_slot) && wanted != slot && trust[slot] != TRUST_ACCEPTED) {
            /* Hold the request: ACEPT or a reply within RING completes this same PAIR. */
            if (strcmp(info, reply->connection)) { strcpy(info, reply->connection); ring = 0; app_request(slot); }
            else if (++ring >= RING) { new_instance(); return; }
            ring_slot = slot; return;
        }
        notified = 0;
        app_reset_receive(slot);
        if (wanted == slot) wanted = NO_PEER;
        link->stage = 1;
        link->seen = ticks; link->sent = ticks - RETRY;
        pair_slot = slot; strcpy(info, reply->connection);
    }
}
static void udp_poll(void)
{
    int16_t flags, size; uint8_t i, type; uint16_t id; Link *link;
    flags = spxudp_poll(&udp);
    if (flags < 0 || (flags & SPXN_POLLNVAL)) { net_close(); app_disconnect("UDP socket lost; use STATUS > ONLINE"); return; }
    if (!(flags & SPXN_POLLIN)) return;
    size = spxudp_recvfrom(&udp, packet, sizeof packet - 1, &source);
    if (size < 0) return;
    if (ntp_available && same_endpoint(&source, &ntp)) {
        uint8_t hms[3];
        /* Server replies only: no leap warning, NTP version 3 or 4, stratum 1..15. */
        if (size < 48 || (packet[0] != 0x1c && packet[0] != 0x24) || (uint8_t)(packet[1] - 1) > 14 ||
            memcmp(packet + 24, clock_request + 40, 8)) return;
        /* Unix seconds: from 2036 (NTP era 1) the subtraction wraps as the real count does.
           The offset in minutes becomes quarters of a second within a day, never negative. */
        day_time((((uint32_t)be16(40) << 16) | be16(42)) - 2208988800UL,
                 (uint16_t)((OUIJA_UTC_OFFSET * 15L % 21600 + 21600) % 21600), hms);
        app_time(hms[0], hms[1], hms[2]);
        return;
    }
    if (same_endpoint(&source, &stun)) {
        if (phase == 1 && parse_stun(size)) issue_request();
        return;
    }
    if (size < HEADER || memcmp(packet, "OZ1", 3)) return;
    for (i = 0; i < MAX_CONTACTS; i++)
        if (link_at(i)->stage && same_endpoint(&source, &link_at(i)->endpoint) && !memcmp(packet + 4, link_at(i)->token, 16)) break;
    if (i == MAX_CONTACTS) return;
    link = link_at(i);
    type = packet[3]; id = packet[20] | ((uint16_t)packet[21] << 8);
    /* Minimum sizes only: RECVFROM may join the datagrams queued behind this one (T-29).
       'M' keeps its bounds, as it has no length field to cut at. */
    if ((type == 'H' || type == 'R' || type == 'K' || type == 'P') && size > HEADER && packet[HEADER] <= 2) {
        link->seen = ticks; link->stage = 2;
        app_peer_state(i, packet[HEADER], 1);
        app_linked(i);
        if (type == 'H') send_peer(i, 'R', 0, 0);
    } else if (type == 'M' && id && size > HEADER + SESSION && size <= HEADER + SESSION + TEXT_MAX) {
        uint8_t at, repeat;
        for (at = HEADER + SESSION; at < size; ++at) if (packet[at] < 32 || packet[at] > 126) return;
        packet[size] = 0;
        /* (session, id) names one delivery: ids rise within a sender session and a
           restarted sender draws a new session, so equal ids or texts cannot collide. */
        repeat = !memcmp(packet + HEADER, prev_session[i], SESSION) && id <= prev_id[i];
        if (repeat || app_receive(i, id, (const char *)packet + HEADER + SESSION)) {
            if (!repeat) { memcpy(prev_session[i], packet + HEADER, SESSION); prev_id[i] = id; }
            link->seen = ticks;
            send_peer(i, 'A', id, 0);
        }
    } else if (type == 'A' && outgoing == i && message_id == id) {
        link->seen = ticks; net_cancel_send(); app_receipt(i, id);
    } else if (type == 'X' && link->stage == 1) {
        /* No exact size: RECVFROM may join the repeats queued behind this one. */
        end_pair(i);
        if (outgoing == i) { net_cancel_send(); app_send_failed(0); }
        app_answer(i, " rejected your request");
    }
}
uint8_t net_request(uint8_t slot) __z88dk_fastcall
{
    if (!active || !contact_at(slot)->online || (wanted != NO_PEER && wanted != slot)) return 0;
    if (!link_at(slot)->stage) { wanted = slot; due = 0; }
    return 1;
}
void net_reject(uint8_t slot) __z88dk_fastcall
{
    uint8_t i;
    /* The requester is calling this address: it hears the answer through its own hole. */
    link_at(slot)->stage = 1;
    for (i = 0; i < 3; ++i) send_peer(slot, 'X', 0, 0);
    net_forget(slot);
}
void spxn_send_idle(void)
{
    frame_wait(); ui_tick();
    /* Never re-enters MATCH (phase is 2/3 here). UDP may store, render or close the
       stream; a closed stream fails the stalled send with SPXN_EBADSTATE. */
    if (active && udp.open) udp_poll();
}
void net_connect(void)
{
    uint8_t i; uint16_t frame_seed = 1;
    if (spxn_detect() != 1) { app_disconnect("Spectranext cartridge not found"); return; }
    if (spxinfo_string(SPXINFO_STRING_SERIAL, info, sizeof info) != SPXN_OK || !valid_serial(info)) {
        app_disconnect("Firmware has no MATCH identity"); return;
    }
    for (i = 0; i < 16; i++) serial[i] = hex_digits[hex_value(info[i])];
    serial[16] = 0;
    strcpy(name, OUIJA_NAME);
    if (!name[0]) {
        if (spxinfo_string(SPXINFO_STRING_MATCH_NAME, info, sizeof info) != SPXN_OK) strcpy(info, serial);
        for (i = 0; i < 12 && info[i]; i++) name[i] = (info[i] >= 32 && info[i] <= 126 && info[i] != '"' && info[i] != '\\') ? info[i] : '_';
        name[i] = 0;
    }
#ifndef OUIJA_HOST
    frame_seed = *(volatile uint16_t *)23672;
#endif
    random_state = 0x4f5a3101UL ^ frame_seed;
    mix_entropy((const uint8_t *)serial);
    load_list(0); load_list(1);
    if (!lists_ready[0] || !lists_ready[1]) {
        app_disconnect("Saved lists unreadable; retry ONLINE"); return;
    }
    if (!history_init()) { app_disconnect("Cannot open the XFS history"); return; }
    ntp_available = spxn_resolve("time.google.com", ntp.ip4be) == SPXN_OK;
    ntp.port = 123; ntp.local_port = 0; clock_due = 1;
    memset(clock_request, 0, sizeof clock_request); clock_request[0] = 0x23;
    for (i = 40; i < 48; i++) clock_request[i] = (uint8_t)random_word();
    if (spxn_resolve(OUIJA_STUN_HOST, stun.ip4be) != SPXN_OK || spxudp_open(&udp) != SPXN_OK) {
        app_disconnect("Cannot start UDP STUN"); return;
    }
    stun.port = OUIJA_STUN_PORT; stun.local_port = 0;
    active = 1; ticks = request_id = 0; pair_slot = outgoing = wanted = NO_PEER; session = 0; info[0] = 0;
    memset(links, 0, sizeof links); memset(listed, 0, sizeof listed);
    action = ADVERTISE; retry = notified = 0; start_stun();
}
void net_poll(void)
{
    uint8_t i;
    if (!active) return;
    ++ticks; udp_poll(); if (!active) return;
    if (ntp_available && !--clock_due) {
        udp_send(clock_request, sizeof clock_request, &ntp); clock_due = 6000;
    }
    for (i = 0; i < MAX_CONTACTS; i++) {
        Link *link = link_at(i);
        Contact *c = contact_at(i);
        if (link->stage) {
            if (elapsed(link->seen) >= DEADLINE) {
                if (link->stage == 1) app_answer(i, " did not answer");
                end_pair(i); app_peer_state(i, c->state, 0);
            } else if (elapsed(link->sent) >= (link->stage == 1 ? RETRY : 250)) {
                send_peer(i, link->stage == 1 ? 'H' : 'K', 0, 0); link->sent = ticks;
            }
        } else if (c->id && c->online && elapsed(listed[i]) >= 3000)
            app_peer_state(i, c->state, 0);
    }
    if (outgoing != NO_PEER && link_at(outgoing)->stage == 2 && elapsed(message_sent) >= RETRY) {
        if (!session) {
            /* First transmission has the real pairing token; retries keep this session. */
            random_state ^= ((uint32_t)ticks << 16) ^ public_address.port;
            mix_entropy(link_at(outgoing)->token); session = random_word() | 1;
        }
        if (send_peer(outgoing, 'M', message_id, message_text)) message_wire = 1;
        message_sent = ticks;
    }
    if (phase == 1) {
        if (elapsed(started) >= RETRY) {
            if (++stun_attempts > 4) { fail("No STUN reply; retrying"); return; }
            udp_send(transaction, sizeof transaction, &stun); started = ticks;
        }
    } else if (phase == 2) {
        int8_t result = match_api_poll();
        if (result > 0) {
            i = ring_slot;
            handle_reply(match_api_reply());
            if (ring_slot != i) app_request_gone(i); /* this reply ended that ring */
        }
        else if (result < 0) { phase = 3; started = ticks; }
    } else if (phase == 3) {
        if (elapsed(started) < 50) return;
        if (!retry++) {
            if (match_api_start(body, instance, request_id) == 0) phase = 2;
            else started = ticks;
        } else {
            /* The new instance releases a ringing PAIR too: its row stops asking, as in net_close. */
            pair_slot = NO_PEER; new_instance();
            app_request_gone(ring_slot); ring_slot = NO_PEER;
            fail("No MATCH reply; retrying");
        }
    } else if (due) --due;
    else {
        if (pair_slot != NO_PEER) {
            if (link_at(pair_slot)->stage != 2) return;
            action = COMPLETE;
        } else {
            /* Replying to a ringing request takes its PAIR from the next advertise. */
            i = wanted != NO_PEER ? wanted : outgoing;
            action = i != NO_PEER && !link_at(i)->stage && i != ring_slot ? SELECT : ADVERTISE;
            if (action == SELECT) select_slot = i;
        }
        start_stun();
    }
}
