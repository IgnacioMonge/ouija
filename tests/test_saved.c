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
static void checksum(char *file)
{
    unsigned i; uint8_t sum = 0;
    for (i = 0; i < 140; ++i) sum ^= (uint8_t)file[i];
    file[140] = (char)sum;
}
static void empty_lists(void)
{
    favorite_open = slot_failure = atomic_failure = read_fault = 0;
    trailing_file = 0;
    favorite_size = read_fragment = 141; open_errno = ROM_ERR_ENOENT;
    assert(saved_load_all(scratch) && saved_ready(0) && saved_ready(1));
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
        assert(read_calls == 10 && favorite_closes == 1);
        read_fragment = 141; read_fault = -1;
        assert(!saved_load_all(scratch) && !saved_ready(0) && !saved_ready(1));
        assert(read_calls == 2 && favorite_closes == 1);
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
        file[4] = 'g'; checksum(file); assert(!saved_load_all(scratch));
        memcpy(file, original, sizeof original); file[20] = 'a'; checksum(file);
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
    puts("saved headless: preferences, capacity, short reads, invalid files and atomic rollback PASS");
    return 0;
}
