/* The production conversation engine with memory storage and inert UX/link ports. */
#include "conversation.h"
#include "conversation_ports.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static char rows[HISTORY_KEYS][64];
/* reset() opens slot 0's chat, then slot 15's: chat 0 and chat 1. */
static uint16_t base(uint8_t slot) { return slot ? HISTORY_ROWS : 0; }
static char sent[TEXT_MAX + 1];
static unsigned writes, reads, fail_at, sends, arrivals, cancels, renewals, marks, notices;
static uint16_t sent_id;
static uint8_t sent_slot, send_ok = 1, visible;

const char *conversation_peer_name(uint8_t slot) { assert(slot < MAX_CONTACTS); return "Ada"; }
uint8_t conversation_history_write(uint16_t key, const char *text)
{
    assert(key < HISTORY_KEYS && strlen(text) < 64);
    if (++writes == fail_at) return 0;
    strcpy(rows[key], text);
    return 1;
}
const char *conversation_history_read(uint16_t key) { assert(key < HISTORY_KEYS); ++reads; return rows[key]; }
uint8_t conversation_transmit(uint8_t slot, uint16_t id, const char *text)
{
    /* Every outgoing row must exist before the link receives its stable text. */
    assert(conversation_state(slot)->history_count && rows[base(slot)][0] == '?');
    ++sends; sent_slot = slot; sent_id = id; strcpy(sent, text);
    return send_ok;
}
void conversation_cancel(void) { ++cancels; }
void conversation_renew(void) { ++renewals; conversation_disconnect(); }
void conversation_notice(uint8_t notice) { assert(notice <= CONVERSATION_TIMEOUT); ++notices; }
uint8_t conversation_visible(uint8_t slot) { assert(slot < MAX_CONTACTS); return visible; }
uint8_t conversation_room(uint8_t count) { assert(count > 0 && count <= 4); return 0; }
void conversation_row(uint8_t screen, const char *text) __z88dk_callee { (void)screen; (void)text; }
void conversation_redraw(uint8_t slot) { (void)slot; }
void conversation_marked(uint8_t slot, uint8_t at, char marker)
{
    /* Observer sees committed storage; it does no work needed for correctness. */
    assert(rows[base(slot) + ((conversation_state(slot)->history_head + at) & (HISTORY_ROWS - 1))][0] == marker); ++marks;
}
void conversation_input(uint8_t slot) { (void)slot; }
void conversation_sent(uint8_t slot) { assert(!conversation_state(slot)->draft_len); }
void conversation_arrived(uint8_t slot) { assert(conversation_state(slot)->history_count); ++arrivals; }

#define B HISTORY_ROWS
static void reset(void)
{
    /* Poison open chats to prove conversation_init frees and opening clears them. */
    if (conversation_open(0)) memset((void *)conversation_state(0), 0xa5, sizeof(ConversationState));
    if (conversation_open(15)) memset((void *)conversation_state(15), 0xa5, sizeof(ConversationState));
    memset(rows, 0, sizeof rows);
    writes = reads = fail_at = sends = arrivals = cancels = renewals = marks = notices = 0;
    send_ok = 1; visible = 0;
    conversation_init();
    assert(!conversation_has(0) && !conversation_has(15));
    assert(conversation_open(0) && conversation_open(15) && conversation_open(15));
    assert(!conversation_state(15)->draft_len && !conversation_state(15)->history_count && !conversation_state(15)->unread);
}
static void type(uint8_t slot, const char *text)
{ while (*text) assert(conversation_edit(slot, *text++)); }

static void storing_without_ux(void)
{
    reset();
    assert(conversation_receive(15, 1, "one two three four five six seven eight nine ten eleven twelve"));
    assert(arrivals == 1 && conversation_state(15)->history_count == 2 && reads == 0);
    assert(conversation_state(15)->unread == 1 && !conversation_scroll(15, 0));
    conversation_read(15);
    assert(!conversation_state(15)->unread);
    assert(!strcmp(rows[B], "> ONE TWO THREE FOUR FIVE SIX SEVEN"));
    assert(!strcmp(rows[B + 1], "i EIGHT NINE TEN ELEVEN TWELVE"));
    visible = 1; /* Even enabled inert observers cannot prevent the commit. */
    assert(conversation_receive(0, 1, "also stored") && !strcmp(rows[0], "> ALSO STORED"));
    assert(!conversation_state(0)->unread && arrivals == 1);
    assert(!conversation_receive(MAX_CONTACTS, 1, "invalid slot"));
}

