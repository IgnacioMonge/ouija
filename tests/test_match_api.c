/* Production HTTPS/JSON parser against scripted, fragmented driver I/O. */
#include "match_api.h"
#include "codec.h"
#include "spxtls.h"
#include "spxn_stream.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char incoming[66200], sent[4096];
static unsigned offset, length, fragment, closes, connects, sent_used;
static unsigned poll_calls, recv_calls, send_calls;
static int fail_send, fail_connect, bad_poll, hangup;
static int after_read_poll = -1;
static unsigned fail_recv, zero_recv;

int16_t spxtls_connect(const char *host)
{
    assert(!strcmp(host, "match.spectranext.net"));
    ++connects;
    return fail_connect ? -1 : SPXN_OK;
}
int16_t spxn_send_all(const void *data, uint16_t n, uint16_t budget)
{
    assert(budget == 50 && n + sent_used < sizeof sent);
    ++send_calls;
    memcpy(sent + sent_used, data, n);
    sent_used += n;
    sent[sent_used] = 0;
    return fail_send ? -1 : SPXN_OK;
}
int16_t spxn_poll(void)
{
    ++poll_calls;
    if (bad_poll) return SPXN_POLLNVAL;
    if (after_read_poll >= 0 && recv_calls) return (int16_t)after_read_poll;
    return (offset < length ? SPXN_POLLIN : 0) | (hangup ? SPXN_POLLHUP : 0);
}
int16_t spxn_recv(void *data, uint16_t maximum)
{
    unsigned n = length - offset;
    ++recv_calls;
    assert(maximum == 64);
    if (recv_calls == fail_recv) return -1;
    if (recv_calls == zero_recv) return 0;
    if (n > fragment) n = fragment;
    if (n > maximum) n = maximum;
    memcpy(data, incoming + offset, n);
    offset += n;
    return (int16_t)n;
}
void spxn_close(void) { ++closes; }

/* Streamed lobby elements, in delivery order. */
static char got_device[80][17], got_name[80][24];
static unsigned got;

static void reset(void)
{
    got = 0;
    match_api_close();
    offset = length = sent_used = closes = connects = 0;
    poll_calls = recv_calls = send_calls = fail_recv = zero_recv = 0;
    after_read_poll = -1;
    fail_send = fail_connect = bad_poll = 0;
    fragment = 17;
    hangup = 1;
    assert(match_api_start("{}", "12345678-abcd-4567-8910-123456789abc", 42) == 0);
}

static int run(void)
{
    int r;
    unsigned limit = 20000;
    do {
        unsigned reads = recv_calls, polls = poll_calls;
        r = match_api_poll();
        assert(recv_calls - reads <= 2 && poll_calls - polls <= 2);
        if (r == MATCH_API_PEER) {
            assert(got < 80);
            strcpy(got_device[got], match_api_reply()->device);
            strcpy(got_name[got++], match_api_reply()->name);
            assert(match_api_reply()->count == (got < 255 ? got : 255));
            r = 0;
        }
    } while (!r && --limit);
    assert(limit);
    return r;
}

static int response(unsigned status, const char *json, unsigned split)
{
    reset();
    fragment = split;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 %u OK\r\nContent-Length: %u\r\n\r\n%s",
                               status, (unsigned)strlen(json), json);
    return run();
}

static void invalid(const char *json)
{
    assert(response(200, json, 1) == -1);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR && !match_api_reply()->count);
}

