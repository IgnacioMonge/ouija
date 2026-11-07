/* Public MATCH discovery + persistent peer UDP. GPL-2.0-only. */
#include "app.h"
#include "ui.h"
#include "client_config.h"
#include "match_api.h"
#include "codec.h"
#include "history.h"
#include "spxn.h"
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

typedef struct {
    struct spxudp_endpoint endpoint;
    uint8_t token[16], stage;
    uint16_t seen, sent;
} Link;
static Link links[MAX_CONTACTS];
/* Last delivery per contact; kept across re-pairs and our reconnects. */
static uint16_t prev_id[MAX_CONTACTS];
static uint8_t prev_session[MAX_CONTACTS][SESSION];
static uint32_t session;
static const char *message_text; /* caller keeps it until ACK or cancel */
static const char hex_digits[] = "0123456789abcdef";
static const char favorites_path[] = "/OUIJAZX.FAV";
static const char favorites_magic[] = "OZF1";
static struct spxudp_socket udp;
static struct spxudp_endpoint stun, public_address, source, ntp;
static uint8_t packet[192], transaction[20];
static char serial[17], name[13], instance[33], body[384], info[65];
static char favorites[141];
static uint8_t favorites_ready;
static uint32_t random_state;
static uint16_t ticks, request_id, due, started, message_id, message_sent;
static uint16_t listed[MAX_CONTACTS];
static uint8_t active, phase, action, retry, stun_attempts, pair_slot = NO_PEER;
static uint8_t outgoing = NO_PEER, select_slot = NO_PEER, message_wire, notified;
static uint8_t clock_request[48];
static uint8_t ntp_available;
static uint16_t clock_due;
/* FuseX 0.8 DNS offload omits its SNI cache; UDP DNS populates it. */
#if OUIJA_LAB
static const struct spxudp_endpoint dns = {{8,8,8,8},53,0};
static const uint8_t dns_question[] = "\x05match\x0bspectranext\x03net\x00\x00\x01\x00\x01";
static uint8_t dns_id[2];
static void prime_dns(void)
{
    memset(packet, 0, 12);
    memcpy(packet, dns_id, 2); packet[2] = 1; packet[5] = 1;
    memcpy(packet + 12, dns_question, sizeof dns_question - 1);
    spxudp_sendto(&udp, packet, 12 + sizeof dns_question - 1, &dns);
    phase = 4; started = ticks;
}
#endif

static uint16_t elapsed(uint16_t then) { return (uint16_t)(ticks - then); }
static uint32_t random_word(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}
static void mix_entropy(const uint8_t *bytes)
{
    uint8_t i;
    for (i = 0; i < 16; i++) { random_state ^= bytes[i]; random_word(); }
}
static uint8_t valid_serial(const char *s)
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
static void fail(const char *message)
{
    if (!notified) { ui_notify(message); notified = 1; }
    phase = 0; due = 100;
}

