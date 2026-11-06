/* Bounded foreground MATCH HTTPS client; GPL-2.0-only. */
#include "match_api.h"
#include "spxtls.h"
#include "spxn_stream.h"
#include <string.h>

static MatchReply reply;
static char body[MATCH_API_BODY_MAX], line[128];
static uint8_t rx[64];
static uint16_t used, line_used, remaining, header_bytes, polls;
static uint8_t state, cr, have_length, chunked, have_status;
static uint8_t stream_open, close_after_reply;
static const char *pos, *end;

enum { CLOSED, HEADERS, FIXED, UNTIL_CLOSE, CHUNK_SIZE, CHUNK_DATA,
       CHUNK_CR, CHUNK_LF, TRAILERS, READY, FAILED };

void match_api_close(void)
{
    if (stream_open) spxn_close();
    stream_open = 0;
    state = CLOSED;
}

static int8_t fail(const char *reason)
{
    spxn_close();
    stream_open = 0;
    state = FAILED;
    strncpy(reply.error, reason, sizeof reply.error - 1u);
    reply.error[sizeof reply.error - 1u] = 0;
    reply.type = MATCH_REPLY_ERROR;
    return -1;
}

static void ws(void)
{
    while (pos < end && (*pos == ' ' || *pos == '\r' || *pos == '\n' || *pos == '\t')) ++pos;
}

static uint8_t take(char c)
{
    ws();
    if (pos == end || *pos != c) return 0;
    ++pos;
    return 1;
}

static int8_t hex(uint8_t c)
{
    if (c >= '0' && c <= '9') return (int8_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
    return -1;
}

/* Decode while consuming the whole string, including incompatible long/UTF-8 values. */
static int16_t string(char *out, uint8_t cap)
{
    uint16_t n = 0, value;
    uint8_t c, i, bad = 0;
    int8_t h;
    if (!take('"')) return -1;
    while (pos < end) {
        c = (uint8_t)*pos++;
        if (c == '"') {
            if (cap) out[bad ? 0 : n < cap ? n : cap - 1u] = 0;
            return bad ? -2 : (int16_t)n;
        }
        if (c < 32) return -1;
        if (c == '\\') {
            if (pos == end) return -1;
            c = (uint8_t)*pos++;
            if (c == 'u') {
                value = 0;
                for (i = 0; i < 4; ++i) {
                    if (pos == end || (h = hex((uint8_t)*pos++)) < 0) return -1;
                    value = (uint16_t)((value << 4) | (uint8_t)h);
                }
                if (value < 32 || value > 126) bad = 1;
                c = (uint8_t)value;
            } else if (c == 'b' || c == 'f' || c == 'n' || c == 'r' || c == 't') {
                bad = 1;
            } else if (c != '"' && c != '\\' && c != '/') return -1;
        } else if (c > 126) bad = 1;
        if (!bad && cap && n < cap - 1u) out[n] = (char)c;
        ++n;
    }
    return -1;
}

static uint8_t literal(const char *s)
{
    uint8_t n = (uint8_t)strlen(s);
    ws();
    if ((uint16_t)(end - pos) < n || memcmp(pos, s, n)) return 0;
    pos += n;
    return 1;
}

static uint8_t number(void)
{
    ws();
    if (pos < end && *pos == '-') ++pos;
    if (pos == end) return 0;
    if (*pos == '0') ++pos;
    else {
        if (*pos < '1' || *pos > '9') return 0;
        do { ++pos; } while (pos < end && *pos >= '0' && *pos <= '9');
    }
    if (pos < end && *pos == '.') {
        ++pos;
        if (pos == end || *pos < '0' || *pos > '9') return 0;
        do { ++pos; } while (pos < end && *pos >= '0' && *pos <= '9');
    }
    if (pos < end && (*pos == 'e' || *pos == 'E')) {
        ++pos;
        if (pos < end && (*pos == '+' || *pos == '-')) ++pos;
        if (pos == end || *pos < '0' || *pos > '9') return 0;
        do { ++pos; } while (pos < end && *pos >= '0' && *pos <= '9');
    }
    return 1;
}

static uint8_t skip(uint8_t depth)
{
    char close;
    if (depth == 8) return 0;
    ws();
    if (pos == end) return 0;
    if (*pos == '"') return string(0, 0) != -1;
    if (*pos != '{' && *pos != '[')
        return literal("true") || literal("false") || literal("null") || number();
    close = *pos++ == '{' ? '}' : ']';
    if (take(close)) return 1;
    do {
        if (close == '}' && (string(0, 0) == -1 || !take(':'))) return 0;
        if (!skip((uint8_t)(depth + 1u))) return 0;
        if (take(close)) return 1;
    } while (take(','));
    return 0;
}

static uint8_t id(const char *s)
{
    uint8_t i;
    for (i = 0; i < 16; ++i)
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return s[16] == 0;
}

static uint8_t uuid(const char *s)
{
    uint8_t i;
    for (i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (s[i] != '-') return 0;
        } else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    }
    return s[36] == 0;
}

