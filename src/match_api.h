/* Public Spectranext MATCH HTTPS API; GPL-2.0-only. */
#ifndef OUIJA_MATCH_API_H
#define OUIJA_MATCH_API_H

#include <stdint.h>
#include "spxudp.h"

#define MATCH_API_BODY_MAX 1536u
#define MATCH_API_REQUEST_BYTES 192u /* Includes NUL; service may contain 32 characters. */
#define MATCH_API_PEERS_MAX 16u
#define MATCH_REPLY_PEERS 1u
#define MATCH_REPLY_PAIR 2u
#define MATCH_REPLY_EMPTY 3u
#define MATCH_REPLY_ERROR 4u

typedef struct {
    const char *device, *name;
} MatchPeer;

typedef struct {
    uint16_t status;
    uint8_t type, count;
    union {
        MatchPeer peers[MATCH_API_PEERS_MAX];
        struct {
            char connection[37];
            struct spxudp_endpoint address;
        } pair;
    } u;
    char device[17], name[24];
} MatchReply;

/* Start owns only the driver's TCP stream; UDP descriptors remain untouched.
   Complete HTTP/1.1 responses may retain it until close or the next request.
   TLS/connect/send block as specified by the SDK. Caller owns retry/backoff.
   start: 0 sent, -1 failed. poll: 0 busy, 1 reply ready, -1 failed.
   A complete HTTP error is ready with type ERROR and its original status.
   Peer strings survive close and borrow the body until the next request is prepared or started. */
int8_t match_api_start(const char *json, const char *instance, uint16_t request);
/* Begin preparing the next request: invalidates borrowed reply strings. The returned
   scratch holds MATCH_API_REQUEST_BYTES bytes and survives only until start sends it.
   Rebuild it before every start, including retries; receiving overwrites this storage. */
char *match_api_request_buffer(void);
int8_t match_api_poll(void);
const MatchReply *match_api_reply(void);
void match_api_close(void);

#endif
