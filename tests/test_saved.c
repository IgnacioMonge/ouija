/* Real saved preferences; no network, contact directory or application linked. */
#include "saved.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "saved_fixture.h"

static char scratch[141];
static const char id_a[] = "1111111111111111", id_b[] = "2222222222222222";
static uint8_t set(uint8_t list, const char *id, uint8_t value)
{ return list ? saved_set_blocked(id, value) : saved_set_favorite(id, value); }
static uint8_t has(uint8_t list, const char *id)
{ return list ? saved_is_blocked(id) : saved_is_favorite(id); }
static void checksum(char *file, unsigned size)
{
    unsigned i; uint8_t sum = 0;
    for (i = 0; i < size - 1; ++i) sum ^= (uint8_t)file[i];
    file[i] = (char)sum;
}
static void empty_lists(void)
{
    favorite_open = slot_failure = atomic_failure = read_fault = 0;
    trailing_file = 0;
    favorite_size = blocked_size = read_fragment = 141; open_errno = ROM_ERR_ENOENT;
    assert(saved_load_all(scratch) && saved_ready(0) && saved_ready(1));
}

static void packed_lists(void)
{
    unsigned i;
    uint8_t list;
    for (list = 0; list < 2; ++list) {
        char *file = list ? saved_blocked : saved_favorites;
        unsigned *size = list ? &blocked_size : &favorite_size;
        char original[261];
        empty_lists();
        memset(saved_favorites, 0, 261); memcpy(saved_favorites, "OZF2", 4); checksum(saved_favorites, 261);
        memset(saved_blocked, 0, 261); memcpy(saved_blocked, "OZB2", 4); checksum(saved_blocked, 261);
        favorite_size = blocked_size = 261; favorite_open = 1; read_fragment = 7;
        assert(saved_load_all(scratch) && !saved_entry(0, 0) && !saved_entry(1, 0));
        for (i = 0; i < 7; ++i) file[4 + i * 32] = (char)(i + 1);
        memcpy(file + 4 + 31 * 8, "\x01\x23\x45\x67\x89\xab\xcd\xef", 8);
        checksum(file, 261); memcpy(original, file, 261);
        assert(saved_load_all(scratch) && has(list, "0123456789abcdef"));
        assert(!strcmp(saved_entry(list, 7), "0123456789abcdef") && !memcmp(original, file, 261));
        file[4 + 30 * 8] = 9; checksum(file, 261); /* Ninth entry cannot be dropped. */
        assert(!saved_load_all(scratch) && !saved_ready(list) && saved_ready(!list));
        assert(!saved_remove(list, 0) && !set(list, id_a, 1));
        memcpy(file, original, 261); file[260] ^= 1;
        assert(!saved_load_all(scratch) && !saved_ready(list));
        memcpy(file, original, 261); *size = 260;
        assert(!saved_load_all(scratch)); *size = 261;
        trailing_file = file; assert(!saved_load_all(scratch)); trailing_file = 0;
        assert(saved_load_all(scratch));
        atomic_failure = 1;
        assert(!saved_remove(list, 0) && !memcmp(file, original, 261) && *size == 261);
        atomic_failure = 0;
        assert(saved_remove(list, 0) && *size == 141 && file[3] == '1');
        assert(saved_load_all(scratch) && !saved_entry(list, 0) && has(list, "0123456789abcdef"));
    }
}

int main(void)
{
    uint8_t list;
    unsigned i;
    char original[141], id[17];
    for (list = 0; list < 2; ++list) {
        char *file = list ? saved_blocked : saved_favorites;
        empty_lists();
        assert(!saved_entry(list, 0) && set(list, id_a, 1) && has(list, id_a));
        assert(!set(list, "invalid", 1) && !set(list, 0, 1));
        memcpy(original, file, sizeof original);
        atomic_failure = 1;
        assert(!set(list, id_b, 1) && !has(list, id_b) && has(list, id_a));
        assert(!saved_remove(list, 0) && has(list, id_a));
        assert(!memcmp(original, file, sizeof original)); atomic_failure = 0;
        /* Reload both real files through short XFS reads. */
        assert(set(!list, id_b, 1)); favorite_open = 1; read_fragment = 17;
        assert(saved_load_all(scratch) && has(list, id_a) && has(!list, id_b));
        trailing_file = file;
        assert(!saved_load_all(scratch) && !saved_ready(list) && saved_ready(!list));
        assert(!set(list, id_a, 0) && !saved_remove(list, 0));
        assert(!memcmp(original, file, sizeof original));
        trailing_file = 0;
        assert(saved_load_all(scratch) && has(list, id_a) && has(!list, id_b));
        assert(read_calls == 11 && favorite_closes == 1);
        read_fragment = 141; read_fault = -1;
        assert(!saved_load_all(scratch) && !saved_ready(0) && !saved_ready(1));
        assert(read_calls == 3 && favorite_closes == 1);
        assert(!set(list, id_a, 0) && !saved_remove(list, 0));
        assert(!memcmp(original, file, sizeof original));
        read_fault = 0;
        assert(saved_load_all(scratch) && has(list, id_a) && has(!list, id_b));
        read_fragment = 17;
        read_fault = -1; assert(!saved_load_all(scratch) && !saved_ready(list));
        assert(!set(list, id_a, 0) && !saved_remove(list, 0));
        assert(!memcmp(original, file, sizeof original));
        read_fault = 142; assert(!saved_load_all(scratch));
        read_fault = 0; favorite_size = 140; assert(!saved_load_all(scratch));
        favorite_size = 0; assert(!saved_load_all(scratch)); favorite_size = 141;
        assert(saved_load_all(scratch) && has(list, id_a));
        file[140] ^= 1;
        assert(!saved_load_all(scratch) && !saved_ready(list) && saved_ready(!list));
        assert(!set(list, id_a, 0)); memcpy(file, original, sizeof original);
        file[0] = 'x'; assert(!saved_load_all(scratch)); memcpy(file, original, sizeof original);
        file[4] = 'g'; checksum(file, 141); assert(!saved_load_all(scratch));
        memcpy(file, original, sizeof original); file[20] = 'a'; checksum(file, 141);
        assert(!saved_load_all(scratch)); memcpy(file, original, sizeof original);
        assert(saved_load_all(scratch) && has(list, id_a));
        favorite_open = 0; open_errno = ROM_ERR_EIO;
        assert(!saved_load_all(scratch) && !set(list, id_a, 0));
        rom_error = ROM_ERR_ENOENT; open_errno = 0;
        assert(!saved_load_all(scratch) && !set(list, id_a, 0));
        slot_failure = 1; open_errno = ROM_ERR_ENOENT;
        assert(!saved_load_all(scratch) && !set(list, id_a, 0));
        assert(!memcmp(original, file, sizeof original));
        empty_lists();
        for (i = 0; i < SAVED_LIMIT; ++i) {
            sprintf(id, "%016x", i + 1); assert(set(list, id, 1));
        }
        assert(!set(list, id_a, 1) && !saved_remove(2, 0) && !saved_entry(list, SAVED_LIMIT));
        assert(saved_remove(list, 7) && !saved_entry(list, 7) && !saved_remove(list, 7));
        assert(set(list, id_a, 1) && !strcmp(saved_entry(list, 7), id_a));
        assert(set(list, id_a, 0) && !has(list, id_a));
    }
    packed_lists();
    puts("saved headless: v1/v2 preferences, capacity, short reads, invalid files and atomic rollback PASS");
    return 0;
}
