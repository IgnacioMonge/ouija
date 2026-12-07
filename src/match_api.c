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

static void bad(void)
{
    x.failed = 1;
    p = "";
}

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

/* Four hex digits; anything above 0xFF becomes 0, which is out of range as well. */
static uint8_t unicode(void)
{
    uint8_t i;
    num = 0;
    for (i = 4; i; --i) check(hex_digit());
    return (uint8_t)(num >> 8) ? 0 : (uint8_t)num;
}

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

static void keep_line(char *dst) SPXN_FASTCALL
{
    strcpy(dst, line);
}

/* One peer object into reply.device/name; returns zero when it is not usable.
   A rejected name leaves the marker 1 in name[0]: no accepted character is below 32. */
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
static uint8_t *ip_bytes(void) { return x.reply.u.pair.address.ip4be; }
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
        push de
        push hl
        call _ip_bytes
        pop bc                      ; C = the part
        pop de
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
    if (c == 't') s = "true";
    else if (c == 'f') s = "false";
    else if (c == 'n') s = "null";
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
    if (id == K_CONNECTION) {
        if (strcmp(p, "keep-alive")) keep = 0;
        return;
    }
    if (id == K_LENGTH) {
        frame(ST_RAW);
        num = 0;
        over = 0;
        digits();
        if (over) bad();
        if (!num) x.framing = ST_DONE;
    } else if (id == K_ENCODING) {
        frame(ST_CHUNK_SIZE);
        word("chunked");
    } else {
        return;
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
        word("HTTP/1.1 ");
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
        while (hex_digit()) {
            if (num > 0x7FFFu) bad();
        }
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
    } else {
        if (c == '\r') {
            x.cr = 1;
            c = 0;
        } else {
            if (x.length == 127 || ((uint8_t)(c - 32) > 94 && c != '\t')) goto failed;
            if (state != ST_STATUS && (uint8_t)(c - 'A') < 26) c += 32;
        }
        line[x.length++] = (char)c;
    }
    /* Counts down from 65536: the high byte drops below 0xE0 on byte 8193. */
    --x.control;
    if ((uint8_t)(x.control >> 8) >= 0xE0u) return;
failed:
    bad();
}

static const char *skip_ws(const char *s) SPXN_FASTCALL
{
    while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') ++s;
    return s;
}

/* True when the window up to open, the '[' that reached depth 2, reads {"peers":[. */
static uint8_t peers_prefix(const char *open) SPXN_FASTCALL
{
    const char *s = skip_ws(body);
    if (*s != '{') return 0;
    s = skip_ws(s + 1);
    if (memcmp(s, "\"peers\"", 7)) return 0;
    s = skip_ws(s + 7);
    return *s == ':' && skip_ws(s + 1) == open;
}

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
    } else if (x.rx_left) {
        /* what the window could not take last time goes first */
    } else if (flags & SPXN_POLLIN) {
        n = spxn_recv(rx, 64);
        if (n < 0) bad();
        else { x.rx_left = (uint8_t)n; x.rx_at = 0; }
    } else if (flags & SPXN_POLLHUP) {
        if (state == ST_RAW && !x.framing) state = ST_DONE;
        else bad();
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