static uint8_t ip(char *s)
{
    uint8_t i, digits;
    uint16_t n;
    for (i = 0; i < 4; ++i) {
        n = digits = 0;
        while (*s >= '0' && *s <= '9') {
            if (++digits > 3) return 0;
            n = (uint16_t)(n * 10u + (uint8_t)(*s++ - '0'));
        }
        if (!digits || n > 255 || (i < 3 ? *s++ != '.' : *s != 0)) return 0;
        reply.address.ip4be[i] = (uint8_t)n;
    }
    return 1;
}

static uint8_t address(void)
{
    char key[16], value[16];
    uint8_t fields = 0, bit;
    uint16_t port;
    if (!take('{') || take('}')) return 0;
    do {
        if (string(key, sizeof key) < 0 || !take(':')) return 0;
        bit = !strcmp(key, "ip") ? 1 : !strcmp(key, "port") ? 2 : 0;
        if (bit && (fields & bit)) return 0;
        fields |= bit;
        if (bit == 1) {
            port = (uint16_t)string(value, sizeof value);
            if (port >= sizeof value || !ip(value)) return 0;
        } else if (bit == 2) {
            ws();
            port = 0;
            if (pos == end || *pos < '1' || *pos > '9') return 0;
            do {
                if (port > 6553u || (port == 6553u && *pos > '5')) return 0;
                port = (uint16_t)(port * 10u + (uint8_t)(*pos++ - '0'));
            } while (pos < end && *pos >= '0' && *pos <= '9');
            reply.address.port = port;
        } else if (!skip(0)) return 0;
        if (take('}')) return fields == 3;
    } while (take(','));
    return 0;
}

static uint8_t peer(MatchPeer *out, uint8_t pair)
{
    char key[20];
    uint8_t fields = 0, bit;
    int16_t device_len = 0, name_len = 0;
    memset(out, 0, sizeof *out);
    if (!take('{') || take('}')) return 0;
    do {
        if (string(key, sizeof key) < 0 || !take(':')) return 0;
        bit = !strcmp(key, "device") ? 1 : !strcmp(key, "name") ? 2 :
              !strcmp(key, "requires_code") ? 4 : pair && !strcmp(key, "address") ? 8 : 0;
        if (bit && (fields & bit)) return 0;
        fields |= bit;
        if (bit == 1) {
            device_len = string(out->device, sizeof out->device);
            if (device_len == -1) return 0;
        } else if (bit == 2) {
            name_len = string(out->name, sizeof out->name);
            if (name_len == -1) return 0;
        } else if (bit == 4) {
            if (literal("true")) out->requires_code = 1;
            else if (!literal("false")) return 0;
        } else if (bit == 8) {
            if (!address()) return 0;
        } else if (!skip(0)) return 0;
        if (take('}')) {
            if (!(fields & 1) || (pair && !(fields & 8))) return 0;
            if (device_len != 16 || !id(out->device) || name_len < 0 || name_len > 23) {
                out->device[0] = 0;
                return !pair;
            }
            if (!out->name[0]) strcpy(out->name, out->device);
            return 1;
        }
    } while (take(','));
    return 0;
}

