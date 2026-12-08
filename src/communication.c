/* OZ1 peer messages and reliable delivery. GPL-2.0-only. */
#include "communication.h"
#include <stddef.h>
#include <string.h>

/* Last delivery per contact survives re-pairs and local reconnects. Only a contact with a chat
   can deliver, and forgetting its chat forgets this too: MAX_CHATS + 1 records, by owner
   (slot + 1, 0 free). A record is taken when the first message is stored. A closed session
   forgets them all: its slots go to other contacts. */
#define COMM_PEERS (MAX_CHATS + 1)
typedef struct { uint8_t owner, session[COMM_SESSION]; uint16_t id; } Delivered;
static Delivered delivered[COMM_PEERS];
static uint32_t session;
static const char *message_text; /* caller keeps it until ACK or cancel */
static uint16_t message_sent;
static uint16_t outgoing_id;
static uint8_t communication_outgoing = COMM_IDLE, communication_wire;

uint8_t communication_slot(void) { return communication_outgoing; }
uint16_t communication_id(void) { return outgoing_id; }
uint8_t communication_on_wire(void) { return communication_wire; }

void communication_cancel(void) { communication_outgoing = COMM_IDLE; communication_wire = 0; }
void communication_reset(void) { communication_cancel(); session = 0; }
/* The record of slot, or with take a free one (the first when none is free). */
#ifdef OUIJA_HOST
static uint8_t record(uint8_t slot, uint8_t take) __z88dk_callee
{
    uint8_t i, free = take ? 0 : COMM_PEERS;
    ++slot;
    for (i = COMM_PEERS; i--; ) {
        if (delivered[i].owner == slot) return i;
        if (!delivered[i].owner && take) free = i;
    }
    return free;
}
#else
OUIJA_STATIC_ASSERT(record_layout, sizeof delivered[0] == 7 && COMM_PEERS == 13 && COMM_SESSION == 4 &&
    offsetof(Delivered, session) == 1 && offsetof(Delivered, id) == 5);
static uint8_t record(uint8_t slot, uint8_t take) __naked __z88dk_callee
{
    (void)slot; (void)take;
    __asm
        pop hl
        pop bc                      ; C = slot, B = take
        push hl
        inc c                       ; C = owner
        ld e,13                     ; E = the answer without a record
        ld a,b
        or a
        jr z,rc_from
        ld e,0
    rc_from:
        ld d,13
        ld hl,_delivered+91
    rc_record:
        ld a,l
        sub 7
        ld l,a
        jr nc,rc_owner
        dec h
    rc_owner:
        dec d                       ; D = index of this record
        ld a,(hl)
        cp c
        jr z,rc_found
        or a
        jr nz,rc_next               ; another owner
        or b
        jr z,rc_next                ; free, but nothing is being taken
        ld e,d
    rc_next:
        ld a,d
        or a
        jr nz,rc_record
        ld d,e
    rc_found:
        ld l,d
        ret
    __endasm;
}
#endif
void communication_forget(uint8_t slot) __z88dk_fastcall
{
    uint8_t i = record(slot, 0);
    if (i != COMM_PEERS) memset(delivered + i, 0, sizeof delivered[0]);
}
void communication_forget_all(void) { memset(delivered, 0, sizeof delivered); }
uint8_t communication_queue(uint8_t slot, uint16_t id, const char *text, uint16_t ticks)
{
    if (slot >= MAX_CONTACTS || communication_outgoing != COMM_IDLE || !id || !text || !text[0] || strlen(text) > TEXT_MAX) return 0;
    communication_outgoing = slot; outgoing_id = id; message_text = text;
    message_sent = ticks - COMM_RETRY; communication_wire = 0;
    return 1;
}
void communication_seed(uint32_t nonce) __z88dk_fastcall { session = nonce; }
uint8_t communication_poll(uint16_t ticks, uint8_t *payload) __z88dk_callee
{
    uint8_t size;
    if (communication_outgoing == COMM_IDLE || (uint16_t)(ticks - message_sent) < COMM_RETRY) return 0;
    if (!session) return COMM_NEED_NONCE;
    size = (uint8_t)strlen(message_text);
    memcpy(payload, &session, COMM_SESSION);
    memcpy(payload + COMM_SESSION, message_text, size);
    message_sent = ticks;
    return COMM_SESSION + size;
}
void communication_sent(uint8_t slot, uint16_t id) __z88dk_callee
{
    if (communication_outgoing == slot && outgoing_id == id) communication_wire = 1;
}
uint8_t communication_ack(uint8_t slot, uint16_t id) __z88dk_callee
{
    if (!communication_wire || communication_outgoing != slot || outgoing_id != id) return 0;
    communication_cancel();
    return 1;
}
#ifdef OUIJA_HOST
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size)
{
    uint8_t at;
    if (slot >= MAX_CONTACTS || !id || size <= COMM_SESSION || size > COMM_SESSION + TEXT_MAX) return COMM_REJECT;
    for (at = COMM_SESSION; at < size; ++at) if (payload[at] < 32 || payload[at] > 126) return COMM_REJECT;
    payload[size] = 0;
    /* A restarted sender draws a new session; old IDs in this session are repeats. */
    at = record(slot, 0);
    return at != COMM_PEERS && !memcmp(payload, delivered[at].session, COMM_SESSION) && id <= delivered[at].id ?
           COMM_DUPLICATE : COMM_DELIVER;
}
#else
OUIJA_STATIC_ASSERT(accept_limits, MAX_CONTACTS == 128 && COMM_SESSION + TEXT_MAX == 124 && COMM_REJECT == 0 &&
    COMM_DELIVER == 1 && COMM_DUPLICATE == 2);