static uint8_t favorite_checksum(void)
{
    uint8_t result = 0, i;
    for (i = 0; i < 140; i++) result ^= favorites[i];
    return result;
}
static void load_favorites(void)
{
    int16_t fd, n; uint8_t i, done = 0;
    memset(favorites, 0, sizeof favorites);
    /* Without slot 0 the file state is unknown: refuse writes that would replace it. */
    favorites_ready = spxf_select_slot(0) == SPXN_OK;
    if (!favorites_ready) return;
    fd = spxf_open(favorites_path, SPXF_RDONLY, 0);
    if (fd < 0) return;
    while (done < sizeof favorites) {
        n = spxf_read((uint8_t)fd, favorites + done, sizeof favorites - done);
        if (n <= 0 || n > (int16_t)(sizeof favorites - done)) {
            favorites_ready = 0; break;
        }
        done += (uint8_t)n;
    }
    spxf_close((uint8_t)fd);
    if (!favorites_ready || memcmp(favorites, favorites_magic, 4) ||
        favorite_checksum() != (uint8_t)favorites[140]) goto invalid;
    for (i = 0; i < MAX_CONTACTS; i++) {
        char *entry = favorites + 4 + i * 17;
        if (entry[16] || (entry[0] && !valid_serial(entry))) goto invalid;
    }
    return;
invalid:
    memset(favorites, 0, sizeof favorites);
}
uint8_t net_is_favorite(const char *id) __z88dk_fastcall
{
    uint8_t i;
    for (i = 0; i < MAX_CONTACTS; i++)
        if (!strcmp(favorites + 4 + i * 17, id)) return 1;
    return 0;
}
uint8_t net_set_favorite(uint8_t slot, uint8_t value) __z88dk_callee
{
    uint8_t i, at = NO_PEER; char old[17]; char *entry;
    if (!favorites_ready || slot >= MAX_CONTACTS || !contacts[slot].serial[0]) return 0;
    for (i = 0; i < MAX_CONTACTS; i++) {
        entry = favorites + 4 + i * 17;
        if (!strcmp(entry, contacts[slot].serial)) { at = i; break; }
        if (!entry[0] && at == NO_PEER) at = i;
    }
    if (at == NO_PEER) return !value;
    entry = favorites + 4 + at * 17; memcpy(old, entry, 17);
    if (value) strcpy(entry, contacts[slot].serial); else memset(entry, 0, 17);
    memcpy(favorites, favorites_magic, 4); favorites[140] = favorite_checksum();
    if (spxf_replace_atomic(favorites_path, "/OUIJAZX.FTMP", favorites, sizeof favorites) == SPXN_OK) return 1;
    memcpy(entry, old, 17); favorites[140] = favorite_checksum();
    return 0;
}
void net_cancel_send(void) { outgoing = NO_PEER; message_wire = 0; }
void net_forget(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return;
    memset(&links[slot], 0, sizeof links[slot]); listed[slot] = prev_id[slot] = 0;
    memset(prev_session[slot], 0, SESSION);
    if (pair_slot == slot) pair_slot = NO_PEER;
    /* A pending discovery reply may name this contact before the slot is reused. */
    match_api_close(); phase = due = 0; select_slot = NO_PEER; new_instance();
    action = ADVERTISE;
}
void net_close(void)
{
    match_api_close(); spxudp_close(&udp);
    active = phase = 0; pair_slot = NO_PEER;
    net_cancel_send(); memset(links, 0, sizeof links);
}

