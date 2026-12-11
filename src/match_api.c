/* Public Spectranext MATCH HTTPS API; GPL-2.0-only.
   HTTP is one byte machine; the body is buffered, then walked by a recursive JSON
   validator. Every failure goes through bad(): a sticky flag plus a cursor parked on a
   NUL, so the walk unwinds by itself and needs no check after each step. */
#include "match_api.h"
#include "codec.h"
#include "spxtls.h"
#include "spxn_stream.h"
#include <stddef.h>
#include <string.h>

/* x.framing is the state that follows the headers (0: raw until close); a raw run
   that ends moves to x.framing + 1. */
enum { ST_CLOSED, ST_READY, ST_STATUS, ST_HEADER, ST_CHUNK_SIZE, ST_CHUNK_END, ST_RAW, ST_DONE };

/* Index in names[] is the key's bit in `seen`: root keys in the low byte, peer keys in
   the high byte. The PEERS and ERROR bits equal their MATCH_REPLY_* values. */
enum { K_PEERS, K_CONNECTION, K_ERROR, K_INITIATOR, K_PEER, K_LENGTH, K_ENCODING, K_UNUSED,
       K_DEVICE, K_NAME, K_ADDRESS, K_IP, K_PORT };
#define KEYS(first, count) (uint16_t)((first) | (uint16_t)(count) << 8)
#define PAIR_KEYS 0x1Au
#define ADDRESS_KEYS 0x18u

static const char names[] =
    "peers\0connection\0error\0initiator\0peer\0content-length\0transfer-encoding\0\1\0"
    "device\0name\0address\0ip\0port\0";
static const char host[] = "match.spectranext.net";
static const uint8_t device_runs[] = {16, 0}, uuid_runs[] = {8, 4, 4, 4, 12, 0};

/* Everything start() clears in one memset. The lobby streams through the window: scan()
   follows strings and depth as bytes arrive. Once the body opens with {"peers":[ (start points
   after it), cut points after the last complete element; next_peer() validates the
   elements one by one and moves the rest of the window down over them. stream: 0 undecided,
   1 inside "peers", 2 not a lobby, 3 its array closed. */
static struct MatchState {
    MatchReply reply;
    uint16_t control, idle;
    char *start, *cut;
    uint8_t failed, framing, cr, length;
    uint8_t depth, quote, stream, later, flags, rx_at, rx_left;
} x;
#ifndef OUIJA_HOST
/* The cartridge twins of scan() and string() reach these fields by offset. */
OUIJA_STATIC_ASSERT(parser_fields, offsetof(struct MatchState, start) == 94 && offsetof(struct MatchState, cut) == 96 &&
    offsetof(struct MatchState, length) == 101 && offsetof(struct MatchState, depth) == 102 &&
    offsetof(struct MatchState, quote) == 103 && offsetof(struct MatchState, stream) == 104);
#endif

/* Request headers/body precede receive. The response window ends where rx begins;
   its final NUL borrows rx[0] only after reception has finished. */
static char line[128], body[MATCH_API_WINDOW + 64u];
#define rx (body + MATCH_API_WINDOW)
static const char *p;
static char *w;
static uint16_t num, seen, allowed;
static uint8_t state, stream, keep, over, nest;

static void value(void);
static void object(void);
static void array(void);

#ifndef OUIJA_HOST
/* The cartridge twins of the client reach every field of x and of its reply by offset, and
   use the states, the keys, their masks and the SDK bits as literals. */
OUIJA_STATIC_ASSERT(reply_fields, offsetof(MatchReply, status) == 0 && offsetof(MatchReply, type) == 2 &&
    offsetof(MatchReply, count) == 3 && offsetof(MatchReply, u) == 4 &&
    sizeof(((MatchReply *)0)->u.pair.connection) == 37 && offsetof(struct spxudp_endpoint, ip4be) == 0 &&
    offsetof(struct spxudp_endpoint, port) == 4 && offsetof(MatchReply, device) == 49 &&
    offsetof(MatchReply, name) == 66 && sizeof(((MatchReply *)0)->name) == 24 && sizeof(MatchReply) == 90);
OUIJA_STATIC_ASSERT(state_fields, offsetof(struct MatchState, reply) == 0 && offsetof(struct MatchState, control) == 90 &&
    offsetof(struct MatchState, idle) == 92 && offsetof(struct MatchState, failed) == 98 &&
    offsetof(struct MatchState, framing) == 99 && offsetof(struct MatchState, cr) == 100 &&
    offsetof(struct MatchState, later) == 105 && offsetof(struct MatchState, flags) == 106 &&
    offsetof(struct MatchState, rx_at) == 107 && offsetof(struct MatchState, rx_left) == 108);
OUIJA_STATIC_ASSERT(parser_states, ST_CLOSED == 0 && ST_READY == 1 && ST_STATUS == 2 && ST_HEADER == 3 &&
    ST_CHUNK_SIZE == 4 && ST_CHUNK_END == 5 && ST_RAW == 6 && ST_DONE == 7);
OUIJA_STATIC_ASSERT(parser_keys, K_PEERS == 0 && K_CONNECTION == 1 && K_ERROR == 2 && K_INITIATOR == 3 && K_PEER == 4 &&
    K_LENGTH == 5 && K_ENCODING == 6 && K_DEVICE == 8 && K_NAME == 9 && K_ADDRESS == 10 && K_IP == 11 && K_PORT == 12 &&
    KEYS(K_PEERS, 5) == 0x0500u && KEYS(K_DEVICE, 2) == 0x0208u && KEYS(K_DEVICE, 3) == 0x0308u &&
    KEYS(K_IP, 2) == 0x020Bu && PAIR_KEYS == 0x1Au && ADDRESS_KEYS == 0x18u);
OUIJA_STATIC_ASSERT(parser_values, MATCH_REPLY_PEERS == 1 && MATCH_REPLY_PAIR == 2 && MATCH_REPLY_EMPTY == 3 &&
    MATCH_REPLY_ERROR == 4 && MATCH_API_PEER == 2 && SPXN_POLLHUP == 2 && SPXN_POLLIN == 4 && SPXN_POLLNVAL == 128 &&
    MATCH_API_WINDOW == 384u && sizeof line == 128u && sizeof host == 22u);
#endif
/* The words the walk and the header lines compare with. */
static const char word_true[] = "true", word_false[] = "false", word_null[] = "null", word_chunked[] = "chunked",
    word_keep[] = "keep-alive", word_http[] = "HTTP/1.1 ", word_peers[] = "\"peers\"";

#ifdef OUIJA_HOST
static void bad(void)
{
    x.failed = 1;
    p = "";
}
#else
/* p parks on the NUL that ends host. Keeps BC and DE and changes no flag: the twins below
   rely on it. */
static void bad(void) __naked
{
    __asm
        ld a,1
        ld (_x+98),a
        ld hl,_host+21
        ld (_p),hl
        ret
    __endasm;
}
#endif

void match_api_close(void)
{
    if (stream) {
        stream = 0;
        spxn_close();
    }
    state = ST_CLOSED;
}

static int8_t fail(void)
{
    match_api_close();
    x.reply.type = MATCH_REPLY_ERROR;
    x.reply.count = 0;
    return -1;
}

const MatchReply *match_api_reply(void)
{
    return &x.reply;
}

#ifdef OUIJA_HOST
static void ws(void)
{
    const char *s = p;
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') ++s;
    p = s;
}

