/* Public MATCH discovery + persistent peer UDP. GPL-2.0-only. */
#include "peer_directory.h"
#include "client_limits.h"
#include "net.h"
#include "frame.h"
#include "session_events.h"
#include "link_events.h"
#include "communication.h"
#include "client_config.h"
#include "match_api.h"
#include "codec.h"
#include "spxn.h"
#include "spxn_stream.h"
#include "spxudp.h"
#include "spxinfo.h"
#include <stddef.h>
#include <string.h>

#define NO_PEER 255u
#define LEAVE 0u
#define ADVERTISE 1u
#define SELECT 2u
#define COMPLETE 3u
#define HEADER 22
#define DEADLINE 750u /* 15 s: three keepalives lost */
#define LOBBY_PEERS 2u /* MATCH rows processed per frame */
#define POLL 50u      /* frames between lobby replies and the next request */
#define STUN_EVERY 1000u /* 20 s: the public address is reused, and the NAT mapping kept */
/* A chat request waits 60 s for an answer (user decision 2026-12-07). The ringing side gives up a little
   earlier, counted from its first advertise, so a late Y never meets an initiator that left. */
#define ASK_DEADLINE 3000u
#define RING_TIME (ASK_DEADLINE - 250u)

/* A link belongs to a directory slot (owner = slot + 1) and needs a chat, so MAX_CHATS of them
   carry traffic; the spare one holds the PAIR of a ringing request. An entry at stage 0 is free
   to take. A slot without an entry reads as no_link, which stays all zero. */
#define LINKS (MAX_CHATS + 1)
typedef struct {
    struct spxudp_endpoint endpoint;
    uint8_t token[16], stage, owner;
    uint16_t seen, sent;
    uint8_t peer_fav; /* the peer's last favourite byte: 0 unknown, 1 not a favourite, 2 favourite */
} Link;
static Link links[LINKS], no_link;
#ifdef OUIJA_HOST
static Link *link_at(uint8_t slot) __z88dk_fastcall
{
    Link *link = links;
    uint8_t i;
    for (++slot, i = LINKS; i; --i, ++link) if (link->owner == slot) return link;
    return &no_link;
}
#else
OUIJA_STATIC_ASSERT(link_layout, sizeof(Link) == 31 && offsetof(Link, stage) == 24 && offsetof(Link, owner) == 25 &&
    offsetof(Link, peer_fav) == 30 && LINKS == 13);
/* Also returns Z when the slot has a link: link_take relies on it. */
static Link *link_at(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld a,l
        inc a
        ld hl,_links+25
        ld de,31
        ld b,13
    la_link:
        cp (hl)
        jr z,la_found
        add hl,de
        djnz la_link
        ld hl,_no_link              ; NZ from the last owner
        ret
    la_found:
        ld de,-25
        add hl,de                   ; keeps Z
        ret
    __endasm;
}
#endif
#ifdef OUIJA_HOST
static Link *link_take(uint8_t slot) __z88dk_fastcall
{
    Link *link = link_at(slot);
    uint8_t i;
    if (link != &no_link) return link;
    for (link = links, i = LINKS; i; --i, ++link)
        if (!link->stage) { memset(link, 0, sizeof *link); link->owner = slot + 1; return link; }
    return &no_link; /* unreachable: at most MAX_CHATS links carry traffic */
}
#else
static Link *link_take(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        ld c,l
        call _link_at
        ret z
        ld hl,_links+24
        ld de,31
        ld b,13
    lt_link:
        ld a,(hl)
        or a
        jr z,lt_free
        add hl,de
        djnz lt_link
        ld hl,_no_link              ; unreachable: at most MAX_CHATS links carry traffic
        ret
    lt_free:
        ld de,-24
        add hl,de
        push hl
        ld b,31
    lt_clear:
        ld (hl),a
        inc hl
        djnz lt_clear
        ld de,-6
        add hl,de
        inc c
        ld (hl),c                   ; owner
        pop hl
        ret
    __endasm;
}
#endif
static const char hex_digits[] = "0123456789abcdef";
static struct spxudp_socket udp;
static struct spxudp_endpoint stun, public_address, source, ntp;
static uint8_t packet[148];
/* Retry JSON is rebuilt in MATCH's scratch; freeze fields the UI can change. */
static struct { uint8_t stun[20], state; char name[13]; } discovery_request;
OUIJA_STATIC_ASSERT(request_fits_scratch, 159u + sizeof(OUIJA_SERVICE) <= MATCH_API_REQUEST_BYTES);
static char serial[17], name[13], default_name[13], instance[33], pair_id[sizeof(((MatchReply *)0)->u.pair.connection)];
static uint32_t random_state;
static uint16_t ticks, request_id, due, started;
static uint8_t active, phase, action, retry, stun_attempts, pair_slot = NO_PEER;
static uint8_t wanted = NO_PEER; /* ENTER asked for a link: its SELECT has not been answered yet */
static uint8_t select_slot = NO_PEER, notified, failures, ring_slot = NO_PEER;
/* The last PAIR is the one this client's SELECT opened. No request goes out while a link is at
   stage 1, so no later PAIR changes it under that link. */
static uint8_t pair_mine;
static uint16_t ring_at;
static uint8_t clock_cookie[8];
static uint8_t ntp_available;
static int8_t utc_hours = (int8_t)(OUIJA_UTC_OFFSET / 60);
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
#ifdef OUIJA_HOST
static void new_instance(void)
{
    uint8_t i; uint32_t value = 0;
    for (i = 0; i < 32; i++) {
        if (!(i & 7)) value = random_word();
        instance[i] = hex_digits[value & 15]; value >>= 4;
    }
    instance[32] = 0; request_id = 0;
}
#else
/* Four random words, each as its eight hex digits from the lowest one. */
static void new_instance(void) __naked
{
    __asm
        ld de,_instance
        ld b,4
    ni_word:
        push bc
        push de
        call _random_word           ; DEHL
        ld b,h
        ld c,l
        pop hl
        ld a,c
        call ni_byte
        ld a,b
        call ni_byte
        ld a,e
        call ni_byte
        ld a,d
        call ni_byte
        ex de,hl
        pop bc
        djnz ni_word
        xor a
        ld (de),a
        ld h,a
        ld l,a
        ld (_request_id),hl
        ret
    ni_byte:                        ; A = byte, HL = where its two digits go, low one first
        push af
        call ni_digit
        pop af
        rrca
        rrca
        rrca
        rrca
    ni_digit:
        and 15
        cp 10
        jr c,ni_decimal
        add a,39
    ni_decimal:
        add a,48
        ld (hl),a
        inc hl
        ret
    __endasm;
}
#endif
OUIJA_STATIC_ASSERT(remote_endpoint_layout, offsetof(struct spxudp_endpoint, ip4be) == 0 &&
    offsetof(struct spxudp_endpoint, port) == 4 && offsetof(struct spxudp_endpoint, local_port) == 6);
