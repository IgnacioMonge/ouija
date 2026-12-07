/* History rows through Persistencia into the host model of Memoria's packed records. */
#include "history.h"
#include "storage_scratch.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define LAST (HISTORY_KEYS - 1u)

int main(void)
{
    char text[HISTORY_LINE_BYTES + 2];
    uint16_t key;
    /* Nothing written yet, and no key past the last chat's last row. */
    assert(!history_read(0) && !history_read(LAST) && !history_read(HISTORY_KEYS) && !history_read(65535u));
    assert(!history_write(HISTORY_KEYS, "> late") && !history_write(65535u, "> late"));
    /* Every chat keeps its own rows; a row comes back in upper case. */
    for (key = 0; key < HISTORY_KEYS; key += HISTORY_ROWS / 2u) {
        sprintf(text, "> Chat %u row %u", key / HISTORY_ROWS, key % HISTORY_ROWS);
        assert(history_write(key, text));
    }
    for (key = 0; key < HISTORY_KEYS; key += HISTORY_ROWS / 2u) {
        sprintf(text, "> CHAT %u ROW %u", key / HISTORY_ROWS, key % HISTORY_ROWS);
        assert(!strcmp(history_read(key), text));
    }
    assert(!history_read(1) && !history_read(LAST));
    /* Six bits a character: lower case and ` { | } ~ fold; the kind does not. */
    assert(history_write(LAST, "i az`{|}~ AZ@[\\]^_ 09!?"));
    assert(!strcmp(history_read(LAST), "i AZ@[\\]^ AZ@[\\]^_ 09!?"));
    /* A delivery mark rewrites the row in place. */
    assert(history_write(LAST, "? sent") && history_write(LAST, "+ sent") && !strcmp(history_read(LAST), "+ SENT"));
    /* The longest row is a kind, a space and CHAT_WIDTH characters; an empty text is a row too. */
    memset(text, 'x', sizeof text); text[0] = 'o'; text[1] = ' '; text[HISTORY_LINE_BYTES - 1u] = 0;
    assert(history_write(7, text) && strlen(history_read(7)) == HISTORY_LINE_BYTES - 1u && history_read(7)[2] == 'X');
    assert(history_write(8, "> ") && !strcmp(history_read(8), "> "));
    /* Rejected rows leave the stored one alone. */
    text[HISTORY_LINE_BYTES - 1u] = 'x'; text[HISTORY_LINE_BYTES] = 0;
    assert(!history_write(7, text) && !history_write(7, 0) && !history_write(7, "") && !history_write(7, ">"));
    assert(!history_write(7, ">x") && !history_write(7, "> bad\nrow") && !history_write(7, "> \x7f") && !history_write(7, "> \xe9"));
    assert(strlen(history_read(7)) == HISTORY_LINE_BYTES - 1u);
    /* The saved lists' scratch: a list and, after it, the verifier's read-back. */
    assert(storage_verify_buffer() == storage_scratch() + SAVED_LIST_BYTES);
    memset(storage_scratch(), 0xA5, STORAGE_SCRATCH_BYTES);
    assert(!strcmp(history_read(8), "> "));
    puts("History rows in packed SRAM records PASS");
    return 0;
}