static uint8_t skip(uint8_t c) SPXN_FASTCALL
{
    if ((uint8_t)*p != c) return 0;
    ++p;
    return 1;
}

static void check(uint8_t ok) SPXN_FASTCALL
{
    if (!ok) bad();
}

static void must(uint8_t c) SPXN_FASTCALL
{
    check(skip(c));
}

static uint8_t eat(uint8_t c) SPXN_FASTCALL
{
    ws();
    return skip(c);
}

static void expect(uint8_t c) SPXN_FASTCALL
{
    ws();
    must(c);
}

static void end_or(uint8_t c) SPXN_FASTCALL
{
    if (*p && (uint8_t)*p != c) bad();
}

static void word(const char *s) SPXN_FASTCALL
{
    while (*s) must((uint8_t)*s++);
}
#else
/* Beyond their C contract, the cartridge twins of these eight keep BC and DE. ws leaves p in
   HL and its character in A; skip, must, eat and expect return Z when the character was there. */
static void ws(void) __naked
{
    __asm
        ld hl,(_p)
        call _skip_ws
        ld (_p),hl
        ret
    __endasm;
}

static uint8_t skip(uint8_t c) __naked SPXN_FASTCALL
{
    (void)c;
    __asm
        ld a,l
        ld hl,(_p)
        cp (hl)
        jr nz,sk_no
        inc hl
        ld (_p),hl
        ld l,1
        ret
    sk_no:
        ld l,0
        ret
    __endasm;
}

static void check(uint8_t ok) __naked SPXN_FASTCALL
{
    (void)ok;
    __asm
        ld a,l
        or a
        ret nz
        jp _bad
    __endasm;
}

static void must(uint8_t c) __naked SPXN_FASTCALL
{
    (void)c;
    __asm
        call _skip
        ret z
        jp _bad
    __endasm;
}

static uint8_t eat(uint8_t c) __naked SPXN_FASTCALL
{
    (void)c;
    __asm
        push hl
        call _ws
        pop hl
        jp _skip
    __endasm;
}

static void expect(uint8_t c) __naked SPXN_FASTCALL
{
    (void)c;
    __asm
        call _eat
        ret z
        jp _bad
    __endasm;
}

static void end_or(uint8_t c) __naked SPXN_FASTCALL
{
    (void)c;
    __asm
        ld a,l
        ld hl,(_p)
        cp (hl)
        ret z
        ld a,(hl)
        or a
        ret z
        jp _bad
    __endasm;
}

static void word(const char *s) __naked SPXN_FASTCALL
{
    (void)s;
    __asm
    wd_char:
        ld a,(hl)
        or a
        ret z
        inc hl
        push hl
        ld l,a
        call _must
        pop hl
        jr wd_char
    __endasm;
}
#endif

/* Decimal run at p into num; over records a value above 65535. */
#ifdef OUIJA_HOST
static void digits(void)
{
    uint8_t d = (uint8_t)*p - '0';
    if (d > 9) {
        bad();
        return;
    }
    do {
        if (num > 6553u || (num = num * 10u + d) < d) over = 1;
        d = (uint8_t)*++p - '0';
    } while (d <= 9);
}
#else
static void digits(void) __naked
{
    __asm
        ld hl,(_p)
        ld a,(hl)
        sub 0x30
        cp 10
        jp nc,_bad
    dg_digit:                       ; A = digit, HL = its address
        push hl
        ld c,a
        ld b,0
        ld hl,(_num)
        ld de,6554
        or a
        sbc hl,de
        jr nc,dg_over               ; ten times this no longer fits
        add hl,de
        ld d,h
        ld e,l
        add hl,hl
        add hl,hl
        add hl,de
        add hl,hl
        add hl,bc
        ld (_num),hl
        jr nc,dg_next
    dg_over:
        ld a,1
        ld (_over),a
    dg_next:
        pop hl
        inc hl
        ld a,(hl)
        sub 0x30
        cp 10
        jr c,dg_digit
        ld (_p),hl
        ret
    __endasm;
}
#endif

/* JSON integer rule: no leading zeros. */
#ifdef OUIJA_HOST
static void integer(void)
{
    num = 0;
    over = 0;
    if (!skip('0')) digits();
}

static uint16_t bounded(uint16_t max) SPXN_FASTCALL
{
    integer();
    if (over || num > max) bad();
    return num;
}

static void number(void)
{
    skip('-');
    integer();
    if (skip('.')) digits();
    if ((*p | 32) == 'e') {
        ++p;
        if (!skip('+')) skip('-');
        digits();
    }
}

static uint8_t hex_digit(void)
{
    uint8_t h = hex_value((uint8_t)*p);
    if (h > 15) return 0;
    ++p;
    num = (num << 4) | h;
    return 1;
}
#else
static void integer(void) __naked
{
    __asm
        call in_zero
        ld l,0x30
        call _skip
        ret z
        jp _digits
    in_zero:                        ; num = 0 and over = 0
        xor a
        ld (_over),a
    nm_zero:                        ; num = 0
        ld hl,0
        ld (_num),hl
        ret
    __endasm;
}

static uint16_t bounded(uint16_t max) __naked SPXN_FASTCALL
{
    (void)max;
    __asm
        push hl
        call _integer
        pop de                      ; DE = max
        ld hl,(_num)
        ld a,(_over)
        or a
        jr nz,bd_bad
        ex de,hl
        sbc hl,de                   ; max - num
        ex de,hl
        ret nc
    bd_bad:
        ex de,hl                    ; DE = num, which bad keeps
        call _bad
        ex de,hl
        ret
    __endasm;
}

static void number(void) __naked
{
    __asm
        ld l,0x2d
        call _skip
        call _integer
        ld l,0x2e
        call _skip
        call z,_digits
        ld hl,(_p)
        ld a,(hl)
        or 32
        cp 0x65
        ret nz
        inc hl
        ld (_p),hl
        ld l,0x2b
        call _skip
        ld l,0x2d
        call nz,_skip
        jp _digits
    __endasm;
}

static uint8_t hex_digit(void) __naked
{
    __asm
        ld hl,(_p)
        push hl
        ld l,(hl)
        call _hex_value
        ld a,l
        pop hl
        cp 16
        jr nc,hg_no
        inc hl
        ld (_p),hl
        ld hl,(_num)
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,hl
        or l
        ld l,a
        ld (_num),hl
        ld l,1
        ret
    hg_no:
        ld l,0
        ret
    __endasm;
}
#endif

/* Four hex digits; anything above 0xFF becomes 0, which is out of range as well. */
#ifdef OUIJA_HOST
static uint8_t unicode(void)
{
    uint8_t i;
    num = 0;
    for (i = 4; i; --i) check(hex_digit());
    return (uint8_t)(num >> 8) ? 0 : (uint8_t)num;
}
#else
static uint8_t unicode(void) __naked
{
    __asm
        call nm_zero
        ld b,4
    un_digit:
        push bc
        call _hex_digit
        call _check
        pop bc
        djnz un_digit
        ld hl,(_num)
        ld a,h
        or a
        ret z
        ld l,0
        ret
    __endasm;
}
#endif

/* Decodes one JSON string into line. A character outside 32..126 poisons line[0] and
   fills the length, so the value matches no key or identifier and fails the name limit. */