static uint8_t peers(void)
{
    MatchPeer item;
    if (!take('[')) return 0;
    if (take(']')) return 1;
    do {
        if (!peer(&item, 0)) return 0;
        if (item.device[0] && reply.count < MATCH_API_PEERS_MAX)
            reply.peers[reply.count++] = item;
        if (take(']')) return 1;
    } while (take(','));
    return 0;
}

static uint8_t json(void)
{
    char key[16];
    MatchPeer item;
    uint8_t fields = 0, bit;
    int16_t n;
    pos = body;
    end = body + used;
    if (!take('{')) return 0;
    if (!take('}')) do {
        if (string(key, sizeof key) < 0 || !take(':')) return 0;
        bit = !strcmp(key, "peers") ? 1 : !strcmp(key, "connection") ? 2 :
              !strcmp(key, "initiator") ? 4 : !strcmp(key, "peer") ? 8 :
              !strcmp(key, "error") ? 16 : 0;
        if (bit && (fields & bit)) return 0;
        fields |= bit;
        if (bit == 1) { if (!peers()) return 0; }
        else if (bit == 2) {
            if (string(reply.connection, sizeof reply.connection) != 36 || !uuid(reply.connection)) return 0;
        } else if (bit == 4) {
            if (string(reply.initiator, sizeof reply.initiator) != 16 || !id(reply.initiator)) return 0;
        } else if (bit == 8) {
            if (!peer(&item, 1)) return 0;
            strcpy(reply.device, item.device);
            strcpy(reply.name, item.name);
        } else if (bit == 16) {
            n = string(reply.error, sizeof reply.error);
            if (n <= 0 || n >= (int16_t)sizeof reply.error) return 0;
        } else if (!skip(0)) return 0;
        if (take('}')) break;
        if (!take(',')) return 0;
    } while (1);
    ws();
    if (pos != end) return 0;
    if (fields == 1) reply.type = MATCH_REPLY_PEERS;
    else if (fields == 14) reply.type = MATCH_REPLY_PAIR;
    else if (fields == 16) reply.type = MATCH_REPLY_ERROR;
    else if (fields == 0) reply.type = MATCH_REPLY_EMPTY;
    else return 0;
    return 1;
}

static int8_t finish(void)
{
    if (reply.status < 200 || reply.status >= 300) {
        if (!used || !json()) reply.error[0] = 0;
        if (!reply.error[0]) strcpy(reply.error, "MATCH HTTP error");
        reply.type = MATCH_REPLY_ERROR;
    } else if (used ? !json() : reply.status != 204) return fail("Invalid MATCH JSON");
    else if (!used) reply.type = MATCH_REPLY_EMPTY;
    if (close_after_reply) match_api_close();
    state = READY;
    return 1;
}

static uint8_t lower(uint8_t c)
{
    return c >= 'A' && c <= 'Z' ? (uint8_t)(c + 32) : c;
}

static uint8_t equal(const char *a, const char *b)
{
    while (*a && lower((uint8_t)*a) == (uint8_t)*b) { ++a; ++b; }
    return !*a && !*b;
}

static uint8_t decimal(const char *s, uint16_t *out)
{
    uint16_t n = 0;
    if (!*s) return 0;
    while (*s >= '0' && *s <= '9') {
        if (n > 153u || (n == 153u && *s > '6')) return 0;
        n = (uint16_t)(n * 10u + (uint8_t)(*s++ - '0'));
    }
    if (*s) return 0;
    *out = n;
    return 1;
}