static void bounded_reads(void)
{
    unsigned mode, i;
    /* A large valid body remains pending after at most two reads of <=64 bytes. */
    for (mode = 1; mode <= 64; mode *= 2) {
        reset(); hangup = 0; fragment = mode;
        length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 256\r\n\r\n{}");
        memset(incoming + length, ' ', 254); length += 254;
        assert(match_api_poll() == 0 && recv_calls == 2 && offset == 2 * mode && poll_calls == 2);
        assert(run() == 1);
    }
    for (mode = 0; mode < 4; ++mode) {
        reset(); hangup = 0; fragment = 1;
        strcpy(incoming, "HTTP/1.1"); length = 8;
        if (mode == 0) after_read_poll = 0;
        if (mode == 1) after_read_poll = SPXN_POLLHUP;
        if (mode == 2) after_read_poll = SPXN_POLLNVAL;
        if (mode == 3) fail_recv = 2;
        assert(match_api_poll() == (mode ? -1 : 0));
        assert(recv_calls == (mode == 3 ? 2u : 1u) && poll_calls == 2);
    }
    reset(); hangup = 0; zero_recv = 1;
    strcpy(incoming, "HTTP/1.1"); length = 8;
    assert(match_api_poll() == 0 && recv_calls == 1 && poll_calls == 1);

    /* A completed response leaves late bytes queued until the next request reconnects. */
    reset(); hangup = 0; fragment = 64;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 204 OK\r\n\r\n");
    assert(match_api_poll() == 1 && recv_calls == 1 && poll_calls == 1 && !closes);
    incoming[length++] = 'x';
    assert(match_api_poll() == 1 && recv_calls == 1 && poll_calls == 1);
    assert(match_api_start("{}", "next", 43) == 0);
    assert(closes == 1 && connects == 2 && poll_calls == 2 && recv_calls == 1);

    /* The second poll may complete an unframed body by HUP. */
    reset(); hangup = 0; fragment = 64;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\n\r\n{}");
    after_read_poll = SPXN_POLLHUP;
    assert(match_api_poll() == 1 && recv_calls == 1 && poll_calls == 2 && closes == 1);

    /* A-07: POLLIN | POLLHUP with spxn_recv() == 0 handles HUP in the same poll (no 1500-tick stall). */
    reset(); hangup = 0; fragment = 64;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\n\r\n{}");
    after_read_poll = SPXN_POLLIN | SPXN_POLLHUP;
    zero_recv = 2;
    assert(match_api_poll() == 1 && recv_calls == 2 && poll_calls == 2 && closes == 1);

    reset(); hangup = 0; fragment = 64;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n{}");
    after_read_poll = SPXN_POLLIN | SPXN_POLLHUP;
    zero_recv = 2;
    assert(match_api_poll() == -1 && recv_calls == 2 && poll_calls == 2);

    reset(); hangup = 1; fragment = 64;
    strcpy(incoming, "HTTP/1.1"); length = 8;
    zero_recv = 1;
    assert(match_api_poll() == -1 && recv_calls == 1 && poll_calls == 1);

    /* One idle tick per call, even when the previous call made two reads. */
    reset(); hangup = 0; fragment = 1;
    strcpy(incoming, "HT"); length = 2;
    assert(match_api_poll() == 0 && recv_calls == 2);
    for (i = 0; i < 1500; ++i) assert(match_api_poll() == 0);
    assert(match_api_poll() == -1 && recv_calls == 2);
}

static void request_scratch(void)
{
    char expected[MATCH_API_REQUEST_BYTES], identity[65], *scratch;
    reset();
    scratch = match_api_request_buffer();
    memset(expected, 'x', sizeof expected - 1); expected[sizeof expected - 1] = 0;
    strcpy(scratch, expected);
    memset(identity, 'a', 64); identity[64] = 0;
    sent_used = send_calls = 0;
    assert(match_api_start(scratch, identity, 65535) == 0 && send_calls == 1);
    assert(strstr(sent, "Content-Length: 191\r\n\r\n"));
    assert(!strcmp(strstr(sent, "\r\n\r\n") + 4, expected));
    assert(response(200, "{\"peers\":[{\"device\":\"0123456789abcdef\",\"name\":\"Ada\"}]}", 64) == 1);
    assert(!strcmp(got_name[0], "Ada"));
    /* Beginning another request explicitly ends the borrowed-view lifetime. */
    strcpy(match_api_request_buffer(), "{}");
    sent_used = send_calls = 0;
    assert(match_api_start(match_api_request_buffer(), "safe", 1) == 0 && send_calls == 1);
    assert(!strcmp(strstr(sent, "\r\n\r\n") + 4, "{}"));
}

static void streamed_names(void)
{
    enum { ROWS = 16 }; /* Fixture size; the streaming parser has no retained-row limit. */
    char json[2048], device[17];
    const MatchReply *r;
    unsigned mode, i, n;
    static const char decoded[] = "A\"B\\C /";
    for (mode = 0; mode < 2; ++mode) {
        n = (unsigned)sprintf(json, "{\"peers\":[");
        for (i = 0; i < ROWS; ++i) {
            if (i) json[n++] = ',';
            if (!mode || i % 4 == 3)
                n += (unsigned)sprintf(json + n, "{\"device\":\"%016x\"}", i);
            else if (i % 4 == 0)
                n += (unsigned)sprintf(json + n, "{\"name\":\"\",\"device\":\"%016x\"}", i);
            else if (i % 4 == 1)
                n += (unsigned)sprintf(json + n, "{\"name\":\"12345678901234567890123\",\"device\":\"%016x\"}", i);
            else
                n += (unsigned)sprintf(json + n, "{\"name\":\"A\\\"B\\\\C\\u0020\\/\","
                    "\"unknown\":{\"device\":[true,{\"name\":null}]},\"device\":\"%016x\"}", i);
        }
        strcpy(json + n, "]}");
        assert(strlen(json) > MATCH_API_WINDOW && strlen(json) < sizeof json);
        assert(response(200, json, mode ? 1 : 64) == 1);
        r = match_api_reply();
        assert(r->type == MATCH_REPLY_PEERS && r->count == ROWS && got == ROWS);
        assert(match_api_poll() == 1);
        match_api_close(); /* The collector copied each borrowed row before the next poll. */
        for (i = 0; i < ROWS; ++i) {
            sprintf(device, "%016x", i);
            assert(!strcmp(got_device[i], device));
            assert(!strcmp(got_name[i], !mode || i % 4 == 0 || i % 4 == 3 ? device :
                           i % 4 == 1 ? "12345678901234567890123" : decoded));
        }
        strcpy(json + n, "]}false");
        invalid(json); /* Delivered rows must not hide invalid trailing input. */
        assert(got == ROWS);
        strcpy(json + n, ",{\"device\":\"ffffffffffffffff\",\"unknown\":[1,]}]}");
        invalid(json); /* The next row still validates after earlier rows were delivered. */
        assert(got == ROWS);
    }
}