#ifdef OUIJA_HOST
static void string(void)
{
    uint8_t c, n = 0;
    expect('"');
    for (;;) {
        c = (uint8_t)*p++;
        if (c == '"') break;
        if (c < 32) {
            bad();
            break;
        }
        if (c == '\\') {
            c = (uint8_t)*p++;
            if (c == 'u') {
                c = unicode();
            } else if (c == 'b' || c == 'f' || c == 'n' || c == 'r' || c == 't') {
                c = 0;
            } else if (c != '"' && c != '\\' && c != '/') {
                bad();
                break;
            }
        }
        if ((uint8_t)(c - 32) > 94) {
            line[0] = 1;
            n = 127;
        }
        if (n < 127) line[n++] = (char)c;
    }
    line[n] = 0;
    x.length = n;
}
#else
static void string(void) __naked
{
    __asm
        ld l,0x22
        call _expect
        ld hl,(_p)
        ld de,_line                 ; DE = next cell of line, B = length so far
        ld b,0
    st_next:
        ld a,(hl)
        inc hl
        cp 0x22
        jr z,st_close
        cp 32
        jr c,st_bad
        cp 0x5c
        jr nz,st_put
        ld a,(hl)
        inc hl
        cp 0x75
        jr nz,st_escape
        ld (_p),hl                  ; unicode() reads at p and may fail
        push bc
        push de
        call _unicode
        ld a,l
        pop de
        pop bc
        ld hl,(_p)
        jr st_put
    st_escape:
        cp 0x22
        jr z,st_put
        cp 0x5c
        jr z,st_put
        cp 0x2f
        jr z,st_put
        cp 0x62
        jr z,st_control
        cp 0x66
        jr z,st_control
        cp 0x6e
        jr z,st_control
        cp 0x72
        jr z,st_control
        cp 0x74
        jr nz,st_bad
    st_control:
        xor a
    st_put:
        ld c,a
        sub 32
        cp 95
        jr c,st_room
        ld a,1                      ; outside 32..126: poison line and fill the length
        ld (_line),a
        ld b,127
        ld de,_line+127
    st_room:
        ld a,b
        cp 127
        jr nc,st_next
        ld a,c
        ld (de),a
        inc de
        inc b
        jr st_next
    st_bad:
        push bc
        push de
        call _bad                   ; parks p: it is not stored again
        pop de
        pop bc
        jr st_end
    st_close:
        ld (_p),hl
    st_end:
        xor a
        ld (de),a
        ld a,b
        ld (_x+101),a
        ret
    __endasm;
}
#endif

#ifdef OUIJA_HOST
static uint8_t lookup(void)
{
    const char *k = names;
    uint8_t id = 0, first = (uint8_t)line[0];
    do {
        if ((uint8_t)*k == first && !strcmp(k + 1, line + 1)) break;
        while (*k++) {}
        ++id;
    } while (*k);
    return id;
}
#else
static uint8_t lookup(void) __naked
{
    __asm
        ld hl,_names
        ld c,0                      ; C = id
    lk_key:
        push hl
        ld de,_line
        call sq_same
        pop hl
        jr z,lk_done
    lk_skip:
        ld a,(hl)
        inc hl
        or a
        jr nz,lk_skip
        inc c
        ld a,(hl)
        or a
        jr nz,lk_key
    lk_done:
        ld l,c
        ret
    sq_same:                        ; Z when the strings at DE and HL are equal; keeps BC
        ld a,(de)
        cp (hl)
        ret nz
        inc hl
        inc de
        or a
        jr nz,sq_same
        ret
    __endasm;
}
#endif

/* True when line is runs of lowercase hex, joined by dashes, of exactly these lengths. */
#ifdef OUIJA_HOST
static uint8_t hexid(const uint8_t *r) SPXN_FASTCALL
{
    const char *s = line;
    uint8_t c, n = *r;
    for (;;) {
        do {
            c = (uint8_t)*s++;
            if ((uint8_t)(c - '0') > 9 && (uint8_t)(c - 'a') > 5) return 0;
        } while (--n);
        n = *++r;
        if (!n) return !*s;
        if (*s++ != '-') return 0;
    }
}
#else
static uint8_t hexid(const uint8_t *r) __naked SPXN_FASTCALL
{
    (void)r;
    __asm
        ex de,hl                    ; DE = run lengths
        ld hl,_line
    hx_run:
        ld a,(de)
        ld b,a
    hx_digit:
        ld a,(hl)
        inc hl
        sub 0x30
        cp 10
        jr c,hx_next
        sub 0x31                    ; from a
        cp 6
        jr nc,hx_no
    hx_next:
        djnz hx_digit
        inc de
        ld a,(de)
        or a
        jr z,hx_end
        ld a,(hl)
        inc hl
        cp 0x2d
        jr z,hx_run
    hx_no:
        ld l,0
        ret
    hx_end:
        ld a,(hl)
        or a
        jr nz,hx_no
        ld l,1
        ret
    __endasm;
}
#endif

/* row: one peer object into reply.device/name; returns zero when it is not usable.
   A rejected name leaves the marker 1 in name[0]: no accepted character is below 32. */
#ifdef OUIJA_HOST
static void keep_line(char *dst) SPXN_FASTCALL
{
    strcpy(dst, line);
}

static char row(void)
{
    seen &= 0x00FFu;
    x.reply.device[0] = x.reply.name[0] = 0;
    object();
    check((uint8_t)(seen >> 8) & 1u);
    if (x.reply.name[0] == 1) x.reply.device[0] = 0;
    else if (!x.reply.name[0]) strcpy(x.reply.name, x.reply.device);
    return x.reply.device[0];
}
#else
static void keep_line(char *dst) __naked SPXN_FASTCALL
{
    (void)dst;
    __asm
        ex de,hl
        ld hl,_line
    kl_copy:                        ; the string at HL to DE
        ld a,(hl)
        ld (de),a
        inc hl
        inc de
        or a
        jr nz,kl_copy
        ret
    __endasm;
}

static char row(void) __naked
{
    __asm
        xor a
        ld (_seen+1),a
        ld (_x+49),a
        ld (_x+66),a
        call _object
        ld a,(_seen+1)
        rra
        call nc,_bad                ; no device key
        ld hl,_x+49
        ld a,(_x+66)
        dec a
        jr nz,rw_named
        ld (hl),a                   ; a rejected name: the row is not usable
    rw_named:
        inc a
        jr nz,rw_done
        push hl
        ld de,_x+66
        call kl_copy                ; no name: the device stands in
        pop hl
    rw_done:
        ld l,(hl)
        ret
    __endasm;
}
#endif

#ifdef OUIJA_HOST
static void ip(void)
{
    static const char *json;
    json = p;
    p = line;
    for (x.length = 0; x.length < 4; ++x.length) {
        if (x.length) must('.');
        x.reply.u.pair.address.ip4be[x.length] = (uint8_t)bounded(255u);
    }
    end_or(0);
    p = json;
}
#else
/* The address text is in line; x.length counts its four parts. */
static void ip(void) __naked
{
    __asm
        ld hl,(_p)
        push hl
        ld hl,_line
        ld (_p),hl
        xor a
    ip_part:
        ld (_x+101),a
        or a
        ld l,46
        call nz,_must
        ld hl,255
        call _bounded
        ld a,(_x+101)
        ld e,a
        ld d,0
        ld c,l                      ; C = the part
        ld hl,_x+41
        add hl,de
        ld (hl),c
        ld a,e
        inc a
        cp 4
        jr c,ip_part
        ld (_x+101),a
        ld l,0
        call _end_or
        pop hl
        ld (_p),hl
        ret
    __endasm;
}
#endif

