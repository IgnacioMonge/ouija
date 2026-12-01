/* Public Spectranext MATCH HTTPS API; GPL-2.0-only.
   HTTP is one byte machine; the body is buffered, then walked by a recursive JSON
   validator. Every failure goes through bad(): a sticky flag plus a cursor parked on a
   NUL, so the walk unwinds by itself and needs no check after each step. */
#include "match_api.h"
#include "codec.h"
#include "spxtls.h"
#include "spxn_stream.h"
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

/* Everything start() clears in one memset. */
static struct {
    MatchReply reply;
    uint16_t control, idle;
    uint8_t failed, framing, cr, length;
} x;

static char line[128], body[MATCH_API_BODY_MAX + 1u];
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

/* True when line is runs of lowercase hex, joined by dashes, of exactly these lengths.
   x.length is free here and is cheaper than a local as the run counter. */
static uint8_t hexid(const uint8_t *r) SPXN_FASTCALL
{
    const char *s = line;
    uint8_t c;
    x.length = *r;
    for (;;) {
        do {
            c = (uint8_t)*s++;
            if ((uint8_t)(c - '0') > 9 && (uint8_t)(c - 'a') > 5) return 0;
        } while (--x.length);
        x.length = *++r;
        if (!x.length) return !*s;
        if (*s++ != '-') return 0;
    }
}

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

static void peer_row(void)
{
    char *start = (char *)p;
    MatchPeer *peer;
    if (!row() || x.failed || x.reply.count == MATCH_API_PEERS_MAX) return;
    peer = &x.reply.u.peers[x.reply.count++];
    /* Decoded fields fit inside this consumed object's JSON, before the live cursor. */
    peer->device = peer->name = strcpy(start, x.reply.device);
    if (strcmp(x.reply.name, x.reply.device))
        peer->name = strcpy(start + sizeof x.reply.device, x.reply.name);
}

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
    do {
        if (nest) value();
        else peer_row();
    } while (eat(','));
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
        if (over || num > MATCH_API_BODY_MAX) bad();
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
            /* Raw until close: num starts at 65536, so the run never ends by count. */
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
            if (num > MATCH_API_BODY_MAX) bad();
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

static uint8_t drain_rx(void)
{
    char rx[64];
    const char *q;
    uint8_t flags = (uint8_t)spxn_poll(), left = 0;
    int16_t n;

    /* Bit 7 is POLLNVAL and is also set in every negative SPXN_* code. */
    if (flags & SPXN_POLLNVAL) {
        bad();
    } else if (flags & SPXN_POLLIN) {
        n = spxn_recv(rx, sizeof rx);
        if (n < 0) bad();
        else left = (uint8_t)n;
    } else if (flags & SPXN_POLLHUP) {
        if (state == ST_RAW && !x.framing) state = ST_DONE;
        else bad();
    }
    if (left) x.idle = 0;
    for (q = rx; left; ) {
        if (state == ST_RAW) {
            uint8_t step = left;
            if ((uint16_t)(num - 1u) < step) step = (uint8_t)num;
            if (w > body + MATCH_API_BODY_MAX - step) { bad(); break; }
            memcpy(w, q, step);
            w += step; q += step; left -= step;
            if (!(num -= step)) state = x.framing + 1;
        } else {
            feed((uint8_t)*q++);
            --left;
        }
    }
    return flags;
}

int8_t match_api_poll(void)
{
    uint8_t flags;

    if (state < ST_STATUS) return (int8_t)(state + state - 1);
    ++x.idle;
    flags = drain_rx();
    /* Progress resets idle; each call re-polls and reuses the same 64-byte frame. */
    if (!x.idle && !x.failed && state != ST_DONE) flags |= drain_rx();
    if (x.idle > 1500u) bad();
    if (state == ST_DONE) {
        if (!x.reply.type) parse();
        if (!x.failed) {
            if (!keep || (flags & SPXN_POLLHUP)) match_api_close();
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
    if (!json || (n = (uint16_t)strlen(json)) > MATCH_API_BODY_MAX) goto failed;
    s = instance;
    i = 0;
    while ((c = (uint8_t)*s++) != 0) {
        if (i++ == 64 || !((uint8_t)((c | 32) - 'a') < 26 || (uint8_t)(c - '0') < 10 || c == '-' || c == '_'))
            goto failed;
    }
    if (!i) goto failed;
    w = body;
    put("POST /match HTTP/1.1\r\nHost: ");
    put(host);
    put("\r\nContent-Type: application/json\r\nConnection: keep-alive\r\nX-Match-Instance: ");
    put(instance);
    put("\r\nX-Match-Request: ");
    put_decimal(request);
    put("\r\nContent-Length: ");
    put_decimal(n);
    put("\r\n\r\n");
    if (!stream) {
        if (spxtls_connect(host) < 0) goto failed;
        stream = 1;
    }
    /* One TLS record when it fits: the request and its body arrive together. */
    if ((uint16_t)(w - body) + n <= sizeof body) {
        memcpy(w, json, n);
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