static uint8_t header(void)
{
    char *value, *tail;
    if (!have_status) {
        if (line_used < 12 || (memcmp(line, "HTTP/1.1 ", 9) && memcmp(line, "HTTP/1.0 ", 9)) ||
            line[9] < '2' || line[9] > '5' || line[10] < '0' || line[10] > '9' ||
            line[11] < '0' || line[11] > '9' || (line[12] && line[12] != ' ')) return 0;
        reply.status = (uint16_t)((line[9] - '0') * 100u + (line[10] - '0') * 10u + line[11] - '0');
        if (line[7] == '0') close_after_reply = 1;
        have_status = 1;
        return 1;
    }
    if (!line_used) {
        if (have_length && chunked) return 0;
        if (reply.status == 204) {
            if (chunked || (have_length && remaining)) return 0;
            state = FIXED;
            remaining = 0;
        } else state = chunked ? CHUNK_SIZE : have_length ? FIXED : UNTIL_CLOSE;
        if (state == UNTIL_CLOSE) close_after_reply = 1;
        return 1;
    }
    value = strchr(line, ':');
    if (!value || value == line || *line == ' ' || *line == '\t') return 0;
    *value++ = 0;
    while (*value == ' ' || *value == '\t') ++value;
    tail = value + strlen(value);
    while (tail > value && (tail[-1] == ' ' || tail[-1] == '\t')) *--tail = 0;
    if (equal(line, "content-length")) {
        if (have_length || !decimal(value, &remaining)) return 0;
        have_length = 1;
    } else if (equal(line, "transfer-encoding")) {
        if (chunked || !equal(value, "chunked")) return 0;
        chunked = 1;
    } else if (equal(line, "connection") && !equal(value, "keep-alive")) {
        close_after_reply = 1;
    }
    return 1;
}

static uint8_t line_byte(uint8_t c)
{
    uint16_t n;
    uint8_t i;
    int8_t h;
    if (c == '\n') {
        if (!cr) return 0;
        cr = 0;
        line[line_used] = 0;
        if (state == HEADERS) {
            if (!header()) return 0;
        } else if (state == TRAILERS) {
            if (!line_used) state = READY;
            else if (!strchr(line, ':')) return 0;
        } else {
            n = 0;
            if (!line_used) return 0;
            for (i = 0; i < line_used && line[i] != ';'; ++i) {
                if ((h = hex((uint8_t)line[i])) < 0 || n > 96u) return 0;
                n = (uint16_t)(n * 16u + (uint8_t)h);
                if (n > MATCH_API_BODY_MAX - used) return 0;
            }
            if (!i) return 0;
            remaining = n;
            state = n ? CHUNK_DATA : TRAILERS;
        }
        line_used = 0;
        return 1;
    }
    if (cr) return 0;
    if (c == '\r') { cr = 1; return 1; }
    if (c < 32 && c != '\t') return 0;
    if (c > 126 || line_used == sizeof line - 1u) return 0;
    line[line_used++] = (char)c;
    return 1;
}

static uint8_t byte(uint8_t c)
{
    if (state == HEADERS || state == CHUNK_SIZE || state == TRAILERS) {
        if (++header_bytes > 8192u) return 0;
        return line_byte(c);
    }
    if (state == CHUNK_CR) { if (c != '\r') return 0; state = CHUNK_LF; return 1; }
    if (state == CHUNK_LF) { if (c != '\n') return 0; state = CHUNK_SIZE; return 1; }
    return 0;
}

static char *append_str(char *dst, const char *src)
{
    while ((*dst = *src++)) ++dst;
    return dst;
}

static char *digits(char *s, uint16_t n)
{
    if (n >= 10) s = digits(s, (uint16_t)(n / 10u));
    *s++ = (char)('0' + n % 10u);
    *s = 0;
    return s;
}