/* The walk and the HTTP line machine. Their cartridge twins follow the same order below. */
#ifdef OUIJA_HOST
static void known(uint8_t id) SPXN_FASTCALL
{
    uint16_t bit = 1u << id;
    if (seen & bit) {
        bad();
        return;
    }
    seen |= bit;
    switch (id) {
    case K_PEERS:
        allowed = KEYS(K_DEVICE, 2);
        array();
        break;
    case K_CONNECTION:
        string();
        if (hexid(uuid_runs)) keep_line(x.reply.u.pair.connection);
        else bad();
        break;
    case K_PEER:
        allowed = KEYS(K_DEVICE, 3);
        check(row());
        break;
    case K_DEVICE:
        string();
        if (hexid(device_runs)) keep_line(x.reply.device);
        break;
    case K_NAME:
        string();
        if (x.length > 23) x.reply.name[0] = 1;
        else keep_line(x.reply.name);
        break;
    case K_ADDRESS:
        allowed = KEYS(K_IP, 2);
        object();
        break;
    case K_IP:
        string();
        ip();
        break;
    case K_INITIATOR:
        value();
        break;
    default: /* K_ERROR */
        string();
        break;
    case K_PORT:
        ws();
        x.reply.u.pair.address.port = bounded(65535u);
        if (!x.reply.u.pair.address.port) bad();
    }
}

static void member(void)
{
    uint8_t id;
    uint16_t outer;
    string();
    if (!nest && line[0] == 1) bad();
    expect(':');
    id = lookup();
    outer = allowed;
    if (nest || (uint8_t)(id - (uint8_t)outer) >= (uint8_t)(outer >> 8)) {
        value();
        return;
    }
    known(id);
    allowed = outer;
}

static void object(void)
{
    expect('{');
    if (eat('}')) return;
    do member();
    while (eat(','));
    expect('}');
}

static void array(void)
{
    expect('[');
    if (eat(']')) return;
    /* The lobby's elements were streamed: one left here was not, and would be lost. */
    if (!nest) bad();
    do value();
    while (eat(','));
    expect(']');
}

static void value(void)
{
    const char *s;
    uint8_t c;
    ws();
    if (nest == 8) {
        bad();
        return;
    }
    c = (uint8_t)*p;
    if ((c | 32) == '{') {
        ++nest;
        if (c == '{') object();
        else array();
        --nest;
        return;
    }
    if (c == '"') {
        string();
        return;
    }
    if (c == 't') s = word_true;
    else if (c == 'f') s = word_false;
    else if (c == 'n') s = word_null;
    else {
        number();
        return;
    }
    word(s);
}

static void parse(void)
{
    uint8_t t;
    *w = 0;
    p = body;
    seen = 0;
    allowed = KEYS(K_PEERS, 5);
    object();
    ws();
    if (p != w) bad();
    t = (uint8_t)seen;
    if (!t) t = MATCH_REPLY_EMPTY;
    else if (t == PAIR_KEYS) t = ((uint8_t)(seen >> 8) & ADDRESS_KEYS) == ADDRESS_KEYS ? MATCH_REPLY_PAIR : 0;
    else if (t != MATCH_REPLY_PEERS && t != MATCH_REPLY_ERROR) t = 0;
    x.reply.type = t;
    check(t);
}

static void frame(uint8_t f) SPXN_FASTCALL
{
    if (x.framing) bad();
    x.framing = f;
}

static void header(void)
{
    uint8_t id;
    char *v = strchr(line, ':');
    if (!v || v == line || *line == ' ' || *line == '\t') goto failed;
    *v = 0;
    p = v + 1;
    ws();
    id = lookup();
    if (id == K_CONNECTION || id == K_LENGTH || id == K_ENCODING) {
        if (x.length == 128) goto failed;
    } else {
        return;
    }
    if (id == K_CONNECTION) {
        if (strcmp(p, word_keep)) keep = 0;
        return;
    }
    if (id == K_LENGTH) {
        frame(ST_RAW);
        num = 0;
        over = 0;
        digits();
        if (over) bad();
        if (!num) x.framing = ST_DONE;
    } else {
        frame(ST_CHUNK_SIZE);
        word(word_chunked);
    }
    ws();
    end_or(0);
    return;
failed:
    bad();
}

static void line_done(void)
{
    p = line;
    switch (state) {
    case ST_STATUS:
        keep = line[7] & 1;
        line[7] |= 1;
        word(word_http);
        x.reply.status = bounded(599u);
        if (num < 200u) bad();
        end_or(' ');
        if (line[9] != '2') x.reply.type = MATCH_REPLY_ERROR;
        state = ST_HEADER;
        break;
    case ST_HEADER:
        if (line[0]) {
            header();
        } else {
            if (x.reply.status == 204u) {
                if (x.framing && x.framing != ST_DONE) bad();
                x.reply.type = MATCH_REPLY_EMPTY;
                x.framing = ST_DONE;
            }
            /* Raw until close: num wraps every 65536 bytes and drain_rx ignores its zero. */
            if (x.framing) {
                state = x.framing;
            } else {
                num = 0;
                state = ST_RAW;
            }
        }
        break;
    case ST_CHUNK_SIZE:
        num = 0;
        check(hex_digit());
        /* 0x7FFF at most: past 0x07FF a further digit stays unread, for end_or to refuse. */
        while (num < 0x0800u && hex_digit()) {}
        end_or(';');
        if (num) {
            state = ST_RAW;
        } else { /* Trailers are header lines; their end completes the response. */
            x.framing = ST_DONE;
            state = ST_HEADER;
        }
        break;
    default: /* ST_CHUNK_END */
        if (line[0]) bad();
        state = ST_CHUNK_SIZE;
    }
    x.length = 0;
}

static void feed(uint8_t c) SPXN_FASTCALL
{
    if (state == ST_DONE) goto failed;
    if (x.cr) {
        if (c != '\n') bad();
        x.cr = 0;
        line_done();
    } else if (c == '\r') {
        x.cr = 1;
        line[x.length < 128 ? x.length : 127] = 0;
    } else {
        if ((uint8_t)(c - 32) > 94 && c != '\t') goto failed;
        if (x.length >= 127) {
            if (state != ST_HEADER) goto failed;
            x.length = 128;
            line[127] = 0;
        } else {
            if (state != ST_STATUS && (uint8_t)(c - 'A') < 26) c += 32;
            line[x.length++] = (char)c;
        }
    }
    /* Counts down from 65536: the high byte drops below 0xE0 on byte 8193. */
    --x.control;
    if ((uint8_t)(x.control >> 8) >= 0xE0u) return;
failed:
    bad();
}
#else
/* member only passes the keys its object allows: 0 to 4 and 8 to 12. */
static void known(uint8_t id) __naked SPXN_FASTCALL
{
    (void)id;
    __asm
        ld c,l                      ; C = id
        ld hl,_seen
        bit 3,c
        jr z,kn_mask
        inc hl                      ; the peer keys are in the high byte
    kn_mask:
        ld a,c
        and 7
        ld b,a
        inc b
        ld a,0x80
    kn_bit:
        rlca
        djnz kn_bit
        ld b,a                      ; B = the bit of the key
        and (hl)
        jp nz,_bad                  ; the same key twice
        ld a,b
        or (hl)
        ld (hl),a
        ld a,c
        or a
        jr z,kn_peers
        cp 3
        jp z,_value                 ; initiator
        cp 4
        jr z,kn_peer
        cp 10
        jr z,kn_address
        cp 12
        jr z,kn_port
        push bc
        call _string                ; the other five take a string
        pop bc
        ld a,c
        dec a
        jr z,kn_connection
        dec a
        ret z                       ; error
        sub 6
        jr z,kn_device
        dec a
        jp nz,_ip
        ld a,(_x+101)               ; name
        cp 24
        ld hl,_x+66
        jp c,_keep_line
        ld (hl),1                   ; too long: the marker rejects the row
        ret
    kn_connection:
        ld hl,_uuid_runs
        call _hexid
        dec l
        jp nz,_bad
        ld hl,_x+4
        jp _keep_line
    kn_device:
        ld hl,_device_runs
        call _hexid
        dec l
        ret nz
        ld hl,_x+49
        jp _keep_line
    kn_peers:
        ld hl,0x0208
        ld (_allowed),hl
        jp _array
    kn_peer:
        ld hl,0x0308
        ld (_allowed),hl
        call _row
        jp _check
    kn_address:
        ld hl,0x020b
        ld (_allowed),hl
        jp _object
    kn_port:
        call _ws
        ld hl,65535
        call _bounded
        ld (_x+45),hl
        ld a,h
        or l
        ret nz
        jp _bad
    __endasm;
}