/* An unframed lobby ends at HUP, not when its byte count wraps at 64 KiB. */
static void unframed_past_64k(void)
{
    unsigned rows = 0, seen_rows = 0, limit = 200000;
    int r;
    reset(); fragment = 64;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\n\r\n{\"peers\":[");
    while (length < 66000u) {
        length += (unsigned)sprintf(incoming + length, "%s{\"device\":\"%016x\"}", rows ? "," : "", rows);
        ++rows;
    }
    length += (unsigned)sprintf(incoming + length, "]}");
    assert(length < sizeof incoming);
    while ((r = match_api_poll()) == MATCH_API_PEER || !r) {
        if (r) ++seen_rows;
        assert(--limit);
    }
    assert(r == 1 && offset == length && seen_rows == rows);
    assert(match_api_reply()->type == MATCH_REPLY_PEERS && match_api_reply()->count == 255);
}

static int receive_http(const char *http)
{
    offset = 0;
    length = (unsigned)strlen(http);
    strcpy(incoming, http);
    return run();
}

static void persistent(void)
{
    unsigned i;
    static const char fixed[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}";
    static const char *closing[] = {
        "HTTP/1.0 200 OK\r\nContent-Length: 2\r\n\r\n{}",
        "HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: 2\r\n\r\n{}",
        "HTTP/1.1 200 OK\r\nConnection: Keep-Alive, CLOSE\r\nContent-Length: 2\r\n\r\n{}",
        "HTTP/1.1 200 OK\r\nConnection: close\r\nConnection: keep-alive\r\nContent-Length: 2\r\n\r\n{}"
    };
    reset(); hangup = 0; fragment = 1;
    assert(receive_http(fixed) == 1 && connects == 1 && closes == 0);
    assert(match_api_start("{}", "safe", 43) == 0 && connects == 1);
    assert(receive_http("HTTP/1.1 200 OK\r\nConnection: Keep-Alive\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\n\r\n") == 1);
    assert(closes == 0 && strstr(sent, "X-Match-Request: 43\r\n"));
    assert(match_api_start("{}", "safe", 44) == 0 && connects == 1);
    assert(receive_http("HTTP/1.1 204 OK\r\n\r\n") == 1 && closes == 0);
    match_api_close();
    assert(closes == 1 && match_api_poll() == -1);
    match_api_close();
    assert(closes == 1);

    for (i = 0; i < sizeof closing / sizeof closing[0]; ++i) {
        reset(); hangup = 0;
        assert(receive_http(closing[i]) == 1 && closes == 1);
        assert(match_api_start("{}", "safe", 43) == 0 && connects == 2);
    }
    for (i = 0; i < 3; ++i) {
        reset(); hangup = 0;
        assert(receive_http(fixed) == 1 && closes == 0);
        if (i == 0) hangup = 1;
        if (i == 1) bad_poll = 1;
        if (i == 2) ++length; /* Unsolicited bytes cannot become the next reply. */
        assert(match_api_start("{}", "safe", 43) == 0 && connects == 2 && closes == 1);
    }
    reset(); /* HUP together with the last response bytes forbids reuse. */
    assert(receive_http(fixed) == 1 && closes == 1);
    hangup = 0;
    assert(match_api_start("{}", "safe", 43) == 0 && connects == 2);

    reset(); hangup = 0;
    assert(receive_http(fixed) == 1);
    fail_send = 1;
    assert(match_api_start("{}", "safe", 43) == -1 && connects == 1 && closes == 1);
    fail_send = 0; sent_used = 0;
    assert(match_api_start("{}", "safe", 43) == 0 && connects == 2);
    assert(strstr(sent, "X-Match-Instance: safe\r\nX-Match-Request: 43\r\nContent-Length: 2\r\n\r\n{}"));
    match_api_close(); /* Cancellation also closes an incomplete response. */
    assert(closes == 2);
}