#ifdef OUIJA_HOST
static uint8_t same_endpoint(const struct spxudp_endpoint *a, const struct spxudp_endpoint *b) __z88dk_callee
{
    return a->port == b->port && !memcmp(a->ip4be, b->ip4be, 4);
}
#else
static uint8_t same_endpoint(const struct spxudp_endpoint *a, const struct spxudp_endpoint *b) __naked __z88dk_callee
{
    (void)a; (void)b;
    __asm
        pop bc
        pop hl
        pop de
        push bc
        ld b,6                      ; remote IPv4 and port
    ep_compare:
        ld a,(de)
        cp (hl)
        jr nz,ep_diff
        inc de
        inc hl
        djnz ep_compare
        ld l,1
        ret
    ep_diff:
        ld l,0
        ret
    __endasm;
}
#endif
static uint16_t stun_at;
static uint8_t stun_fresh;
/* MATCH answers a burst with 503/429; one such reply is not an outage. Each failure in a row
   waits one more POLL before the next request (at most FAIL_SILENT of them), and the notice
   appears only from the FAIL_SILENT-th. A reply resets the count. */
#define FAIL_SILENT 3u
static void fail(uint8_t event) __z88dk_fastcall
{
    uint8_t outage;
    stun_fresh = 0; /* a failure may be a new address: ask STUN again */
    if (failures < FAIL_SILENT) ++failures;
    outage = !app_is_ready() || failures == FAIL_SILENT;
    if (outage) app_lobby_phase(LOBBY_RETRYING);
    /* A chat request does not outlive the failure, and it is always told. */
    if ((!notified && outage) || wanted != NO_PEER) {
        app_link_event(NO_PEER, event); if (outage) notified = 1;
    }
    wanted = NO_PEER;
    phase = 0; due = POLL * failures;
}

static uint8_t connection_send_peer(uint8_t slot, uint8_t type, uint16_t id, uint8_t size) __z88dk_callee;

static void clear_peer_link(uint8_t slot) __z88dk_fastcall
{
    Link *link = link_at(slot);
    uint8_t i;
    if (link->stage == 2)
        for (i = 0; i < 3; ++i) connection_send_peer(slot, 'C', 0, 0);
    memset(link, 0, sizeof(Link));
    communication_forget(slot);
}

void net_forget(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return;
    clear_peer_link(slot);
    if (pair_slot == slot) pair_slot = NO_PEER;
    if (wanted == slot) wanted = NO_PEER;
    /* A pending discovery reply may name this contact before the slot is reused. */
    match_api_close(); phase = due = 0; select_slot = NO_PEER;
    if (ring_slot == slot) ring_slot = NO_PEER;
    if (ring_slot == NO_PEER && pair_slot == NO_PEER) new_instance(); /* a new instance would release another contact's ringing or pending PAIR */
    action = ADVERTISE;
}
void net_block(uint8_t slot) __z88dk_fastcall
{
    if (slot >= MAX_CONTACTS) return;
    if (pair_slot == slot || ring_slot == slot || wanted == slot ||
        (phase && action == SELECT && select_slot == slot)) net_forget(slot);
    else clear_peer_link(slot); /* handle_reply checks the stored block before accepting a PAIR. */
}
void net_forget_all(void) { communication_forget_all(); }
void net_cancel_send(void) { communication_cancel(); }
static int8_t send_request(void);
/* DISCNT: linked peers hear 'Q' twice and MATCH drops the advert now, not after its TTL. The
   wait for MATCH's answer is bounded to one second. */
static void leave(void)
{
    uint8_t i;
    int8_t result;
    Link *link;
    for (link = links, i = LINKS; i; --i, ++link)
        if (link->stage == 2) {
            connection_send_peer(link->owner - 1, 'Q', 0, 0); connection_send_peer(link->owner - 1, 'Q', 0, 0);
        }
    match_api_close(); action = LEAVE; ++request_id;
    if (send_request() < 0) return;
    for (i = POLL; i; --i) {
        while ((result = match_api_poll()) == MATCH_API_PEER) {}
        if (result) return;
        app_idle();
    }
}
void net_close(void)
{
    uint8_t was_active = active;
    active = 0; /* A stalled LEAVE can yield: its idle callback must not re-enter UDP/close. */
    if (was_active && udp.open) leave();
    match_api_close(); spxudp_close(&udp);
    active = phase = 0; pair_slot = wanted = NO_PEER;
    net_cancel_send(); memset(links, 0, sizeof links);
    app_request_gone(ring_slot); ring_slot = NO_PEER; /* no session, no PAIR ringing */
}

/* The controller reads the destination when its worker sends, not when SENDTO returns:
   a new destination needs a frame after the last send, or the datagram before it would go
   there too. T-36: any frame counts, so sends in different polls need no wait of their own.
   Compare the endpoint value, because handle_reply can rewrite a slot in place before app_key. */
static struct spxudp_endpoint udp_to;
static uint8_t udp_frame;
static int16_t udp_send(const void *data, uint16_t size, const struct spxudp_endpoint *to) __z88dk_callee
{
    int16_t sent;
    if (!same_endpoint(to, &udp_to)) { if (rom_frames == udp_frame) app_idle(); udp_to = *to; }
    sent = spxudp_sendto(&udp, data, size, to);
    udp_frame = rom_frames;
    return sent;
}