static void member(void) __naked
{
    __asm
        call _string
        ld a,(_nest)
        or a
        jr nz,mb_colon
        ld a,(_line)
        dec a
        call z,_bad                 ; a key outside 32..126 at the root
    mb_colon:
        ld l,0x3a
        call _expect
        ld a,(_nest)
        or a
        jp nz,_value
        call _lookup
        ld a,l
        ld hl,(_allowed)            ; L = the first key allowed, H = how many
        sub l
        cp h
        jp nc,_value
        add a,l
        push hl
        ld l,a
        call _known
        pop hl
        ld (_allowed),hl
        ret
    __endasm;
}

static void object(void) __naked
{
    __asm
        ld l,0x7b
        call _expect
        ld l,0x7d
        call _eat
        ret z
    ob_member:
        call _member
        ld l,0x2c
        call _eat
        jr z,ob_member
        ld l,0x7d
        jp _expect
    __endasm;
}

static void array(void) __naked
{
    __asm
        ld l,0x5b
        call _expect
        ld l,0x5d
        call _eat
        ret z
        ld a,(_nest)
        or a
        call z,_bad                 ; an element of the lobby that was not streamed
    ar_value:
        call _value
        ld l,0x2c
        call _eat
        jr z,ar_value
        ld l,0x5d
        jp _expect
    __endasm;
}

static void value(void) __naked
{
    __asm
        call _ws                    ; A = the character at p
        ld c,a
        ld hl,_nest
        ld a,(hl)
        cp 8
        jp z,_bad
        ld a,c
        cp 0x7b
        jr z,vl_object
        cp 0x5b
        jr z,vl_array
        cp 0x22
        jp z,_string
        ld hl,_word_true
        cp 0x74
        jr z,vl_word
        ld hl,_word_false
        cp 0x66
        jr z,vl_word
        ld hl,_word_null
        cp 0x6e
        jp nz,_number
    vl_word:
        jp _word
    vl_object:
        inc (hl)
        call _object
        jr vl_out
    vl_array:
        inc (hl)
        call _array
    vl_out:
        ld hl,_nest
        dec (hl)
        ret
    __endasm;
}

static void parse(void) __naked
{
    __asm
        ld hl,(_w)
        ld (hl),0
        ld hl,_body
        ld (_p),hl
        ld hl,0
        ld (_seen),hl
        ld h,5
        ld (_allowed),hl
        call _object
        call _ws                    ; HL = p
        ld de,(_w)
        or a
        sbc hl,de
        call nz,_bad
        ld hl,(_seen)               ; L = the root keys, H = the peer keys
        ld a,l
        ld c,3
        or a
        jr z,ps_type                ; no key: EMPTY
        ld c,0
        cp 0x1a
        jr nz,ps_single
        ld a,h
        and 0x18
        cp 0x18
        jr nz,ps_type
        ld c,2                      ; PAIR, with its address
        jr ps_type
    ps_single:
        cp 1
        jr z,ps_same
        cp 4
        jr nz,ps_type
    ps_same:
        ld c,a                      ; PEERS or ERROR alone
    ps_type:
        ld a,c
        ld (_x+2),a
        ld l,a
        jp _check
    __endasm;
}

static void frame(uint8_t f) __naked SPXN_FASTCALL
{
    (void)f;
    __asm
        ld c,l
        ld a,(_x+99)
        or a
        call nz,_bad                ; a second framing header
        ld a,c
        ld (_x+99),a
        ret
    __endasm;
}

static void header(void) __naked
{
    __asm
        ld hl,_line
        ld a,(hl)
        cp 0x20
        jr z,hd_bad
        cp 9
        jr z,hd_bad
        cp 0x3a
        jr z,hd_bad                 ; no name
    hd_colon:
        ld a,(hl)
        or a
        jr z,hd_bad
        cp 0x3a
        jr z,hd_name
        inc hl
        jr hd_colon
    hd_bad:
        jp _bad
    hd_name:
        ld (hl),0
        inc hl
        ld (_p),hl
        call _ws
        call _lookup
        ld a,l
        dec a
        jr z,hd_known
        sub 4
        jr z,hd_known
        dec a
        ret nz
    hd_known:
        ld a,(_x+101)
        cp 128
        jr z,hd_bad
        ld a,l
        dec a
        jr z,hd_connection
        sub 4
        jr z,hd_length
        ld l,4                      ; Transfer-Encoding: chunk sizes follow the headers
        call _frame
        ld hl,_word_chunked
        call _word
        jr hd_end
    hd_length:
        ld l,6                      ; Content-Length: raw bytes follow
        call _frame
        call in_zero
        call _digits
        ld a,(_over)
        or a
        call nz,_bad
        ld hl,(_num)
        ld a,h
        or l
        jr nz,hd_end
        ld a,7                      ; no body at all
        ld (_x+99),a
    hd_end:
        call _ws
        ld l,0
        jp _end_or
    hd_connection:
        ld de,(_p)
        ld hl,_word_keep
        call sq_same
        ret z
        xor a
        ld (_keep),a
        ret
    __endasm;
}