static void partial_retry(void)
{
    char text[TEXT_MAX + 1];
    reset();
    memset(text, 'x', TEXT_MAX); text[TEXT_MAX] = 0;
    fail_at = 3;
    assert(!conversation_receive(15, 8, text));
    assert(conversation_state(15)->history_count == 2 && arrivals == 0);
    assert(strlen(rows[B]) == 37 && strlen(rows[B + 1]) == 42);
    assert(!conversation_receive(15, 7, "old"));
    assert(!conversation_receive(15, 8, "changed length"));
    type(15, "draft"); conversation_send(15);
    assert(sends == 0 && !conversation_busy(15));
    fail_at = 0;
    assert(conversation_receive(15, 8, text));
    assert(conversation_state(15)->history_count == 4 && arrivals == 1 && reads == 0);
    assert(rows[B + 2][0] == 'i' && !strcmp(rows[B + 3], "i XXXXX"));
    /* Failure on the first row leaves no partial transaction to block a new send. */
    reset(); fail_at = 1;
    assert(!conversation_receive(0, 9, "failed") && !conversation_state(0)->history_count);
    type(0, "send"); conversation_send(0);
    assert(sends == 1 && conversation_busy(0));
}

static void unread_and_scroll(void)
{
    uint16_t seq;
    reset();
    for (seq = 1; seq <= HISTORY_ROWS + 36u; ++seq) assert(conversation_receive(0, seq, "new"));
    assert(conversation_state(0)->unread == 99 && conversation_state(0)->history_count == HISTORY_ROWS);
    for (seq = 0; seq < HISTORY_ROWS - CHAT_ROWS; ++seq) assert(conversation_scroll(0, 0));
    assert(conversation_state(0)->scroll == HISTORY_ROWS - CHAT_ROWS && !conversation_scroll(0, 0));
    assert(conversation_scroll(0, 1) && conversation_state(0)->unread == 99);
    conversation_read(0);
    assert(!conversation_state(0)->unread && !conversation_state(0)->scroll && !conversation_scroll(0, 1));
}

static void acknowledgements(void)
{
    reset(); type(15, "outgoing"); conversation_send(15);
    assert(sent_slot == 15 && !strcmp(sent, "outgoing") && conversation_busy(15));
    assert(!conversation_state(15)->draft_len && !strcmp(rows[B], "? OUTGOING"));
    conversation_receipt(0, sent_id);
    conversation_receipt(15, sent_id + 1);
    assert(conversation_busy(15) && marks == 0 && reads == 0);
    conversation_receipt(15, sent_id);
    assert(!conversation_busy(15) && !strcmp(rows[B], "+ OUTGOING") && marks == 1);
    conversation_receipt(15, sent_id);
    assert(marks == 1 && reads == 1);
}

static void failures_restore_drafts(void)
{
    unsigned i;
    reset(); type(0, "restore me"); conversation_send(0);
    for (i = 0; i < 1499; ++i) conversation_tick();
    assert(conversation_busy(0) && !conversation_state(0)->draft_len && cancels == 0);
    conversation_tick();
    assert(!conversation_busy(0) && cancels == 1 && !strcmp(conversation_draft(0), "restore me"));
    assert(conversation_state(0)->cursor == 10 && rows[0][0] == '?');
    conversation_receipt(0, sent_id); assert(rows[0][0] == '?');
    reset(); type(0, "older"); conversation_send(0); type(0, "newer");
    conversation_failed();
    assert(!strcmp(conversation_draft(0), "newer") && rows[0][0] == '!');
    reset(); send_ok = 0; type(0, "link failed"); conversation_send(0);
    assert(!conversation_busy(0) && !strcmp(conversation_draft(0), "link failed") && rows[0][0] == '!');
    reset(); type(0, "disconnect"); conversation_send(0); conversation_disconnect();
    assert(!conversation_busy(0) && !strcmp(conversation_draft(0), "disconnect") && rows[0][0] == '?');
    reset(); type(0, "one row"); fail_at = 1; conversation_send(0);
    assert(sends == 0 && !conversation_busy(0) && !strcmp(conversation_draft(0), "one row"));
}