int8_t match_api_start(const char *text, const char *instance, uint16_t request)
{
    uint16_t n, hdr_len;
    int16_t flags;
    const char *s;
    char *p;
    if (state != READY) match_api_close();
    else if (stream_open) {
        flags = spxn_poll();
        if (flags < 0 || (flags & (SPXN_POLLHUP | SPXN_POLLNVAL | SPXN_POLLIN))) match_api_close();
    }
    memset(&reply, 0, sizeof reply);
    used = line_used = remaining = header_bytes = polls = 0;
    cr = have_length = chunked = have_status = close_after_reply = 0;
    if (!text || !instance || !instance[0]) return fail("Invalid MATCH request");
    for (s = instance, n = 0; *s; ++s)
        if (++n > 64 || !((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') ||
                          (*s >= '0' && *s <= '9') || *s == '-' || *s == '_'))
            return fail("Invalid MATCH instance");
    for (s = text, n = 0; *s; ++s) if (++n > MATCH_API_BODY_MAX) return fail("MATCH request too large");
    state = HEADERS;
    if (!stream_open) {
        if (spxtls_connect("match.spectranext.net") != SPXN_OK) return fail("MATCH TLS failed");
        stream_open = 1;
    }
    p = append_str(body, "POST /match HTTP/1.1\r\nHost: match.spectranext.net\r\n"
                         "Content-Type: application/json\r\nConnection: keep-alive\r\nX-Match-Instance: ");
    p = append_str(p, instance);
    p = append_str(p, "\r\nX-Match-Request: ");
    p = digits(p, request);
    p = append_str(p, "\r\nContent-Length: ");
    p = digits(p, n);
    p = append_str(p, "\r\n\r\n");
    hdr_len = (uint16_t)(p - body);
    if (hdr_len + n <= sizeof body) {
        memcpy(p, text, n);
        if (spxn_send_all(body, (uint16_t)(hdr_len + n), 50) != SPXN_OK) return fail("MATCH send failed");
    } else if (spxn_send_all(body, hdr_len, 50) != SPXN_OK ||
               spxn_send_all(text, n, 50) != SPXN_OK) return fail("MATCH send failed");
    return 0;
}

int8_t match_api_poll(void)
{
    int16_t flags, count;
    uint8_t i;
    if (state == READY) return 1;
    if (state == CLOSED || state == FAILED) return -1;
    if (++polls > 1500u) return fail("MATCH response timeout");
    flags = spxn_poll();
    if (flags < 0 || (flags & SPXN_POLLNVAL)) return fail("MATCH poll failed");
    if (flags & SPXN_POLLHUP) close_after_reply = 1;
    if (flags & SPXN_POLLIN) {
        count = spxn_recv(rx, sizeof rx);
        if (count < 0 || count > (int16_t)sizeof rx) return fail("MATCH receive failed");
        if (count) polls = 0;
        for (i = 0; i < count; ) {
            if (state == FIXED || state == CHUNK_DATA || state == UNTIL_CLOSE) {
                uint16_t span = (uint16_t)count - i;
                if (state != UNTIL_CLOSE && span > remaining) span = remaining;
                if (span > MATCH_API_BODY_MAX - used) return fail("Invalid MATCH HTTP");
                memcpy(body + used, rx + i, span);
                used += span;
                i = (uint8_t)(i + span);
                if (state != UNTIL_CLOSE && !(remaining -= span))
                    state = state == FIXED ? READY : CHUNK_CR;
            } else if (!byte(rx[i++])) return fail("Invalid MATCH HTTP");
            if (state == READY || (state == FIXED && !remaining)) {
                if (i != (uint8_t)count) return fail("MATCH trailing bytes");
                return finish();
            }
        }
        if (count) return 0; /* Drain POLLIN before observing a simultaneous HUP. */
    }
    if (flags & SPXN_POLLHUP) return state == UNTIL_CLOSE ? finish() : fail("Truncated MATCH HTTP");
    return 0;
}

const MatchReply *match_api_reply(void) { return &reply; }