static void line_done(void) __naked
{
    __asm
        ld hl,_line
        ld (_p),hl
        ld a,(_state)
        sub 2
        jr z,ld_status
        dec a
        jr z,ld_header
        dec a
        jr z,ld_chunk
        ld a,(hl)                   ; the line after a chunk is empty
        or a
        call nz,_bad
        ld a,4
        jp ld_state
    ld_status:
        ld hl,_line+7
        ld a,(hl)
        and 1
        ld (_keep),a                ; HTTP/1.1 keeps the stream, HTTP/1.0 does not
        set 0,(hl)
        ld hl,_word_http
        call _word
        ld hl,599
        call _bounded
        ld (_x),hl
        ld de,200
        or a
        sbc hl,de
        call c,_bad
        ld l,0x20
        call _end_or
        ld a,(_line+9)
        cp 0x32
        jr z,ld_ok
        ld a,4
        ld (_x+2),a                 ; an HTTP error
    ld_ok:
        ld a,3
        jr ld_state
    ld_header:
        ld a,(hl)
        or a
        jr z,ld_blank
        call _header
        jr ld_end
    ld_blank:
        ld hl,(_x)
        ld de,204
        sbc hl,de
        ld hl,_x+99
        jr nz,ld_framing
        ld a,(hl)                   ; 204 has no body
        or a
        jr z,ld_empty
        cp 7
        call nz,_bad
    ld_empty:
        ld a,3
        ld (_x+2),a
        ld hl,_x+99
        ld (hl),7
    ld_framing:
        ld a,(hl)
        or a
        jr nz,ld_state
        call nm_zero                ; raw until close: num wraps and drain_rx ignores its zero
        ld a,6
        jr ld_state
    ld_chunk:
        call nm_zero
        call _hex_digit
        call _check
    ld_hex:
        ld a,(_num+1)
        cp 8
        jr nc,ld_size               ; a further digit would pass 0x7FFF: end_or refuses it
        call _hex_digit
        dec l
        jr z,ld_hex
    ld_size:
        ld l,0x3b
        call _end_or
        ld hl,(_num)
        ld a,h
        or l
        ld a,6
        jr nz,ld_state
        ld a,7                      ; the last chunk: trailers are header lines
        ld (_x+99),a
        ld a,3
    ld_state:
        ld (_state),a
    ld_end:
        xor a
        ld (_x+101),a
        ret
    __endasm;
}

static void feed(uint8_t c) __naked SPXN_FASTCALL
{
    (void)c;
    __asm
        ld e,l                      ; E = c
        ld a,(_state)
        cp 7
        jr z,fd_bad
        ld c,a                      ; C = state
        ld hl,_x+100
        ld a,(hl)
        or a
        jr z,fd_char
        ld (hl),0                   ; after CR
        ld a,e
        cp 10
        call nz,_bad
        call _line_done
        jr fd_count
    fd_char:
        ld a,e
        cp 13
        jr nz,fd_plain
        inc (hl)
        inc hl
        ld a,(hl)
        cp 128
        jr c,fd_cr_at
        ld a,127
    fd_cr_at:
        ld e,a
        xor a
        jr fd_put
    fd_plain:
        ld a,e
        cp 9
        jr z,fd_valid
        sub 32
        cp 95
        jr nc,fd_bad
    fd_valid:
        inc hl
        ld a,(hl)                   ; x.length
        cp 127
        jr c,fd_case
        ld a,c
        cp 3                        ; ST_HEADER
        jr nz,fd_bad
        ld (hl),128
        ld e,127
        xor a
        jr fd_put
    fd_case:
        ld a,c
        cp 2
        ld a,e
        jr z,fd_store               ; the status line keeps its case
        sub 0x41
        cp 26
        ld a,e
        jr nc,fd_store
        or 32
    fd_store:
        ld e,(hl)
        inc (hl)
    fd_put:
        ld d,0
        ld hl,_line
        add hl,de
        ld (hl),a
    fd_count:
        ld hl,(_x+90)               ; from 65536: the high byte drops below 0xE0 on byte 8193
        dec hl
        ld (_x+90),hl
        ld a,h
        cp 0xe0
        ret nc
    fd_bad:
        jp _bad
    __endasm;
}
#endif

/* peers_prefix: true when the window up to open, the '[' that reached depth 2, reads {"peers":[. */
#ifdef OUIJA_HOST
static const char *skip_ws(const char *s) SPXN_FASTCALL
{
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') ++s;
    return s;
}

static uint8_t peers_prefix(const char *open) SPXN_FASTCALL
{
    const char *s = skip_ws(body);
    if (*s != '{') return 0;
    s = skip_ws(s + 1);
    if (memcmp(s, word_peers, 7)) return 0;
    s = skip_ws(s + 7);
    return *s == ':' && skip_ws(s + 1) == open;
}
#else
/* Also leaves the character it stops on in A, and keeps BC and DE. */
static const char *skip_ws(const char *s) __naked SPXN_FASTCALL
{
    (void)s;
    __asm
    sw_next:
        ld a,(hl)
        cp 32
        jr z,sw_skip
        cp 9
        jr z,sw_skip
        cp 10
        jr z,sw_skip
        cp 13
        ret nz
    sw_skip:
        inc hl
        jr sw_next
    __endasm;
}

static uint8_t peers_prefix(const char *open) __naked SPXN_FASTCALL
{
    (void)open;
    __asm
        push hl
        ld hl,_body
        call _skip_ws
        cp 0x7b
        jr nz,pp_no
        inc hl
        call _skip_ws
        ld de,_word_peers
        ld b,7
    pp_char:
        ld a,(de)
        cp (hl)
        jr nz,pp_no
        inc de
        inc hl
        djnz pp_char
        call _skip_ws
        cp 0x3a
        jr nz,pp_no
        inc hl
        call _skip_ws
        pop de
        or a
        sbc hl,de
        ld l,1
        ret z
        dec l
        ret
    pp_no:
        pop de
        ld l,0
        ret
    __endasm;
}
#endif

#ifdef OUIJA_HOST
static void scan(char *s, uint8_t n) SPXN_CALLEE
{
    uint8_t c;
    for (; n; --n, ++s) {
        c = (uint8_t)*s;
        if (x.quote) { /* 1 in a string, 2 after its backslash */
            if (x.quote == 2) x.quote = 1;
            else if (c == '\\') x.quote = 2;
            else if (c == '"') x.quote = 0;
        } else if (c == '"') {
            x.quote = 1;
        } else if (c == '{' || c == '[') {
            if (++x.depth == 2 && c == '[' && !x.stream) {
                x.stream = 2;
                if (peers_prefix(s)) { x.stream = 1; x.start = s + 1; }
            }
        } else if (c == '}' || c == ']') {
            if (x.depth-- == 3 && x.stream == 1) x.cut = s + 1;
            else if (x.depth == 1 && x.stream == 1) x.stream = 3;
        }
    }
}
#else
static void scan(char *s, uint8_t n) __naked SPXN_CALLEE
{
    (void)s; (void)n;
    __asm
        pop bc
        pop hl                      ; HL = next byte
        dec sp
        pop af                      ; A = bytes to follow
        push bc
        or a
        ret z
        ld b,a
    sc_byte:
        ld c,(hl)
        inc hl
        ld de,_x+103                ; quote: 1 in a string, 2 after its backslash
        ld a,(de)
        or a
        jr z,sc_plain
        dec a
        ld a,1
        jr nz,sc_quote              ; the escaped character ends the escape
        ld a,c
        cp 0x5c
        ld a,2
        jr z,sc_quote
        ld a,c
        cp 0x22
        jr nz,sc_next
        xor a
    sc_quote:
        ld (de),a
    sc_next:
        djnz sc_byte
        ret
    sc_plain:
        ld a,c
        cp 0x22
        ld a,1
        jr z,sc_quote
        ld a,c
        dec de                      ; DE = depth
        cp 0x7b
        jr z,sc_open
        cp 0x5b
        jr z,sc_open
        cp 0x7d
        jr z,sc_close
        cp 0x5d
        jr nz,sc_next
    sc_close:
        ld a,(de)
        dec a
        ld (de),a
        ld c,a                      ; C = depth left
        ld a,(_x+104)
        dec a
        jr nz,sc_next               ; only a lobby is cut
        ld a,c
        cp 2
        jr nz,sc_array
        ld (_x+96),hl               ; an element closed: the cut follows it
        jr sc_next
    sc_array:
        dec a
        jr nz,sc_next
        ld a,3                      ; the array of peers closed
        ld (_x+104),a
        jr sc_next
    sc_open:
        ex de,hl
        inc (hl)
        ld a,(hl)
        ex de,hl
        cp 2
        jr nz,sc_next
        ld a,c
        cp 0x5b
        jr nz,sc_next
        ld de,_x+104
        ld a,(de)
        or a
        jr nz,sc_next
        ld a,2                      ; not a lobby, unless the window reads as one up to here
        ld (de),a
        push bc
        push hl
        dec hl
        call _peers_prefix
        ld a,l
        pop hl
        pop bc
        or a
        jr z,sc_next
        ld a,1
        ld (_x+104),a
        ld (_x+94),hl
        jr sc_next
    __endasm;
}
#endif