static uint8_t connection_send_peer(uint8_t slot, uint8_t type, uint16_t id, uint8_t size) __z88dk_callee
{
    const Link *link = link_at(slot);
    if (!link->stage) return 0;
    memcpy(packet, "OZ1", 3); packet[3] = type;
    memcpy(packet + 4, link->token, 16);
    packet[20] = id; packet[21] = id >> 8;
    if (type != 'M' && type != 'A') { /* a control has no payload: the state, then the favourite byte */
        packet[HEADER] = peer_local_state();
        packet[HEADER + 1] = (peer_presence(slot) & PEER_FAVORITE) != 0; /* older clients read only the state */
        size = 2;
    }
    return udp_send(packet, HEADER + size, &link->endpoint) == (int16_t)(HEADER + size);
}
#ifdef OUIJA_HOST
static uint32_t connection_nonce(uint8_t slot) __z88dk_fastcall
{
    /* First transmission has the real pairing token; retries keep this session. */
    random_state ^= ((uint32_t)ticks << 16) ^ public_address.port;
    mix_entropy(link_at(slot)->token);
    return random_word() | 1;
}
#else
OUIJA_STATIC_ASSERT(nonce_token_offset, offsetof(Link, token) == 8);
static uint32_t connection_nonce(uint8_t slot) __naked __z88dk_fastcall
{
    (void)slot;
    __asm
        push hl
        ld hl,(_ticks)
        ld de,(_random_state+2)
        ld a,l
        xor e
        ld l,a
        ld a,h
        xor d
        ld h,a
        ld (_random_state+2),hl
        ld hl,(_public_address+4)
        ld de,(_random_state)
        ld a,l
        xor e
        ld l,a
        ld a,h
        xor d
        ld h,a
        ld (_random_state),hl
        pop hl
        call _link_at
        ld bc,8
        add hl,bc
        call _mix_entropy
        call _random_word
        set 0,l
        ret
    __endasm;
}
#endif
uint8_t net_set_state(uint8_t state) __z88dk_fastcall
{
    uint8_t i, j = 0;
    if (state > 2) return 0;
    /* Schedule a 'K' per poll. The controller commits the approved state to the
       directory before the next poll reads it. No frame wait on the key path. */
    for (i = 0; i < LINKS; i++) if (links[i].stage == 2) links[i].sent = ticks - 249u + j++;
    due = 0; return 1;
}
uint8_t net_send_message(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{
    if (!active || !communication_queue(slot, id, text, ticks)) return 0;
    if (!link_at(slot)->stage) due = 0;
    return 1;
}

static uint16_t be16(uint16_t at) __z88dk_fastcall
{
    return ((uint16_t)packet[at] << 8) | packet[at + 1];
}
#ifdef OUIJA_HOST
static uint8_t parse_stun(uint16_t length) __z88dk_fastcall
{
    uint16_t at = 20, size, type, total;
    uint8_t i;
    if (length < 20 || length >= sizeof packet || packet[0] != 1 || packet[1] != 1 || memcmp(packet + 4, discovery_request.stun + 4, 16)) return 0;
    total = be16(2);
    if ((total & 3) || total != length - 20) return 0;
    while (at + 4 <= length) {
        type = be16(at);
        size = be16(at + 2); at += 4;
        if (size > length - at) return 0;
        if (type == 0x20 && size == 8 && !packet[at] && packet[at + 1] == 1) {
            public_address.port = be16(at + 2) ^ 0x2112;
            for (i = 0; i < 4; i++) public_address.ip4be[i] = packet[at + 4 + i] ^ discovery_request.stun[4 + i];
            return public_address.port != 0;
        }
        at += (size + 3) & (uint16_t)~3;
    }
    return 0;
}
#else
/* UDP gives at most 147 bytes; the cookie is fixed by start_stun. No SDK calls or IX/IY use. */
OUIJA_STATIC_ASSERT(stun_packet_limit, sizeof packet == 148u);
static uint8_t parse_stun(uint16_t length) __naked __z88dk_fastcall
{
    (void)length;
__asm
    ld a,l
    ld c,a
    ld a,h
    ld l,0
    or a
    ret nz
    ld a,c
    cp 148
    ret nc
    sub 20
    ret c
    ld c,a
    and 3
    ret nz
    ld a,(_packet)
    dec a
    ret nz
    ld a,(_packet+1)
    dec a
    ret nz
    ld a,(_packet+2)
    or a
    ret nz
    ld a,(_packet+3)
    cp c
    ret nz
    ld hl,_packet+4
    ld de,_discovery_request+4
    ld b,16
.stun_identity
    ld a,(de)
    cp (hl)
    jp nz,stun_invalid
    inc de
    inc hl
    djnz stun_identity
.stun_attribute
    ld a,c
    cp 4
    jr c,stun_invalid
    ld b,(hl)
    inc hl
    ld a,(hl)
    xor 0x20
    or b
    ld b,a
    inc hl
    ld a,(hl)
    or a
    jr nz,stun_invalid
    inc hl
    ld e,(hl)
    inc hl
    ld a,c
    sub 4
    ld c,a
    sub e
    jr c,stun_invalid
    ld a,b
    or a
    jr nz,stun_skip
    ld a,e
    cp 8
    jr nz,stun_skip
    ld a,(hl)
    or a
    jr nz,stun_skip
    inc hl
    ld a,(hl)
    dec a
    jr nz,stun_skip_back
    inc hl
    ld a,(hl)
    xor 0x21
    ld d,a
    inc hl
    ld a,(hl)
    xor 0x12
    ld e,a
    inc hl
    ld (_public_address+4),de
    push de
    ld de,_public_address
    ld a,(hl)
    xor 0x21
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    xor 0x12
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    xor 0xa4
    ld (de),a
    inc hl
    inc de
    ld a,(hl)
    xor 0x42
    ld (de),a
    pop hl
    ld a,h
    or l
    jr z,stun_invalid
    ld l,1
    ret
.stun_skip_back
    dec hl
.stun_skip
    ld a,e
    add a,3
    and 0xfc
    ld e,a
    ld d,0
    add hl,de
    ld a,c
    sub e
    jr c,stun_invalid
    ld c,a
    jr stun_attribute
.stun_invalid
    ld l,0
    ret
__endasm;
}
#endif
static void start_stun(void)
{
    uint8_t i; uint32_t value = 0;
    if (!app_is_ready()) app_lobby_phase(LOBBY_STUN);
    memset(discovery_request.stun, 0, sizeof discovery_request.stun);
    discovery_request.stun[1] = 1; memcpy(discovery_request.stun + 4, "\x21\x12\xa4\x42", 4);
    for (i = 8; i < 20; i++) {
        if (!(i & 3)) value = random_word();
        discovery_request.stun[i] = value; value >>= 8;
    }
    udp_send(discovery_request.stun, sizeof discovery_request.stun, &stun);
    phase = 1; started = ticks; stun_attempts = 1;
}
static char *req_w;
static void add(const char *text) __z88dk_fastcall { while (*text) *req_w++ = *text++; }
static int8_t send_request(void)
{
    uint8_t i;
    char *json = match_api_request_buffer();
    req_w = json;
    add("{\"service\":\"" OUIJA_SERVICE "\",\"device\":\"");
    add(serial); add("\"");
    if (action == LEAVE) add(",\"leave\":true}");
    else {
        if (action == SELECT) { add(",\"connect_to\":\""); add(peer_serial(select_slot)); add("\""); }
        else if (action == COMPLETE) { add(",\"connection\":\""); add(pair_id); add("\",\"connected\":true"); }
        else {
            add(",\"name\":\"0|"); req_w[-2] += discovery_request.state;
            add(discovery_request.name); add("\",\"transport\":\"udp\"");
        }
        add(",\"address\":{\"ip\":\"");
        for (i = 0; i < 4; i++) { req_w = decimal_digits(req_w, public_address.ip4be[i]); *req_w++ = i == 3 ? '"' : '.'; }
        add(",\"port\":"); req_w = decimal_digits(req_w, public_address.port); add("}}");
    }
    *req_w = 0;
    return match_api_start(json, instance, request_id);
}
static void request_failed(void)
{
    if (!active) return; /* A send yield may already have disconnected the session. */
    phase = 3; started = ticks;
    if (!app_is_ready()) app_lobby_phase(LOBBY_RETRYING);
}
static void start_request(void)
{
    if (!app_is_ready()) app_lobby_phase(LOBBY_JOINING);
    peer_list_begin();
    phase = 2;
    if (send_request() < 0) request_failed();
}
static void issue_request(void)
{
    if (!request_id || (request_id >= 65000 && action == ADVERTISE)) {
        random_state ^= ((uint32_t)public_address.port << 16) | ticks;
        new_instance();
    }
    ++request_id; discovery_request.state = peer_local_state(); retry = 0;
    strcpy(discovery_request.name, name);
    start_request();
}
#ifdef OUIJA_HOST
static void peer_name(const char *advertised, const char **out, uint8_t *state) __z88dk_callee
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
#else
/* A name advertised as "0|name" to "2|name" carries the state before the bar. */
static void peer_name(const char *advertised, const char **out, uint8_t *state) __naked __z88dk_callee
{
    (void)advertised; (void)out; (void)state;
    __asm
        pop bc
        pop hl                      ; advertised
        pop de                      ; out
        ex (sp),hl
        ld (hl),0                   ; state
        ex (sp),hl
        ex de,hl
        ld (hl),e
        inc hl
        ld (hl),d
        dec hl
        ld a,(de)
        sub 48
        cp 3
        jr nc,pn_done
        inc de
        ld a,(de)
        cp 124
        jr nz,pn_done
        inc de
        ld (hl),e
        inc hl
        ld (hl),d
        dec de
        dec de
        ld a,(de)
        sub 48
        pop hl
        ld (hl),a
        push bc
        ret
    pn_done:
        pop hl
        push bc
        ret
    __endasm;
}
/* MATCH validates the canonical UUID before exposing a PAIR reply. The caller cleans the stack. */
static void decode_token(const char *uuid, uint8_t *out) __naked
{
    (void)uuid; (void)out;
    __asm
        ld hl,2
        add hl,sp
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = uuid
        inc hl
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a                      ; HL = out
        ld b,16
    tk_byte:
        push bc
        push hl
        ld a,(de)
        cp 45
        jr nz,tk_high
        inc de
    tk_high:
        ld a,(de)
        inc de
        push de
        ld l,a
        call _hex_value
        ld a,l
        add a,a
        add a,a
        add a,a
        add a,a
        pop de
        push af
        ld a,(de)
        inc de
        push de
        ld l,a
        call _hex_value
        pop de
        pop af
        or l
        pop hl
        ld (hl),a
        inc hl
        pop bc
        djnz tk_byte
        ret
    __endasm;
}
#endif
/* The pairing with this contact is over without a link; a new instance releases MATCH. */
static void connection_end_pair(uint8_t slot) __z88dk_fastcall
{
    link_at(slot)->stage = 0;
    if (pair_slot == slot) {
        pair_slot = NO_PEER;
        /* An in-flight HTTP request keeps its exact retry identity. */
        if (phase != 2 && phase != 3) { new_instance(); action = ADVERTISE; }
        due = 1;
    }
}
/* One streamed row of the lobby. Blocked devices stay listed so USERS > UNBLCK can reach them;
   their PAIR is dropped. */
static void lobby_row(const MatchReply *reply) __z88dk_fastcall
{
    uint8_t slot, state;
    const char *display;
    if (!strcmp(reply->device, serial)) return;
    peer_name(reply->name, &display, &state);
    slot = app_peer(reply->device, display, 1);
    if (slot < MAX_CONTACTS) app_peer_state(slot, state, 1);
}
static uint8_t from_source(const struct spxudp_endpoint *ep) __z88dk_fastcall
{
    return same_endpoint(&source, ep);
}
static void mark_ready(void)
{
    notified = failures = 0;
    app_ready(name);
}
static void drop_pair_fail(uint8_t event) __z88dk_fastcall
{
    new_instance();
    fail(event);
}
#ifdef OUIJA_HOST
static void handle_reply(const MatchReply *reply) __z88dk_fastcall
{
    uint8_t i, slot, state, held = ring_slot, asked = action == SELECT && wanted == select_slot;
    const char *display; Link *link;
    phase = 0; due = POLL; ring_slot = NO_PEER;
    /* The UDP link is already up, so any COMPLETE reply ends the pairing alike. A peer that completed
       first and re-registered makes MATCH answer 409 peer_cancelled (work/t24/match-complete.json). */
    if (action == COMPLETE) {
        if (reply->type != MATCH_REPLY_ERROR) app_ready(name);
        notified = failures = 0; pair_slot = NO_PEER; new_instance(); due = 1; return; }
    /* A PAIR settles ENTER's SELECT or, when it names someone else, leaves it standing. */
    if (asked && reply->type != MATCH_REPLY_PAIR) { wanted = NO_PEER; app_link_event(select_slot, NET_EVENT_PEER_UNAVAILABLE); }
    if (reply->type == MATCH_REPLY_ERROR) {
        /* A refused SELECT or a failing MATCH says nothing about the PAIR that rings. */
        if (action == SELECT || reply->status != 409) ring_slot = held;
        if (reply->status == 409) {
            if (held == NO_PEER) { pair_slot = NO_PEER; new_instance(); } /* a new one would release the ring */
            /* Our send's SELECT is refused now, ringing or not: no 30 s wait for its ACK. */
            if (action == SELECT && communication_slot() == select_slot && select_slot != NO_PEER &&
                !link_at(select_slot)->stage && !communication_on_wire()) {
                net_cancel_send(); app_link_event(select_slot, NET_EVENT_PEER_BUSY); return;
            }
            /* The initiator gave up: MATCH answers 409 peer_cancelled once, then lists again. */
            if (held != NO_PEER) return;
        }
        if (asked) return;
        fail(NET_EVENT_MATCH_RETRY); return;
    }
    if (reply->type == MATCH_REPLY_PEERS) {
        mark_ready();
        app_lobby_complete(); /* the whole lobby arrived: whoever it left out has gone */
        i = communication_slot();
        if (wanted != NO_PEER || (i != NO_PEER && !link_at(i)->stage)) due = 1;
    } else if (reply->type == MATCH_REPLY_PAIR) {
        if (!strcmp(reply->device, serial)) { drop_pair_fail(NET_EVENT_SELF_PAIR); return; }
        /* An uncompleted PAIR stays at MATCH (others then get 409 peer_busy) and returns on
           every advertise until this client re-registers; a new instance releases it. */
        /* A blocked device is dropped before it can take a slot, show online or move the cursor. */
        if (peer_blocked(reply->device)) { new_instance(); return; }
        peer_name(reply->name, &display, &state);
        slot = app_peer(reply->device, display, 1);
        if (slot == MAX_CONTACTS) {
            drop_pair_fail(NET_EVENT_DIRECTORY_FULL); return;
        }
        app_peer_state(slot, state, 1);
        mark_ready();
        link = link_take(slot);
        decode_token(reply->u.pair.connection, link->token);
        link->endpoint = reply->u.pair.address;
        /* Two crossed ENTERs: this PAIR is the one this client asked for, whoever opened it. */
        pair_mine = action == SELECT && slot == select_slot;
        if (!pair_mine && wanted != slot && !(peer_presence(slot) & PEER_ACCEPTED)) {
            /* Hold the request: ACEPT or a reply within RING_TIME completes this same PAIR. */
            if (strcmp(pair_id, reply->u.pair.connection)) { strcpy(pair_id, reply->u.pair.connection); ring_at = ticks; app_request(slot); }
            else if (elapsed(ring_at) >= RING_TIME) { new_instance(); return; }
            ring_slot = slot; return;
        }
        if (wanted == slot) wanted = NO_PEER;
        /* A link needs a chat: with all MAX_CHATS taken, MATCH releases the PAIR. */
        if (!app_link_allowed(slot)) { new_instance(); app_link_event(slot, NET_EVENT_CHATS_FULL); return; }
        app_reset_receive(slot);
        link->stage = 1; link->peer_fav = 0; /* a new link starts unknown, also over a live one */
        link->seen = ticks; link->sent = ticks - COMM_RETRY;
        pair_slot = slot; strcpy(pair_id, reply->u.pair.connection);
    }
}
#else
OUIJA_STATIC_ASSERT(reply_layout, offsetof(MatchReply, status) == 0 && offsetof(MatchReply, type) == 2 &&
    offsetof(MatchReply, u.pair.connection) == 4 && offsetof(MatchReply, u.pair.address) == 41 &&
    offsetof(MatchReply, device) == 49 && offsetof(MatchReply, name) == 66 &&
    sizeof(struct spxudp_endpoint) == 8 && offsetof(Link, endpoint) == 0 && offsetof(Link, token) == 8 &&
    offsetof(Link, seen) == 26 && offsetof(Link, sent) == 28 && offsetof(Link, peer_fav) == 30);
OUIJA_STATIC_ASSERT(reply_values, MATCH_REPLY_PEERS == 1 && MATCH_REPLY_PAIR == 2 && MATCH_REPLY_ERROR == 4 &&
    SELECT == 2 && COMPLETE == 3 && NO_PEER == 255 && POLL == 50 && COMM_RETRY == 25 && RING_TIME == 2750 &&
    MAX_CONTACTS == 128 && PEER_ACCEPTED == 4 && NET_EVENT_MATCH_RETRY == 0 && NET_EVENT_SELF_PAIR == 1 &&
    NET_EVENT_DIRECTORY_FULL == 2 && NET_EVENT_CHATS_FULL == 5 && NET_EVENT_PEER_UNAVAILABLE == 6 &&
    NET_EVENT_PEER_BUSY == 9);
/* The frame holds what the calls would lose: held and asked, then the reply; for a PAIR, its connection, the
   slot and the link. peer_name is inlined: "0|name" to "2|name" carry the state before the bar. */
static void handle_reply(const MatchReply *reply) __naked __z88dk_fastcall
{
    (void)reply;
    __asm
        push hl                     ; the reply
        inc hl
        inc hl
        ld d,(hl)                   ; D = type
        ld a,(_ring_slot)
        ld c,a                      ; C = held
        ld b,0                      ; B = asked: a SELECT for the slot ENTER wanted
        ld a,(_select_slot)
        ld e,a
        ld a,(_action)
        cp 2                        ; SELECT
        jr nz,hr_reset
        ld a,(_wanted)
        cp e
        jr nz,hr_reset
        inc b
    hr_reset:
        xor a
        ld (_phase),a
        ld (_due+1),a
        ld a,50                     ; POLL
        ld (_due),a
        ld a,255
        ld (_ring_slot),a
        ld a,(_action)
        cp 3                        ; COMPLETE: any reply ends the pairing alike
        jr nz,hr_open
        pop hl
        ld a,d
        cp 4                        ; MATCH_REPLY_ERROR
        ld hl,_name
        call nz,_app_ready
        xor a
        ld (_failures),a
        ld (_notified),a
        dec a
        ld (_pair_slot),a
        call _new_instance
        ld hl,1
        ld (_due),hl
        ret
    hr_open:
        push bc                     ; held, asked
        ld a,b
        or a
        jr z,hr_kind
        ld a,d
        cp 2                        ; MATCH_REPLY_PAIR settles the SELECT
        jr z,hr_kind
        ld a,255
        ld (_wanted),a
        ld l,e
        ld h,6                      ; NET_EVENT_PEER_UNAVAILABLE
        push hl
        call _app_link_event
    hr_kind:
        pop bc
        pop hl
        push hl
        push bc
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = status
        inc hl
        ld a,(hl)                   ; type
        cp 4                        ; MATCH_REPLY_ERROR
        jr nz,hr_peers
        ld hl,409
        or a
        sbc hl,de
        pop bc                      ; C = held, B = asked
        pop de
        ld a,(_action)
        jr z,hr_409
        ld a,c                      ; a failing MATCH says nothing about the PAIR that rings
        ld (_ring_slot),a
        jr hr_retry
    hr_409:
        cp 2
        jr nz,hr_409_free
        ld a,c
        ld (_ring_slot),a
    hr_409_free:
        push bc
        ld a,c
        inc a
        jr nz,hr_busy
        dec a
        ld (_pair_slot),a
        call _new_instance          ; a new one would release the ring
    hr_busy:
        ld a,(_action)              ; our send SELECT is refused now: no wait for its ACK
        cp 2
        jr nz,hr_409_end
        call _communication_slot
        ld a,(_select_slot)
        cp l
        jr nz,hr_409_end
        inc a
        jr z,hr_409_end
        dec a
        ld l,a
        call _link_at
        ld de,24                    ; stage
        add hl,de
        ld a,(hl)
        or a
        jr nz,hr_409_end
        call _communication_on_wire
        ld a,l
        or a
        jr nz,hr_409_end
        call _communication_cancel
        pop bc
        ld a,(_select_slot)
        ld l,a
        ld h,9                      ; NET_EVENT_PEER_BUSY
        push hl
        call _app_link_event
        ret
    hr_409_end:
        pop bc
        ld a,c
        inc a
        ret nz                      ; the initiator gave up: MATCH answers 409 once
    hr_retry:
        ld a,b
        or a
        ret nz
        ld l,a                      ; NET_EVENT_MATCH_RETRY
        jp _fail
    hr_peers:
        pop bc
        pop hl                      ; HL = the reply
        cp 1                        ; MATCH_REPLY_PEERS: the whole lobby arrived
        jr nz,hr_pair
        call _mark_ready
        call _app_lobby_complete
        call _communication_slot
        ld a,(_wanted)
        inc a
        jr nz,hr_soon
        ld a,l
        inc a
        ret z
        call _link_at
        ld de,24                    ; stage
        add hl,de
        ld a,(hl)
        or a
        ret nz
    hr_soon:
        ld hl,1
        ld (_due),hl
        ret
    hr_pair:
        cp 2                        ; MATCH_REPLY_PAIR
        ret nz
        ld de,4
        add hl,de                   ; HL = connection
        push hl
        ld e,45
        add hl,de                   ; HL = device
        push hl
        ld de,_serial
    hr_self:
        ld a,(de)
        cp (hl)
        jr nz,hr_stranger
        inc hl
        inc de
        or a
        jr nz,hr_self
        pop hl
        pop hl
        ld l,1                      ; NET_EVENT_SELF_PAIR
        jp _drop_pair_fail
    hr_stranger:
        pop hl
        push hl
        call _peer_blocked          ; dropped before it can take a slot
        ld a,l
        or a
        jr z,hr_known
        pop hl
        pop hl
        jp _new_instance
    hr_known:
        pop de                      ; DE = device
        pop hl
        push hl
        ld bc,62
        add hl,bc                   ; HL = name as advertised
        ld c,b                      ; C = state
        ld a,(hl)
        sub 48                      ; 0 to 2
        cp 3
        jr nc,hr_named
        inc hl
        ld b,a
        ld a,(hl)
        cp 124                      ; the bar
        jr nz,hr_bare
        ld c,b
        inc hl
        jr hr_named
    hr_bare:
        dec hl
    hr_named:                       ; HL = display
        push bc
        ld a,1
        push af
        inc sp
        push hl
        push de
        call _app_peer
        pop bc                      ; C = state
        ld a,l
        cp 128                      ; MAX_CONTACTS: the directory is full
        jr nz,hr_slot
        pop hl
        ld l,2                      ; NET_EVENT_DIRECTORY_FULL
        jp _drop_pair_fail
    hr_slot:
        ld h,c
        push hl                     ; L = slot
        ld a,1
        push af
        inc sp
        push hl
        call _app_peer_state
        call _mark_ready
        pop hl
        push hl
        call _link_take
        pop bc                      ; C = slot
        pop de                      ; DE = connection
        push de
        push bc
        push hl                     ; the link
        ld bc,8                     ; token
        add hl,bc
        push hl
        push de
        call _decode_token
        pop de
        pop hl
        ld hl,37                    ; the address
        add hl,de
        pop de                      ; DE = the link endpoint
        push de
        ld bc,8
        ldir
        pop de
        pop bc                      ; C = slot
        push bc
        push de
        ld hl,_pair_mine            ; 1: the PAIR that the SELECT of this client opened
        ld (hl),0
        ld a,(_action)
        cp 2
        jr nz,hr_other
        ld a,(_select_slot)
        cp c
        jr nz,hr_other
        inc (hl)
        jr hr_ours
    hr_other:                       ; two crossed ENTERs: this PAIR is the one this client asked for
        ld a,(_wanted)
        cp c
        jr z,hr_ours
        push bc
        ld l,c
        call _peer_presence
        pop bc
        bit 2,l                     ; PEER_ACCEPTED
        jr nz,hr_ours
        pop de                      ; hold the request: ACEPT or a reply within RING_TIME completes it
        pop bc
        pop hl                      ; HL = connection
        push bc
        push hl
        ld de,_pair_id
    hr_same:
        ld a,(de)
        cp (hl)
        jr nz,hr_new_ring
        inc hl
        inc de
        or a
        jr nz,hr_same
        pop hl                      ; the same PAIR again; OR A left carry clear
        ld hl,(_ticks)
        ld de,(_ring_at)
        sbc hl,de
        ld de,-2750                 ; RING_TIME
        add hl,de
        jr nc,hr_ringing
        pop bc
        jp _new_instance
    hr_new_ring:
        pop hl
        ld de,_pair_id
        xor a
    hr_ring_copy:
        cp (hl)
        ldi
        jr nz,hr_ring_copy
        ld hl,(_ticks)
        ld (_ring_at),hl
        pop hl
        push hl
        call _app_request
    hr_ringing:
        pop bc
        ld a,c
        ld (_ring_slot),a
        ret
    hr_ours:                        ; C = slot
        ld a,(_wanted)
        cp c
        jr nz,hr_allowed
        ld a,255
        ld (_wanted),a
    hr_allowed:
        ld l,c
        call _app_link_allowed      ; a link needs a chat
        ld a,l
        or a
        jr nz,hr_link
        call _new_instance
        pop hl
        pop hl                      ; L = slot
        pop de
        ld h,5                      ; NET_EVENT_CHATS_FULL
        push hl
        call _app_link_event
        ret
    hr_link:
        pop de
        pop hl
        push hl
        push de
        call _app_reset_receive
        pop hl                      ; the link
        ld de,24                    ; stage
        add hl,de
        ld (hl),1
        inc hl
        inc hl
        ld de,(_ticks)
        ld (hl),e                   ; seen
        inc hl
        ld (hl),d
        inc hl
        ex de,hl
        ld bc,-25                   ; COMM_RETRY
        add hl,bc
        ex de,hl
        ld (hl),e                   ; sent
        inc hl
        ld (hl),d
        inc hl
        ld (hl),0                   ; peer_fav: a new link starts unknown, also over a live one
        pop bc
        ld a,c
        ld (_pair_slot),a
        pop hl                      ; connection
        ld de,_pair_id
        xor a
    hr_pair_copy:
        cp (hl)
        ldi
        jr nz,hr_pair_copy
        ret
    __endasm;
}
#endif
static void udp_poll(void)
{
    int16_t flags, size; uint8_t i, type, received; uint16_t id; Link *link;
    flags = spxudp_poll(&udp);
    if (flags < 0 || (flags & SPXN_POLLNVAL)) {
        /* Skip LEAVE on transport loss, including inside an outbound MATCH send. */
        active = 0; net_close(); app_link_event(NO_PEER, NET_EVENT_SOCKET_LOST); return;
    }
    if (!(flags & SPXN_POLLIN)) return;
    size = spxudp_recvfrom(&udp, packet, sizeof packet - 1, &source);
    if (size < 0) return;
    if (ntp_available && from_source(&ntp)) {
        uint32_t seconds;
        /* Server replies only: no leap warning, NTP version 3 or 4, stratum 1..15. */
        if (size < 48 || (packet[0] != 0x1c && packet[0] != 0x24) || (uint8_t)(packet[1] - 1) > 14 ||
            memcmp(packet + 24, clock_cookie, sizeof clock_cookie)) return;
        /* Unix seconds: from 2036 (NTP era 1) the subtraction wraps as the real count does.
           The offset in hours becomes quarters of 4 s within a day, never negative. */
        seconds = (((uint32_t)be16(40) << 16) | be16(42)) - 2208988800UL;
        {
            int16_t q = (int16_t)utc_hours * 900;
            if (q < 0) q += 21600;
            day_time(seconds, (uint16_t)q, packet);
        }
        app_time(packet[0], packet[1], packet[2]);
        return;
    }
    if (from_source(&stun)) {
        if (phase == 1 && parse_stun(size)) {
            stun_fresh = 1; stun_at = ticks;
            phase = 4; /* Address ready. Start the TLS request from the lobby poll below. */
        }
        return;
    }
    if (size < HEADER || memcmp(packet, "OZ1", 3)) return;
    for (link = links, i = LINKS; i; --i, ++link)
        if (link->stage && from_source(&link->endpoint) && !memcmp(packet + 4, link->token, 16)) break;
    if (!i) return;
    i = link->owner - 1;
    type = packet[3]; id = packet[20] | ((uint16_t)packet[21] << 8);
    /* RECVFROM can join queued datagrams: controls accept the first valid prefix. */
    if ((type == 'H' || type == 'R' || type == 'K' || type == 'P') && size > HEADER && packet[HEADER] <= 2) {
        link->seen = ticks; link->stage = 2;
        /* The favourite byte follows; a joined datagram may put the next 'O' there instead. */
        if (size > HEADER + 1 && packet[HEADER + 1] <= 1) {
            uint8_t fav = packet[HEADER + 1] + 1;
            if (link->peer_fav == 1 && fav == 2) app_link_event(i, NET_EVENT_PEER_FAVORITE);
            link->peer_fav = fav;
        }
        app_peer_state(i, packet[HEADER], 1);
        app_linked(i);
        if (type == 'H') connection_send_peer(i, 'R', 0, 0);
    } else if (type == 'M' && link->stage == 2) {
        received = communication_accept(i, id, packet + HEADER, size - HEADER);
        if (received == COMM_REJECT) return;
        if (received == COMM_DELIVER) {
            if (!app_receive(i, id, (const char *)packet + HEADER + COMM_SESSION)) return;
            communication_stored(i, id, packet + HEADER);
        }
        link->seen = ticks;
        connection_send_peer(i, 'A', id, 0);
    } else if (type == 'A' && communication_ack(i, id)) {
        link->seen = ticks;
        app_receipt(i, id);
    } else if (type == 'Q' && link->stage == 2) {
        /* The peer disconnected: offline now, as its timeout would leave it. */
        connection_end_pair(i); app_peer_state(i, peer_state(i), 0);
    } else if ((type == 'X' && link->stage == 1) || (type == 'C' && link->stage == 2)) {
        connection_end_pair(i);
        if (type == 'C') app_reset_receive(i);
        if (communication_slot() == i) { net_cancel_send(); app_link_event(i, NET_EVENT_SEND_REJECTED); }
        app_link_event(i, type == 'C' ? NET_EVENT_PEER_CLOSED : NET_EVENT_PEER_REJECTED);
    }
}
uint8_t net_hold(uint8_t slot) __z88dk_fastcall
{
    if (link_at(slot)->stage) return NET_LINKED;
    return slot == wanted || slot == pair_slot || slot == ring_slot ||
           (phase && action == SELECT && slot == select_slot) ? NET_HELD : 0;
}
uint8_t net_request(uint8_t slot) __z88dk_fastcall
{
    if (!active || slot >= MAX_CONTACTS || !(peer_presence(slot) & PEER_ONLINE) || (wanted != NO_PEER && wanted != slot)) return 0;
    if (!link_at(slot)->stage) { wanted = slot; due = 0; }
    return 1;
}
void net_reject(uint8_t slot) __z88dk_fastcall
{
    uint8_t i;
    Link *link;
    if (slot >= MAX_CONTACTS) return;
    link = link_at(slot);
    /* The requester is calling this address: it hears the answer through its own hole. */
    if (link != &no_link) {
        link->stage = 1;
        for (i = 0; i < 3; ++i) connection_send_peer(slot, 'X', 0, 0);
    }
    net_forget(slot);
}
void spxn_send_idle(void)
{
    app_idle();
    /* Never re-enters MATCH (phase is 2/3 here). UDP may store, render or close the
       stream; a closed stream fails the stalled send with SPXN_EBADSTATE. */
    if (active && udp.open) udp_poll();
}
void net_set_utc_hours(int8_t hours) __z88dk_fastcall { if (hours >= -12 && hours <= 14) utc_hours = hours; }
const char *net_service(void) { return OUIJA_SERVICE; }
const char *net_name(void)
{
    if (name[0]) return name;
    return OUIJA_NAME[0] ? OUIJA_NAME : "-";
}
void net_set_alias(const char *text) __z88dk_fastcall
{
    strcpy(name, *text ? text : default_name);
}
uint8_t net_cartridge(void) { return spxn_detect() == 1; }

char *net_identify(void)
{
    char *info = (char *)packet; /* Borrow the UDP scratch before the socket opens. */
    uint8_t i; uint16_t frame_seed = 1;
    if (!net_cartridge()) { app_link_event(NO_PEER, NET_EVENT_NO_CARTRIDGE); return 0; }
    if (spxinfo_string(SPXINFO_STRING_SERIAL, info, 65) != SPXN_OK || !valid_serial(info)) {
        app_link_event(NO_PEER, NET_EVENT_NO_IDENTITY); return 0;
    }
    for (i = 0; i < 16; i++) serial[i] = hex_digits[hex_value(info[i])];
    serial[16] = 0;
    strcpy(name, OUIJA_NAME);
#ifndef OUIJA_FIXED_NAME
    /* A build with a fixed name can omit the firmware lookup and its normalization code. */
    if (!name[0]) {
        if (spxinfo_string(SPXINFO_STRING_MATCH_NAME, info, 65) != SPXN_OK) strcpy(info, serial);
        for (i = 0; i < 12 && info[i]; i++) name[i] = (info[i] >= 32 && info[i] <= 126 && info[i] != '"' && info[i] != '\\') ? info[i] : '_';
        name[i] = 0;
    }
#endif
    strcpy(default_name, name);
#ifndef OUIJA_HOST
    frame_seed = rom_frames16;
#endif
    random_state = 0x4f5a3101UL ^ frame_seed;
    mix_entropy((const uint8_t *)serial);
    return (char *)packet;
}
void net_connect(void)
{
    uint8_t i;
    app_lobby_phase(LOBBY_STUN);
    ntp_available = spxn_resolve("time.google.com", ntp.ip4be) == SPXN_OK;
    ntp.port = 123; ntp.local_port = 0; clock_due = 1;
    for (i = 0; i < sizeof clock_cookie; i++) clock_cookie[i] = (uint8_t)random_word();
    if (spxn_resolve(OUIJA_STUN_HOST, stun.ip4be) != SPXN_OK || spxudp_open(&udp) != SPXN_OK) {
        app_link_event(NO_PEER, NET_EVENT_UDP_START_FAILED); return;
    }
    stun.port = OUIJA_STUN_PORT; stun.local_port = 0;
    active = 1; ticks = request_id = 0; pair_slot = wanted = NO_PEER; communication_reset(); pair_id[0] = 0;
    memset(links, 0, sizeof links);
    action = ADVERTISE; retry = notified = failures = stun_fresh = 0; start_stun();
}
/* A held or typed key defers the lobby (SpecTalkZX parses only when no key is down): MATCH
   keeps its bytes in the controller, UDP and the chats still run every frame. At most
   QUIET_MAX frames in a row, so a key held for long cannot starve presence. */
#define QUIET_MAX 100u
static uint8_t quiet, quiet_run;
void net_defer(void) { quiet = 2; }
static uint8_t held(void)
{
    if (quiet) {
        --quiet;
        if (++quiet_run < QUIET_MAX) return 1;
    }
    quiet_run = 0;
    return 0;
}
static void poll_frame(uint8_t peers_only) __z88dk_fastcall
{
    uint8_t i, j, size; uint16_t id;
    if (!active) return;
    ++ticks; udp_poll(); if (!active) return;
    if (ntp_available && !--clock_due) {
        /* udp_poll finished consuming the packet. Only the cookie survives the send. */
        memset(packet, 0, 40); packet[0] = 0x23;
        memcpy(packet + 40, clock_cookie, sizeof clock_cookie);
        udp_send(packet, 48, &ntp); clock_due = 6000;
    }
    for (j = 0; j < LINKS; j++) {
        Link *link = links + j;
        i = link->owner - 1;
        if (link->stage) {
            /* Only the PAIR this client opened can have a question ringing at the other end:
               the silent handshake of any other ends at DEADLINE, like a live link. */
            if (elapsed(link->seen) >= (link->stage == 1 && pair_mine ? ASK_DEADLINE : DEADLINE)) {
                uint8_t linked = link->stage == 2;
                if (!linked) app_link_event(i, NET_EVENT_PEER_TIMEOUT);
                connection_end_pair(i);
                if (linked) app_peer_state(i, peer_state(i), 0);
            } else if (elapsed(link->sent) >= (link->stage == 1 ? COMM_RETRY : 250)) {
                connection_send_peer(i, link->stage == 1 ? 'H' : 'K', 0, 0); link->sent = ticks;
            }
        }
    }
    i = communication_slot();
    if (i != NO_PEER && link_at(i)->stage == 2) {
        id = communication_id();
        for (;;) {
            size = communication_poll(ticks, packet + HEADER);
            if (size != COMM_NEED_NONCE) break;
            communication_seed(connection_nonce(i));
        }
        if (size && connection_send_peer(i, 'M', id, size)) communication_sent(i, id);
    }
    if (phase == 1) {
        if (elapsed(started) >= COMM_RETRY) {
            if (++stun_attempts > 4) { fail(NET_EVENT_STUN_RETRY); return; }
            udp_send(discovery_request.stun, sizeof discovery_request.stun, &stun); started = ticks;
        }
    } else if (phase == 4) {
        if (!peers_only) issue_request();
    } else if (phase == 2) {
        int8_t result;
        if (peers_only || held()) return;
        /* LOBBY_PEERS rows a frame at most: the rest wait in match_api, and the keys and the
           screen keep their frame however long the lobby is. */
        for (i = LOBBY_PEERS; (result = match_api_poll()) == MATCH_API_PEER; ) {
            lobby_row(match_api_reply());
            if (!--i) break;
        }
        if (result == 1) {
            i = ring_slot;
            handle_reply(match_api_reply());
            if (ring_slot != i) app_request_gone(i); /* this reply ended that ring */
        }
        else if (result < 0) request_failed();
    } else if (phase == 3) {
        if (elapsed(started) < 50 || peers_only) return;
        if (!retry++) start_request();
        else {
            /* The new instance releases a ringing PAIR too: its row stops asking, as in net_close. */
            pair_slot = NO_PEER; new_instance();
            app_request_gone(ring_slot); ring_slot = NO_PEER;
            fail(NET_EVENT_MATCH_NO_REPLY);
        }
    } else if (due) --due;
    else {
        if (peers_only || held()) return;
        if (pair_slot != NO_PEER) {
            if (link_at(pair_slot)->stage != 2) return;
            action = COMPLETE;
        } else {
            /* Replying to a ringing request takes its PAIR from the next advertise. */
            i = wanted != NO_PEER ? wanted : communication_slot();
            action = i != NO_PEER && !link_at(i)->stage && i != ring_slot ? SELECT : ADVERTISE;
            if (action == SELECT) select_slot = i;
        }
        /* STUN only every STUN_EVERY: each request otherwise waits a UDP round trip for an
           address that rarely changes. Its datagram also keeps the NAT mapping open. */
        if (stun_fresh && elapsed(stun_at) < STUN_EVERY) issue_request();
        else start_stun();
    }
}
void net_poll(void) { poll_frame(0); }
void net_poll_peers(void) { poll_frame(1); }