/* Malformed framing and keys fail whole; what the walk ignores may be any JSON. */
static void strictness(void)
{
    static const char any_initiator[] =
        "{\"connection\":\"12345678-abcd-4567-8910-123456789abc\",\"initiator\":[1,{\"a\":null}],"
        "\"peer\":{\"device\":\"fedcba9876543210\",\"address\":{\"ip\":\"192.0.2.42\",\"port\":1}}}";
    reset(); assert(receive_http("HTTP/1.1 204 OK\r\nContent-Length: 2\r\n\r\n") == -1);
    reset(); assert(receive_http("HTTP/1.1 204 OK\r\nTransfer-Encoding: chunked\r\n\r\n") == -1);
    reset(); assert(receive_http("HTTP/1.1 204 OK\r\nContent-Length: 0\r\n\r\n") == 1);
    reset(); assert(receive_http("HTTP/1.1 200 OK\r\n: x\r\nContent-Length: 2\r\n\r\n{}") == -1);
    reset(); assert(receive_http("HTTP/1.1 200 OK\r\n Content-Length: 2\r\n\r\n{}") == -1);
    reset(); assert(receive_http("HTTP/1.1 200 OK\r\n\tContent-Length: 2\r\n\r\n{}") == -1);
    reset(); assert(receive_http("HTTP/1.1 200 OK\r\nContent-Length: 02\r\n\r\n{}") == 1);
    invalid("{\"peers\":[{}]}");
    invalid("{\"peers\":[{\"name\":\"no device\"}]}");
    invalid("{\"caf\\u00e9\":1}");
    invalid("{\"peers\":[],\"a\\nb\":1}");
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\",\"\\u00e9\":1}]}");
    assert(response(200, "{\"unknown\":{\"caf\\u00e9\":1}}", 1) == 1); /* below the known keys: skipped */
    assert(response(200, "{\"unknown\":[[[[[[[0]]]]]]]}", 1) == 1);
    invalid("{\"unknown\":[[[[[[[[0]]]]]]]]}");
    assert(response(200, any_initiator, 1) == 1 && match_api_reply()->type == MATCH_REPLY_PAIR);
}

/* The public lobby is one body with every peer (2026-11-30: 47 peers in 3,160 B). It streams
   through the window, whatever its size, framing or fragmentation. */
static unsigned lobby_json(char *json, unsigned peers, unsigned name_len)
{
    unsigned i, n = (unsigned)sprintf(json, "{\"peers\":[");
    char name[24];
    for (i = 0; i < peers; ++i) {
        memset(name, 'X', sizeof name);
        sprintf(name, "0|P%02u", i);
        name[strlen(name)] = 'X';
        name[name_len] = 0;
        n += (unsigned)sprintf(json + n, "%s{\"device\":\"%016x\",\"name\":\"%s\",\"requires_code\":false}",
                               i ? "," : "", i + 0x1000u, name);
    }
    return n + (unsigned)sprintf(json + n, "]}");
}