/* The walk borrows line, num and over: an element waits while a header or chunk line is
   half read (x.length counts its bytes). */
#ifdef OUIJA_HOST
static uint8_t pending(void)
{
    return x.cut > x.start && !x.length;
}

/* Validates the first complete element and moves the window down over it. MATCH_API_PEER for
   a usable peer; an unusable one is skipped, as the whole-body walk skipped it. */
static int8_t next_peer(void)
{
    /* Not recursive: these temporaries avoid SDCC stack-frame traffic. */
    static char *first, *end;
    static char saved;
    static uint8_t usable;
    static uint16_t used, raw_left;
    first = x.start; end = x.cut; raw_left = num;
    do {
        saved = *end;
        *end = 0; /* the walk cannot run past the last complete element */
        p = first;
        nest = 0;
        allowed = KEYS(K_DEVICE, 2);
        if (x.later) expect(',');
        x.later = 1;
        usable = (uint8_t)row();
        *end = saved;
        num = raw_left; x.length = 0;
        if (x.failed) return fail();
        used = (uint16_t)(p - first);
        memmove(first, p, (uint16_t)(w - p));
        w -= used; end -= used; x.cut = end;
        if (usable && !x.reply.type) { /* HTTP errors never publish provisional contacts. */
            if (x.reply.count != 255) ++x.reply.count;
            return MATCH_API_PEER;
        }
    } while (end > first);
    return 0;
}

/* Received bytes not yet consumed stay in rx: a full window waits for next_peer. */

static uint8_t drain_rx(void)
{
    const char *q;
    uint8_t flags = (uint8_t)spxn_poll(), step;
    int16_t n;

    /* Bit 7 is POLLNVAL and is also set in every negative SPXN_* code. */
    if (flags & SPXN_POLLNVAL) {
        bad();
    } else if (!x.rx_left) {
        if (flags & SPXN_POLLIN) {
            n = spxn_recv(rx, 64);
            if (n < 0) bad();
            else { x.rx_left = (uint8_t)n; x.rx_at = 0; }
        }
        if (!x.failed && !x.rx_left && (flags & SPXN_POLLHUP)) {
            if (state == ST_RAW && !x.framing) state = ST_DONE;
            else bad();
        }
    }
    if (x.rx_left) x.idle = 0;
    for (q = rx + x.rx_at; x.rx_left; ) {
        if (state == ST_RAW) {
            step = x.rx_left;
            if ((uint16_t)(num - 1u) < step) step = (uint8_t)num;
            if ((uint16_t)(body + MATCH_API_WINDOW - w) < step) step = (uint8_t)(body + MATCH_API_WINDOW - w);
            if (!step) { /* full: only a complete element can make room */
                if (x.cut <= x.start) bad();
                break;
            }
            memcpy(w, q, step);
            scan(w, step);
            w += step; q += step; x.rx_left -= step;
            if (!(num -= step) && x.framing) state = x.framing + 1;
        } else {
            feed((uint8_t)*q++);
            --x.rx_left;
        }
    }
    x.rx_at = (uint8_t)(q - rx);
    return flags;
}

int8_t match_api_poll(void)
{
    if (state < ST_STATUS) return (int8_t)(state + state - 1);
    if (!pending() && state != ST_DONE) {
        ++x.idle;
        x.flags = drain_rx();
        /* Stop for a streamed row; otherwise one more poll may read another 64 bytes. */
        if (!x.idle && !x.failed && !pending() && state != ST_DONE) x.flags |= drain_rx();
        if (x.idle > 1500u) bad();
    }
    if (!x.failed && pending()) return next_peer();
    if (state == ST_DONE) {
        if (!x.reply.type) parse();
        if (!x.failed) {
            if (!keep || (x.flags & SPXN_POLLHUP)) match_api_close();
            state = ST_READY;
            return 1;
        }
    }
    if (!x.failed) return 0;
    return fail();
}
#else
/* Also returns carry when an element waits. */
static uint8_t pending(void) __naked
{
    __asm
        ld hl,(_x+94)
        ld de,(_x+96)
        or a
        sbc hl,de                   ; carry when cut is past start
        ld l,0
        ret nc
        ld a,(_x+101)
        or a
        ret nz
        inc l
        scf
        ret
    __endasm;
}

/* first is x.start and end is x.cut all along; the raw count and the byte under the NUL wait
   on the stack. */
static int8_t next_peer(void) __naked
{
    __asm
        ld hl,(_num)
        push hl                     ; the raw bytes still to come
    np_element:
        ld hl,(_x+96)
        ld a,(hl)
        push af                     ; the byte after the last complete element
        ld (hl),0                   ; the walk cannot run past it
        ld hl,(_x+94)
        ld (_p),hl
        xor a
        ld (_nest),a
        ld hl,0x0208
        ld (_allowed),hl
        ld hl,_x+105
        ld a,(hl)
        ld (hl),1
        or a
        ld l,0x2c
        call nz,_expect
        call _row
        pop af
        ld c,l                      ; C = usable
        ld hl,(_x+96)
        ld (hl),a
        pop hl
        push hl
        ld (_num),hl
        xor a
        ld (_x+101),a
        ld a,(_x+98)
        or a
        jr nz,np_fail
        push bc
        ld hl,(_w)
        ld de,(_p)
        sbc hl,de
        ld b,h
        ld c,l                      ; BC = bytes after the element
        ex de,hl                    ; HL = p
        ld de,(_x+94)
        push hl
        sbc hl,de                   ; the length of the element
        ex (sp),hl
        ld a,b
        or c
        jr z,np_moved
        ldir                        ; the rest of the window down over it
    np_moved:
        ld (_w),de
        pop de
        ld hl,(_x+96)
        sbc hl,de
        ld (_x+96),hl
        pop bc
        ld a,c
        or a
        jr z,np_more
        ld a,(_x+2)
        or a
        jr nz,np_more               ; an HTTP error publishes no provisional contact
        ld hl,_x+3
        inc (hl)
        jr nz,np_peer
        dec (hl)                    ; the count stays at 255
    np_peer:
        pop hl
        ld l,2
        ret
    np_more:
        ld hl,(_x+94)
        ld de,(_x+96)
        or a
        sbc hl,de
        jp c,np_element             ; another complete element
        pop hl
        ld l,0
        ret
    np_fail:
        pop hl
        jp _fail
    __endasm;
}