static uint8_t send_peer(uint8_t slot, uint8_t type, uint16_t id, const char *text)
{
    uint16_t size = 0;
    if (slot >= MAX_CONTACTS || !links[slot].stage) return 0;
    memcpy(packet, "OZ1", 3); packet[3] = type;
    memcpy(packet + 4, links[slot].token, 16);
    packet[20] = id; packet[21] = id >> 8;
    if (text) {
        size = strlen(text); if (size > TEXT_MAX) return 0;
        memcpy(packet + HEADER, &session, SESSION); memcpy(packet + HEADER + SESSION, text, size);
        size += SESSION;
    }
    else if (type != 'A') packet[HEADER + size++] = local_state;
    return spxudp_sendto(&udp, packet, HEADER + size, &links[slot].endpoint) == (int16_t)(HEADER + size);
}
uint8_t net_set_state(uint8_t state) __z88dk_fastcall
{
    uint8_t i;
    if (state > 2) return 0;
    /* The model applies the state before this broadcast returns. */
    local_state = state;
    for (i = 0; i < MAX_CONTACTS; i++) if (links[i].stage == 2) send_peer(i, 'P', 0, 0);
    due = 0; return 1;
}
uint8_t net_send_message(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{
    if (!active || slot >= MAX_CONTACTS || outgoing != NO_PEER || !id || !text[0] || strlen(text) > TEXT_MAX) return 0;
    outgoing = slot; message_id = id; message_text = text; message_sent = ticks - RETRY; message_wire = 0;
    if (!links[slot].stage) due = 0;
    return 1;
}

static uint8_t parse_stun(uint16_t length)
{
    uint16_t at = 20, size, type, total;
    uint8_t i;
    if (length < 20 || packet[0] != 1 || packet[1] != 1 || memcmp(packet + 4, transaction + 4, 16)) return 0;
    total = ((uint16_t)packet[2] << 8) | packet[3];
    if ((total & 3) || total != length - 20) return 0;
    while (at + 4 <= length) {
        type = ((uint16_t)packet[at] << 8) | packet[at + 1];
        size = ((uint16_t)packet[at + 2] << 8) | packet[at + 3]; at += 4;
        if (size > length - at) return 0;
        if (type == 0x20 && size == 8 && !packet[at] && packet[at + 1] == 1) {
            public_address.port = (((uint16_t)packet[at + 2] << 8) | packet[at + 3]) ^ 0x2112;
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
    spxudp_sendto(&udp, transaction, sizeof transaction, &stun);
    phase = 1; started = ticks; stun_attempts = 1;
}
static void build_request(void)
{
    char *p; uint8_t i;
    strcpy(body, "{\"service\":\"" OUIJA_SERVICE "\",\"device\":\"");
    strcat(body, serial); strcat(body, "\"");
    if (action == SELECT) { strcat(body, ",\"connect_to\":\""); strcat(body, contacts[select_slot].serial); strcat(body, "\""); }
    else if (action == COMPLETE) { strcat(body, ",\"connection\":\""); strcat(body, info); strcat(body, "\",\"connected\":true"); }
    else {
        strcat(body, ",\"name\":\"0|"); body[strlen(body) - 2] += local_state;
        strcat(body, name); strcat(body, "\",\"transport\":\"udp\"");
    }
    strcat(body, ",\"address\":{\"ip\":\""); p = body + strlen(body);
    for (i = 0; i < 4; i++) { p = decimal_digits(p, public_address.ip4be[i]); *p++ = i == 3 ? '"' : '.'; }
    strcpy(p, ",\"port\":"); p = decimal_digits(p + 8, public_address.port); *p++ = '}'; *p = 0;
    strcat(body, "}");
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
static void handle_reply(const MatchReply *reply)
{
    uint8_t i, slot, state; const char *display;
    phase = 0; due = 100;
    if (reply->type == MATCH_REPLY_ERROR) {
        if (reply->status == 409 || action == COMPLETE) {
            pair_slot = NO_PEER; new_instance();
        }
        if (reply->status == 409 && action == SELECT && outgoing != NO_PEER &&
            outgoing == select_slot && !links[outgoing].stage && !message_wire) {
            net_cancel_send(); app_send_failed("Contacto ocupado; borrador conservado"); return;
        }
        fail("MATCH no disponible; reintentando"); return;
    }
    if (action == COMPLETE) { notified = 0; pair_slot = NO_PEER; new_instance(); due = 1; return; }
    if (reply->type == MATCH_REPLY_PEERS) {
        notified = 0;
        for (i = 0; i < reply->count; i++) {
            if (!strcmp(reply->peers[i].device, serial)) continue;
            peer_name(reply->peers[i].name, &display, &state);
            slot = app_peer(reply->peers[i].device, display, 1);
            if (slot < MAX_CONTACTS) { listed[slot] = ticks; app_peer_state(slot, state, 1); }
        }
        if (!connected) app_ready(name);
        if (outgoing != NO_PEER && !links[outgoing].stage) due = 1;
    } else if (reply->type == MATCH_REPLY_PAIR) {
        if (!strcmp(reply->device, serial)) { new_instance(); fail("MATCH devolvio el propio dispositivo"); return; }
        peer_name(reply->name, &display, &state);
        slot = app_peer(reply->device, display, 1);
        if (slot == MAX_CONTACTS) {
            new_instance(); fail("No cabe otra conversacion"); return;
        }
        decode_token(reply->connection, links[slot].token);
        notified = 0;
        app_reset_receive(slot);
        links[slot].endpoint = reply->address;
        links[slot].stage = 1;
        links[slot].seen = ticks; links[slot].sent = ticks - RETRY;
        pair_slot = slot; strcpy(info, reply->connection);
        listed[slot] = ticks; app_peer_state(slot, state, 1);
        if (!connected) app_ready(name);
    }
}
static void udp_poll(void)
{
    int16_t flags, size; uint8_t i, type; uint16_t id;
    flags = spxudp_poll(&udp);
    if (flags < 0 || (flags & SPXN_POLLNVAL)) { net_close(); app_disconnect("Socket UDP perdido; usa RED > CONEC"); return; }
    if (!(flags & SPXN_POLLIN)) return;
    size = spxudp_recvfrom(&udp, packet, sizeof packet - 1, &source);
    if (size < 0) return;
    if (ntp_available && same_endpoint(&source, &ntp)) {
        uint32_t seconds; int32_t wall;
        if (size < 48 || (packet[0] & 0xc7) != 4 || ((packet[0] >> 3) & 7) < 3 ||
            ((packet[0] >> 3) & 7) > 4 || !packet[1] || packet[1] > 15 ||
            memcmp(packet + 24, clock_request + 40, 8)) return;
        seconds = ((uint32_t)packet[40] << 24) | ((uint32_t)packet[41] << 16) |
                  ((uint16_t)packet[42] << 8) | packet[43];
        if (seconds < 2208988800UL) return;
        wall = (int32_t)((seconds - 2208988800UL) % 86400UL) + OUIJA_UTC_OFFSET * 60L;
        if (wall < 0) wall += 86400L;
        if (wall >= 86400L) wall -= 86400L;
        app_time((uint8_t)(wall / 3600), (uint8_t)((wall / 60) % 60), (uint8_t)(wall % 60));
        return;
    }
    if (same_endpoint(&source, &stun)) {
        if (phase == 1 && parse_stun(size)) {
#if OUIJA_LAB
            dns_id[0] = transaction[8]; dns_id[1] = transaction[9];
            prime_dns();
#else
            issue_request();
#endif
        }
        return;
    }
#if OUIJA_LAB
    if (same_endpoint(&source, &dns)) {
        if (phase == 4 && size >= (int16_t)(12 + sizeof dns_question - 1 + 16) &&
            !memcmp(packet, dns_id, 2) && (packet[2] & 0x80) && !(packet[2] & 0x7a) && !(packet[3] & 15) &&
            !packet[4] && packet[5] == 1 && (packet[6] || packet[7]) &&
            !memcmp(packet + 12, dns_question, sizeof dns_question - 1)) issue_request();
        return;
    }
#endif
    if (size < HEADER || memcmp(packet, "OZ1", 3)) return;
    for (i = 0; i < MAX_CONTACTS; i++)
        if (links[i].stage && same_endpoint(&source, &links[i].endpoint) && !memcmp(packet + 4, links[i].token, 16)) break;
    if (i == MAX_CONTACTS) return;
    type = packet[3]; id = packet[20] | ((uint16_t)packet[21] << 8);
    if ((type == 'H' || type == 'R' || type == 'K' || type == 'P') && size == HEADER + 1 && packet[HEADER] <= 2) {
        links[i].seen = ticks; links[i].stage = 2;
        app_peer_state(i, packet[HEADER], 1);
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
            links[i].seen = ticks;
            send_peer(i, 'A', id, 0);
        }
    } else if (type == 'A' && size == HEADER && outgoing == i && message_id == id) {
        links[i].seen = ticks; net_cancel_send(); app_receipt(i, id);
    }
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
    if (spxn_detect() != 1) { app_disconnect("No se detecta el cartucho Spectranext"); return; }
    if (spxinfo_string(SPXINFO_STRING_SERIAL, info, sizeof info) != SPXN_OK || !valid_serial(info)) {
        app_disconnect("Firmware sin identidad MATCH"); return;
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
    load_favorites();
    if (!history_init()) { app_disconnect("No se puede abrir el historial RAM XFS"); return; }
    ntp_available = spxn_resolve("time.google.com", ntp.ip4be) == SPXN_OK;
    ntp.port = 123; ntp.local_port = 0; clock_due = 1;
    memset(clock_request, 0, sizeof clock_request); clock_request[0] = 0x23;
    for (i = 40; i < 48; i++) clock_request[i] = (uint8_t)random_word();
    if (spxn_resolve(OUIJA_STUN_HOST, stun.ip4be) != SPXN_OK || spxudp_open(&udp) != SPXN_OK) {
        app_disconnect("No se puede iniciar STUN UDP"); return;
    }
    stun.port = OUIJA_STUN_PORT; stun.local_port = 0;
    active = 1; ticks = request_id = 0; pair_slot = outgoing = NO_PEER; session = 0;
    memset(links, 0, sizeof links); memset(listed, 0, sizeof listed);
    action = ADVERTISE; retry = notified = 0; start_stun();
}
void net_poll(void)
{
    uint8_t i;
    if (!active) return;
    ++ticks; udp_poll(); if (!active) return;
    if (ntp_available && !--clock_due) {
        spxudp_sendto(&udp, clock_request, sizeof clock_request, &ntp); clock_due = 6000;
    }
    for (i = 0; i < MAX_CONTACTS; i++) {
        Link *link = &links[i];
        if (link->stage) {
            if (elapsed(link->seen) >= DEADLINE) {
                link->stage = 0; app_peer_state(i, contacts[i].state, 0);
                if (pair_slot == i) {
                    pair_slot = NO_PEER;
                    /* An in-flight HTTP request keeps its exact retry identity. */
                    if (phase != 2 && phase != 3) { new_instance(); action = ADVERTISE; }
                    due = 1;
                }
            } else if (elapsed(link->sent) >= (link->stage == 1 ? RETRY : 250)) {
                send_peer(i, link->stage == 1 ? 'H' : 'K', 0, 0); link->sent = ticks;
            }
        } else if (contacts[i].id && contacts[i].online && elapsed(listed[i]) >= 3000)
            app_peer_state(i, contacts[i].state, 0);
    }
    if (outgoing != NO_PEER && links[outgoing].stage == 2 && elapsed(message_sent) >= RETRY) {
        if (!session) {
            /* First transmission has the real pairing token; retries keep this session. */
            random_state ^= ((uint32_t)ticks << 16) ^ public_address.port;
            mix_entropy(links[outgoing].token); session = random_word() | 1;
        }
        if (send_peer(outgoing, 'M', message_id, message_text)) message_wire = 1;
        message_sent = ticks;
    }
    if (phase == 1) {
        if (elapsed(started) >= RETRY) {
            if (++stun_attempts > 4) { fail("STUN sin respuesta; reintentando"); return; }
            spxudp_sendto(&udp, transaction, sizeof transaction, &stun); started = ticks;
        }
#if OUIJA_LAB
    } else if (phase == 4) {
        if (elapsed(started) >= RETRY) {
            if (++stun_attempts > 4) { fail("DNS sin respuesta; reintentando"); return; }
            prime_dns();
        }
#endif
    } else if (phase == 2) {
        int8_t result = match_api_poll();
        if (result > 0) handle_reply(match_api_reply());
        else if (result < 0) { phase = 3; started = ticks; }
    } else if (phase == 3) {
        if (elapsed(started) < 50) return;
        if (!retry++) {
            if (match_api_start(body, instance, request_id) == 0) phase = 2;
            else started = ticks;
        } else { pair_slot = NO_PEER; new_instance(); fail("MATCH sin respuesta; reintentando"); }
    } else if (due) --due;
    else {
        if (pair_slot != NO_PEER) {
            if (links[pair_slot].stage != 2) return;
            action = COMPLETE;
        } else {
            action = outgoing != NO_PEER && !links[outgoing].stage ? SELECT : ADVERTISE;
            if (action == SELECT) select_slot = outgoing;
        }
        start_stun();
    }
}