uint8_t communication_accept(uint8_t slot, uint16_t id, uint8_t *payload, uint16_t size) __naked
{
    (void)slot; (void)id; (void)payload; (void)size;
    __asm
        ld hl,2
        add hl,sp
        ld a,(hl)                   ; slot
        cp 128
        jr nc,ac_reject
        ld c,a
        inc hl
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = id
        inc hl
        ld a,d
        or e
        jr z,ac_reject
        push de
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = payload
        inc hl
        ld a,(hl)
        inc hl
        ld h,(hl)
        ld l,a                      ; HL = size: 5..124
        ld a,h
        or a
        jr nz,ac_short
        ld a,l
        sub 5
        cp 120
        jr nc,ac_short
        inc a
        ld b,a                      ; B = characters of text
        push de
        ld hl,4
        add hl,de
    ac_char:
        ld a,(hl)
        sub 32
        cp 95
        jr nc,ac_bad
        inc hl
        djnz ac_char
        ld (hl),b                   ; the text ends in a NUL
        push bc                     ; record(slot, 0)
        call _record
        pop de                      ; payload; the id stays on the stack
        ld a,l
        cp 13
        jr z,ac_new
        add a,a
        add a,l
        add a,a
        add a,l                     ; seven bytes a record
        ld l,a
        ld h,0
        ld bc,_delivered+1
        add hl,bc
        ld b,4                      ; a restarted sender draws a new session
    ac_session:
        ld a,(de)
        cp (hl)
        jr nz,ac_new
        inc de
        inc hl
        djnz ac_session
        ld e,(hl)
        inc hl
        ld d,(hl)                   ; DE = last id delivered in this session
        pop hl
        ex de,hl
        or a
        sbc hl,de
        ld l,2                      ; an id up to the last one is a repeat
        ret nc
        dec l
        ret
    ac_new:
        pop hl
        ld l,1
        ret
    ac_bad:
        pop hl
    ac_short:
        pop hl
    ac_reject:
        ld l,0
        ret
    __endasm;
}
#endif
void communication_stored(uint8_t slot, uint16_t id, const uint8_t *payload) __z88dk_callee
{
    uint8_t i = record(slot, 1);
    delivered[i].owner = slot + 1;
    memcpy(delivered[i].session, payload, COMM_SESSION); delivered[i].id = id;
}