/* Received bytes not yet consumed stay in rx: a full window waits for next_peer. */
static uint8_t drain_rx(void) __naked
{
    __asm
        call _spxn_poll
        push hl                     ; L = flags, for the return
        bit 7,l                     ; POLLNVAL, also set in every negative SPXN_* code
        jr nz,dr_bad
        ld a,(_x+108)
        or a
        jr nz,dr_have               ; what the window could not take last time goes first
        bit 2,l
        jr z,dr_hup
        ld hl,64
        push hl
        ld hl,_body+384
        push hl
        call _spxn_recv
        bit 7,h
        jr nz,dr_bad
        ld h,l
        ld l,0
        ld (_x+107),hl              ; rx_at = 0, rx_left = the bytes received
        ld a,h
        or a
        jr nz,dr_have
        pop hl
        push hl
    dr_hup:
        bit 1,l
        jr z,dr_have
        ld a,(_state)
        cp 6
        jr nz,dr_bad
        ld a,(_x+99)
        or a
        jr nz,dr_bad
        ld a,7                      ; raw until close: the response is complete
        ld (_state),a
        jr dr_have
    dr_bad:
        call _bad
    dr_have:
        ld a,(_x+108)
        or a
        jp z,dr_out
        ld hl,0
        ld (_x+92),hl
    dr_loop:
        ld a,(_x+108)
        or a
        jp z,dr_out
        ld a,(_state)
        cp 6
        jr z,dr_raw
        ld hl,_x+108
        dec (hl)
        dec hl
        ld e,(hl)
        inc (hl)
        ld d,0
        ld hl,_body+384
        add hl,de
        ld l,(hl)
        call _feed
        jr dr_loop
    dr_raw:
        ld a,(_x+108)
        ld c,a                      ; C = step: what is left in rx,
        ld hl,(_num)
        dec hl
        ld a,h
        or a
        jr nz,dr_window
        ld a,l
        cp c
        jr nc,dr_window
        inc a
        ld c,a                      ; what the body or its chunk still expects
    dr_window:
        ld hl,_body+384
        ld de,(_w)
        or a
        sbc hl,de
        ld a,h
        or a
        jr nz,dr_step
        ld a,l
        cp c
        jr nc,dr_step
        ld c,a                      ; and what fits in the window
    dr_step:
        ld a,c
        or a
        jr nz,dr_copy
        ld hl,(_x+94)               ; full: only a complete element can make room
        ld de,(_x+96)
        sbc hl,de
        call nc,_bad
        jr dr_out
    dr_copy:
        ld hl,_x+108
        ld a,(hl)
        sub c
        ld (hl),a
        dec hl
        ld a,(hl)
        ld e,a
        add a,c
        ld (hl),a
        ld d,0
        ld hl,_body+384
        add hl,de                   ; HL = the next byte in rx
        ld de,(_w)
        ld b,0
        push de
        push bc
        ldir
        ld (_w),de
        pop bc
        pop hl
        push bc
        ld a,c
        push af
        inc sp
        push hl
        call _scan
        pop bc
        ld hl,(_num)
        or a
        sbc hl,bc
        ld (_num),hl
        jp nz,dr_loop
        ld a,(_x+99)
        or a
        jp z,dr_loop
        inc a                       ; the body or the chunk ended
        ld (_state),a
        jp dr_loop
    dr_out:
        pop hl
        ret
    __endasm;
}

int8_t match_api_poll(void) __naked
{
    __asm
        ld a,(_state)
        cp 2
        jr nc,mp_live
        add a,a
        dec a
        ld l,a
        ret
    mp_live:
        call mp_busy
        jr nz,mp_ready
        ld hl,(_x+92)
        inc hl
        ld (_x+92),hl
        call _drain_rx
        ld a,l
        ld (_x+106),a
        ld hl,(_x+92)
        ld a,h
        or l
        jr nz,mp_idle
        ld a,(_x+98)
        or a
        jr nz,mp_idle
        call mp_busy                ; stop for a streamed row; otherwise read another 64 bytes
        jr nz,mp_idle
        call _drain_rx
        ld a,(_x+106)
        or l
        ld (_x+106),a
    mp_idle:
        ld hl,(_x+92)
        ld de,1501
        or a
        sbc hl,de
        call nc,_bad
    mp_ready:
        ld a,(_x+98)
        or a
        jr nz,mp_whole
        call _pending
        jp c,_next_peer
    mp_whole:
        ld a,(_state)
        cp 7
        jr nz,mp_result
        ld a,(_x+2)
        or a
        call z,_parse
        ld a,(_x+98)
        or a
        jr nz,mp_result
        ld a,(_keep)
        or a
        jr z,mp_close
        ld a,(_x+106)
        and 2
        jr z,mp_kept
    mp_close:
        call _match_api_close
    mp_kept:
        ld a,1
        ld (_state),a
        ld l,a
        ret
    mp_result:
        ld a,(_x+98)
        or a
        ld l,a
        ret z
        jp _fail
    mp_busy:                        ; Z when no element waits and the response is not complete
        call _pending
        ld a,(_state)
        sub 7
        cp 1
        sbc a,a
        or l
        ret
    __endasm;
}
#endif

static void put(const char *s) SPXN_FASTCALL
{
    while (*s) *w++ = *s++;
}

static void put_decimal(uint16_t v) SPXN_FASTCALL
{
    w = decimal_digits(w, v);
}

/* start() writes the header from the start of body before it moves the JSON down from the
   request buffer: the longest header (64-character instance, five-digit request, four-digit
   length) must end before that buffer begins. Named arrays: SDCC emits a literal again when
   sizeof names it. */
static const char header_host[] = "POST /match HTTP/1.1\r\nHost: ",
    header_instance[] = "\r\nContent-Type: application/json\r\nConnection: keep-alive\r\nX-Match-Instance: ",
    header_request[] = "\r\nX-Match-Request: ", header_length[] = "\r\nContent-Length: ", header_end[] = "\r\n\r\n";
OUIJA_STATIC_ASSERT(header_before_request,
                    sizeof header_host + sizeof host + sizeof header_instance + sizeof header_request +
                    sizeof header_length + sizeof header_end - 6u + 64u + 5u + 4u <=
                    sizeof body - MATCH_API_REQUEST_BYTES);
OUIJA_STATIC_ASSERT(length_digits, MATCH_API_BODY_MAX <= 9999u);

char *match_api_request_buffer(void)
{
    return body + sizeof body - MATCH_API_REQUEST_BYTES;
}

int8_t match_api_start(const char *json, const char *instance, uint16_t request)
{
    const char *s;
    uint16_t n;
    uint8_t c, i;

    if (stream && (state != ST_READY || spxn_poll())) match_api_close();
    memset(&x, 0, sizeof x);
    x.start = x.cut = body;
    if (!json || (n = (uint16_t)strlen(json)) > MATCH_API_BODY_MAX) goto failed;
    s = instance;
    i = 0;
    while ((c = (uint8_t)*s++) != 0) {
        if (i++ == 64 || !((uint8_t)((c | 32) - 'a') < 26 || (uint8_t)(c - '0') < 10 || c == '-' || c == '_'))
            goto failed;
    }
    if (!i) goto failed;
    w = body;
    put(header_host);
    put(host);
    put(header_instance);
    put(instance);
    put(header_request);
    put_decimal(request);
    put(header_length);
    put_decimal(n);
    put(header_end);
    if (!stream) {
        if (spxtls_connect(host) < 0) goto failed;
        stream = 1;
    }
    /* One TLS record when it fits: the request and its body arrive together. */
    if ((uint16_t)(w - body) + n <= sizeof body) {
        memmove(w, json, n);
        w += n;
        n = 0;
    }
    if (spxn_send_all(body, (uint16_t)(w - body), 50) || (n && spxn_send_all(json, n, 50))) goto failed;
    w = body;
    state = ST_STATUS;
    return 0;
failed:
    return fail();
}