static void lobby(void)
{
    static char json[8192];
    static const unsigned splits[] = {1, 7, 64};
    unsigned i, j, n;
    n = lobby_json(json, 47, 5);
    assert(n > 3000 && n > MATCH_API_WINDOW * 7);
    assert(response(503, json, 64) == 1 && !got && !match_api_reply()->count && match_api_reply()->type == MATCH_REPLY_ERROR);
    for (i = 0; i < 3; ++i) {
        assert(response(200, json, splits[i]) == 1);
        assert(match_api_reply()->type == MATCH_REPLY_PEERS && got == 47 && match_api_reply()->count == 47);
        for (j = 0; j < 47; ++j) assert(strtoul(got_device[j], 0, 16) == (unsigned long)j + 0x1000u);
        assert(!strcmp(got_name[46], "0|P46"));
    }
    n = lobby_json(json, 80, 23); /* longest accepted names: 85 B a peer */
    reset(); fragment = 13;
    length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n");
    for (i = 0; i < n; i += 1000) { /* chunks larger than the window */
        j = n - i < 1000 ? n - i : 1000;
        length += (unsigned)sprintf(incoming + length, "%x\r\n%.*s\r\n", j, (int)j, json + i);
    }
    length += (unsigned)sprintf(incoming + length, "0\r\n\r\n");
    assert(length < sizeof incoming);
    assert(run() == 1 && got == 80 && !strcmp(got_name[79], "0|P79XXXXXXXXXXXXXXXXXX"));
    /* Unusable rows are skipped, not delivered, as before. */
    assert(response(200, "{\"peers\":[{\"device\":\"bad\",\"name\":\"x\"},{\"device\":\"0123456789abcdef\"}]}", 2) == 1);
    assert(got == 1 && !strcmp(got_name[0], "0123456789abcdef"));
    /* Whitespace around the prefix still streams. */
    assert(response(200, " { \"peers\" : [ {\"device\":\"0123456789abcdef\",\"name\":\"Ada\"} , {\"device\":\"fedcba9876543210\"} ] } ", 1) == 1);
    assert(got == 2);
    /* A lobby that is not the first key cannot stream and fails rather than lose its rows. */
    invalid("{\"note\":1,\"peers\":[{\"device\":\"0123456789abcdef\"}]}");
    assert(response(200, "{\"note\":1,\"peers\":[]}", 1) == 1 && got == 0);
    /* An element larger than the window fails the reply; the rows before it were delivered. */
    n = (unsigned)sprintf(json, "{\"peers\":[{\"device\":\"0123456789abcdef\"},{\"device\":\"fedcba9876543210\",\"pad\":\"");
    memset(json + n, 'p', MATCH_API_WINDOW); n += MATCH_API_WINDOW;
    strcpy(json + n, "\"}]}");
    assert(response(200, json, 64) == -1 && got == 1);
    /* The element closes at the window boundary: its temporary NUL shares rx[0]. */
    n = (unsigned)sprintf(json, "{\"peers\":[{\"device\":\"0123456789abcdef\",\"pad\":\"");
    memset(json + n, 'p', MATCH_API_WINDOW - n - 2u);
    strcpy(json + MATCH_API_WINDOW - 2u, "\"}]}");
    for (i = 0; i < 3; ++i)
        assert(response(200, json, splits[i]) == 1 && got == 1 && !strcmp(got_device[0], "0123456789abcdef"));
    /* Malformed after valid rows: the reply fails, the delivered rows stand. */
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\"},]}");
    invalid("{\"peers\":[,{\"device\":\"0123456789abcdef\"}]}");
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\"}{\"device\":\"fedcba9876543210\"}]}");
    /* Strings may hold brackets and braces. */
    assert(response(200, "{\"peers\":[{\"device\":\"0123456789abcdef\",\"name\":\"a}]\\\"{[\"}]}", 1) == 1);
    assert(got == 1 && !strcmp(got_name[0], "a}]\"{["));
}

static void codec_tests(void)
{
    static const uint16_t values[] = {0, 1, 9, 10, 99, 100, 999, 1000, 9999, 10000, 65535};
    static const char lower[] = "0123456789abcdef", upper[] = "0123456789ABCDEF";
    static const uint8_t invalid_hex[] = {0, '/', ':', '@', 'G', '`', 'g', 127, 255};
    char actual[8], expected[6];
    unsigned i, j;
    for (i = 0; i < 16; ++i) {
        assert(hex_value((uint8_t)lower[i]) == i);
        assert(hex_value((uint8_t)upper[i]) == i);
    }
    for (i = 0; i < sizeof invalid_hex; ++i) assert(hex_value(invalid_hex[i]) == 255);
    for (i = 0; i < 256; ++i) /* every byte: the case fold must not admit anything else */
        assert(hex_value((uint8_t)i) == (i >= '0' && i <= '9' ? i - '0' : i >= 'a' && i <= 'f' ? i - 'a' + 10 :
                                          i >= 'A' && i <= 'F' ? i - 'A' + 10 : 255u));
    for (i = 0; i <= 65535u; ++i) {
        sprintf(expected, "%u", i);
        assert(decimal_digits(actual, (uint16_t)i) == actual + strlen(expected) && !strcmp(actual, expected));
    }
    for (i = 0; i < sizeof values / sizeof values[0]; ++i) {
        memset(actual, '#', sizeof actual);
        sprintf(expected, "%u", (unsigned)values[i]);
        assert(decimal_digits(actual + 1, values[i]) == actual + 1 + strlen(expected));
        assert(!strcmp(actual + 1, expected) && actual[0] == '#');
        for (j = (unsigned)strlen(expected) + 2; j < sizeof actual; ++j) assert(actual[j] == '#');
    }
}