static void edits_and_clear(void)
{
    reset(); type(0, "abc");
    assert(conversation_edit(0, 8)); assert(conversation_edit(0, 'X'));
    assert(!strcmp(conversation_draft(0), "abXc"));
    assert(conversation_edit(0, 12) && !strcmp(conversation_draft(0), "abc"));
    assert(conversation_edit(0, 9) && !conversation_edit(0, 9));
    conversation_send(0); conversation_clear(0);
    conversation_receipt(0, sent_id); assert(marks == 0 && reads == 0);
    type(0, "forget"); conversation_forget(0);
    assert(!conversation_state(0)->draft_len && !conversation_state(0)->history_count && !conversation_state(0)->cursor);
}

/* MAX_CHATS chats: the next opening fails until one is forgotten. A slot without one reads
   empty and takes nothing. */
static void chat_limit(void)
{
    uint8_t s;
    ConversationState empty = {0};
    reset();
    for (s = 20; s < 20 + MAX_CHATS - 2; ++s) assert(conversation_open(s) && conversation_available(s));
    assert(!conversation_available(40) && !conversation_open(40) && !conversation_has(40));
    assert(conversation_available(20) && conversation_open(20));
    assert(!conversation_edit(40, 'x') && !conversation_receive(40, 1, "none") && !*conversation_line(40, 0));
    conversation_send(40); assert(!sends);
    assert(!memcmp(conversation_state(40), &empty, sizeof empty));
    assert(conversation_receive(20, 1, "kept") && conversation_state(20)->history_count == 1);
    type(21, "draft"); conversation_forget(21);
    assert(!conversation_has(21) && conversation_available(40) && conversation_open(40));
    assert(!conversation_state(40)->draft_len && !conversation_state(40)->history_count);
    assert(!memcmp(conversation_state(21), &empty, sizeof empty));
    assert(!conversation_open(MAX_CONTACTS));
}

/* Out-of-range slots (notably VIEW_LOBBY = 255) never match free owner entries. */
static void invalid_slots(void)
{
    uint8_t bad[2] = {MAX_CONTACTS, 255}, i;
    ConversationState empty = {0};
    reset();
    type(0, "keep");
    conversation_send(0);
    for (i = 0; i < 2; ++i) {
        uint8_t s = bad[i];
        assert(!conversation_has(s) && !conversation_available(s) && !conversation_open(s));
        assert(!conversation_edit(s, 'x') && !conversation_receive(s, 1, "none"));
        assert(!*conversation_line(s, 0) && !*conversation_draft(s));
        assert(!conversation_scroll(s, 0) && !conversation_scroll(s, 1) && !conversation_busy(s));
        conversation_send(s);
        assert(sends == 1);
        conversation_read(s);
        conversation_clear(s);
        conversation_forget(s);
        conversation_reset_receive(s);
        assert(!memcmp(conversation_state(s), &empty, sizeof empty));
    }
    assert(conversation_busy(0) && conversation_has(0) && conversation_has(15));
    conversation_receipt(0, sent_id);
    assert(marks == 1 && !conversation_busy(0));
    assert(conversation_open(1));
}

int main(void)
{
    chat_limit();
    invalid_slots();
    storing_without_ux(); partial_retry(); acknowledgements(); failures_restore_drafts(); edits_and_clear();
    unread_and_scroll();
    puts("conversation headless: storage, retry, ACK, drafts, timeout and the chat limit PASS");
    return 0;
}