int main(void)
{
    const MatchReply *r;
    char json[4096], packet[4096];
    unsigned i, n;
    static const char pair[] =
        "{\"connection\":\"12345678-abcd-4567-8910-123456789abc\","
        "\"initiator\":\"0123456789abcdef\",\"peer\":{\"device\":\"fedcba9876543210\","
        "\"name\":\"Ada\\u0020Lab\",\"address\":{\"ip\":\"192.0.2.42\",\"port\":65535}}}";
    codec_tests();
    bounded_reads();
    request_scratch();
    streamed_names();
    unframed_past_64k();
    for (i = 1; i <= 64; ++i) {
        assert(response(200, pair, i) == 1);
        r = match_api_reply();
        assert(r->status == 200 && r->type == MATCH_REPLY_PAIR && !strcmp(r->name, "Ada Lab"));
        assert(!strcmp(r->device, "fedcba9876543210") && r->u.pair.address.port == 65535);
        assert(r->u.pair.address.ip4be[0] == 192 && r->u.pair.address.ip4be[3] == 42 && !r->u.pair.address.local_port);
        assert(closes == 1 && match_api_poll() == 1);
    }
    assert(strstr(sent, "POST /match HTTP/1.1\r\nHost: match.spectranext.net\r\n"));
    assert(strstr(sent, "\r\nConnection: keep-alive\r\n") && !strstr(sent, "Connection: close"));
    assert(strstr(sent, "X-Match-Instance: 12345678-abcd-4567-8910-123456789abc\r\n"));
    assert(strstr(sent, "X-Match-Request: 42\r\nContent-Length: 2\r\n\r\n{}"));

    assert(response(200, "{\"peers\":[{\"device\":\"bad-compatible-device\",\"name\":\"ignored\"},"
                              "{\"device\":\"0123456789ABCDEF\",\"name\":\"upper\"},"
                              "{\"device\":\"gggggggggggggggg\",\"name\":\"nonhex\"},"
                              "{\"device\":\"0123456789abcdef\",\"name\":\"A\\\"B\\\\C\",\"requires_code\":true}],"
                              "\"unknown\":{\"array\":[null,true,false,-2.5e+3,{\"ok\":0}]}}", 1) == 1);
    r = match_api_reply();
    assert(r->type == MATCH_REPLY_PEERS && r->count == 1);
    assert(got == 1 && !strcmp(got_name[0], "A\"B\\C"));

    n = (unsigned)sprintf(json, "{\"peers\":[");
    for (i = 0; i < 18; ++i)
        n += (unsigned)sprintf(json + n, "%s{\"device\":\"0123456789abcd%02x\",\"name\":\"P%u\"}", i ? "," : "", i, i);
    strcpy(json + n, "]}");
    assert(response(200, json, 3) == 1 && match_api_reply()->count == 18 && got == 18);
    assert(!strcmp(got_device[15], "0123456789abcd0f") && !strcmp(got_name[15], "P15"));
    strcpy(json + strlen(json) - 2, ",false]}");
    invalid(json); /* An invalid element still fails after all 18 rows were delivered. */
    assert(got == 18);

    assert(response(409, "{\"error\":\"request_out_of_order\"}", 2) == 1);
    assert(match_api_reply()->status == 409 && match_api_reply()->type == MATCH_REPLY_ERROR);
    assert(response(409, "", 1) == 1 && match_api_reply()->status == 409);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR);
    assert(response(503, "{\"peers\":[{\"device\":\"0123456789abcdef\",\"name\":\"Untrusted\"}]}", 64) == 1);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR && !got); /* HTTP errors expose no provisional contacts. */
    assert(response(502, "<html>Bad Gateway</html>", 3) == 1 && match_api_reply()->status == 502);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR);
    assert(response(409, "{\"error\":\"12345678901234567890123456789012\"}", 2) == 1);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR);
    assert(response(400, "{\"error\":\"invalid_request\"}", 2) == 1);
    assert(response(200, "{}", 1) == 1 && match_api_reply()->type == MATCH_REPLY_EMPTY);
    assert(response(204, "", 1) == 1 && match_api_reply()->type == MATCH_REPLY_EMPTY);

    reset();
    length = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%x;ok=yes\r\n%s\r\n0\r\nX-Trailer: yes\r\n\r\n", (unsigned)strlen(pair), pair);
    fragment = 1;
    assert(run() == 1 && match_api_reply()->type == MATCH_REPLY_PAIR);

    reset();
    length = (unsigned)sprintf(incoming, "HTTP/1.0 200 OK\r\n\r\n%s", pair);
    fragment = 3;
    assert(run() == 1 && match_api_reply()->type == MATCH_REPLY_PAIR);
    assert(offset == length); /* HUP is set on every read: drain all batches. */

    assert(response(200, "{\"peers\":["
        "{\"device\":\"0123456789abcdef\",\"name\":\"bad\\nname\"},"
        "{\"device\":\"0123456789abcdef\",\"name\":\"bad\\u0000name\"},"
        "{\"device\":\"0123456789abcdef\",\"name\":\"bad\\u00e9\"},"
        "{\"device\":\"0123456789abcdef\",\"name\":\"bad\xc3\xa9\"},"
        "{\"device\":\"0123456789abcdef\",\"name\":\"123456789012345678901234\"},"
        "{\"device\":\"0123456789abcdef\",\"name\":\"12345678901234567890123\\u0041\"},"
        "{\"device\":\"fedcba9876543210\",\"name\":\"0|Ada\",\"note\":\"caf\\u00e9\"}"
        "]}", 1) == 1);
    r = match_api_reply();
    assert(r->type == MATCH_REPLY_PEERS && r->count == 1 && !strcmp(got_name[0], "0|Ada"));
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\",\"name\":\"bad\nname\"}]}");
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\",\"name\":\"bad\\xname\"}]}");
    invalid("{\"connection\":\"12345678-abcd-4567-8910-123456789abc\","
            "\"initiator\":\"0123456789abcdef\",\"peer\":{\"device\":\"fedcba9876543210\","
            "\"name\":\"bad\\u00e9\",\"address\":{\"ip\":\"192.0.2.42\",\"port\":65535}}}");
    invalid("{\"connection\":\"12345678-abcd-4567-8910-123456789abc\","
            "\"initiator\":\"0123456789abcdef\",\"peer\":{\"device\":\"fedcba9876543210\","
            "\"name\":\"123456789012345678901234\",\"address\":{\"ip\":\"192.0.2.42\",\"port\":65535}}}");
    invalid("{\"peers\":[],\"peers\":[]}");
    invalid("{\"peers\":[],\"peer\":{}}");
    invalid("{\"peers\":[],\"other\":01}");
    invalid("{\"peers\":[],\"other\":1e}");
    invalid("{\"peers\":[],\"other\":truex}");
    invalid("{\"peers\":[],\"other\":[1,]}");
    invalid("{\"peers\":[],}");
    invalid("{}{}");
    invalid("[]");
    assert(response(200, "{\"error\":\"12345678901234567890123456789012\"}", 1) == 1);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR);
    assert(response(200, "{\"error\":\"caf\\u00e9\"}", 1) == 1);
    assert(match_api_reply()->type == MATCH_REPLY_ERROR);
    invalid("{\"error\":[]}");
    invalid("{\"error\":\"bad\\xescape\"}");
    invalid("{\"error\":\"bad\nline\"}");
    assert(response(200, "{\"peers\":[{\"device\":\"0123456789abcdef\","
                         "\"requires_code\":{\"unused\":[true,false,null]}}]}", 1) == 1);
    assert(match_api_reply()->count == 1);
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\",\"requires_code\":[1,]}]}");
    invalid("{\"peers\":[{\"device\":\"0123456789abcdef\",\"requires_code\":[[[[[[[[[0]]]]]]]]]}]}");
    strcpy(json, pair);
    strcpy(strstr(json, "0123456789abcdef"), "ignored\",\"peer\":{\"device\":\"fedcba9876543210\","
           "\"address\":{\"ip\":\"192.0.2.42\",\"port\":1}}}");
    assert(response(200, json, 1) == 1 && match_api_reply()->type == MATCH_REPLY_PAIR);
    strcpy(strstr(json, "\"initiator\":"), "\"initiator\":[1,],\"peer\":{}}");
    invalid(json);
    invalid("{\"connection\":\"12345678-abcd-4567-8910-123456789abc\","
            "\"peer\":{\"device\":\"fedcba9876543210\",\"address\":{\"ip\":\"192.0.2.42\",\"port\":1}}}");
    strcpy(json, pair);
    strcpy(strstr(json, "65535"), "65536}}}");
    invalid(json);
    strcpy(json, pair);
    strcpy(strstr(json, "192.0.2.42"), "999.0.0.1\",\"port\":1}}}");
    invalid(json);
    strcpy(json, pair);
    strcpy(strstr(json, "12345678-abcd"), "wrong\"}");
    invalid(json);
    strcpy(json, pair);
    strcpy(strstr(json, "0123456789abcdef"), "0123456789abcdeF\",\"peer\":{}}");
    invalid(json);
    invalid("{\"unknown\":[[[[[[[[[0]]]]]]]]]}");

    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 1537\r\n\r\n{}");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n{}");
    length = (unsigned)strlen(incoming);
    assert(run() == -1 && match_api_reply()->status == 200);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nTransfer-Encoding: chunked\r\n\r\n{}");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 2\r\n\r\n{}");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\nContent-Length: 2\n\n{}");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nLong: ");
    n = (unsigned)strlen(incoming);
    memset(incoming + n, 'x', 130);
    length = n + 130;
    assert(run() == -1);
    /* A-06: ignored headers >127 B succeed once terminated; oversized known or colonless headers fail. */
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nX-Long: ");
    memset(incoming + n, 'X', 200); n += 200;
    n += (unsigned)sprintf(incoming + n, "\r\nX-Second:\t");
    memset(incoming + n, 'y', 140); n += 140;
    n += (unsigned)sprintf(incoming + n, "\r\nContent-Length: 2\r\n\r\n{}");
    length = n;
    assert(run() == 1 && match_api_reply()->type == MATCH_REPLY_EMPTY);
    /* Known headers up to 127 B work; >=128 B fail even when only trailing spaces overflow. */
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 2");
    {
        unsigned pad = 127u - (unsigned)strlen("Content-Length: 2");
        memset(incoming + n, ' ', pad); n += pad;
    }
    n += (unsigned)sprintf(incoming + n, "\r\n\r\n{}");
    length = n;
    assert(run() == 1 && match_api_reply()->type == MATCH_REPLY_EMPTY);
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nContent-Length: 2");
    memset(incoming + n, ' ', 120); n += 120;
    n += (unsigned)sprintf(incoming + n, "\r\n\r\n{}");
    length = n;
    assert(run() == -1);
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nConnection: keep-alive");
    memset(incoming + n, ' ', 120); n += 120;
    n += (unsigned)sprintf(incoming + n, "\r\nContent-Length: 2\r\n\r\n{}");
    length = n;
    assert(run() == -1);
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked");
    memset(incoming + n, ' ', 120); n += 120;
    n += (unsigned)sprintf(incoming + n, "\r\n\r\n2\r\n{}\r\n0\r\n\r\n");
    length = n;
    assert(run() == -1);
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\n");
    memset(incoming + n, 'x', 130); n += 130;
    n += (unsigned)sprintf(incoming + n, ": value\r\nContent-Length: 2\r\n\r\n{}");
    length = n;
    assert(run() == -1);
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 OK\r\nX-Long: ");
    memset(incoming + n, 'x', 130); n += 130;
    incoming[n++] = '\x01';
    n += (unsigned)sprintf(incoming + n, "\r\nContent-Length: 2\r\n\r\n{}");
    length = n;
    assert(run() == -1);
    reset();
    n = (unsigned)sprintf(incoming, "HTTP/1.1 200 ");
    memset(incoming + n, 'O', 130); n += 130;
    n += (unsigned)sprintf(incoming + n, "\r\nContent-Length: 2\r\n\r\n{}");
    length = n;
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n700\r\n{}");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}xx0\r\n\r\n");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    /* A chunk size that would wrap 16 bits is refused, not read as a smaller one. */
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n10000\r\n\r\n");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n100002\r\n{}\r\n0\r\n\r\n");
    length = (unsigned)strlen(incoming);
    assert(run() == -1);
    reset();
    strcpy(incoming, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n00000002\r\n{}\r\n0\r\n\r\n");
    length = (unsigned)strlen(incoming);
    assert(run() == 1);

    /* A full-window body validates; the walk's closing NUL takes the byte after the window. */
    strcpy(json, "{}");
    memset(json + 2, ' ', MATCH_API_WINDOW - 2u);
    json[MATCH_API_WINDOW] = 0;
    assert(response(200, json, 64) == 1);
    assert(response(200, json, 1) == 1);
    reset();
    n = (unsigned)sprintf(packet, "HTTP/1.1 200 OK\r\n\r\n");
    memcpy(incoming, packet, n);
    memset(incoming + n, ' ', MATCH_API_WINDOW + 1u);
    length = n + MATCH_API_WINDOW + 1u;
    assert(run() == -1);
    /* The rejected bytes are gone: a silent poll of the next request reads nothing. */
    offset = length = 0; hangup = 0;
    assert(match_api_start("{}", "safe", 43) == 0 && match_api_poll() == 0);
    assert(receive_http("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}") == 1);

    assert(match_api_reply()->type == MATCH_REPLY_EMPTY);

    reset(); hangup = 0;
    assert(run() == -1); /* Bounded silent response timeout. */
    reset(); bad_poll = 1;
    assert(run() == -1);
    match_api_close();
    fail_connect = 1;
    assert(match_api_start("{}", "safe", 1) == -1);
    fail_connect = 0; fail_send = 1;
    assert(match_api_start("{}", "safe", 1) == -1);
    fail_send = 0;
    assert(match_api_start("{}", "unsafe\r\nInjected", 1) == -1);
    assert(match_api_start(0, "safe", 1) == -1);
    persistent();
    strictness();
    lobby();
    puts("MATCH HTTP/JSON scripted driver PASS");
    return 0;
}
