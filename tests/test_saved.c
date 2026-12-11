/* Real saved preferences; no network, contact directory or application linked. */
#include "saved.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "saved_fixture.h"

#define BYTES SAVED_LIST_BYTES
static const char id_a[] = "1111111111111111", id_b[] = "2222222222222222";
static uint8_t set(uint8_t list, const char *id, uint8_t value)
{ return list ? saved_set_blocked(id, value) : saved_set_favorite(id, value); }
static uint8_t has(uint8_t list, const char *id)
{ return list ? saved_is_blocked(id) : saved_is_favorite(id); }
static void checksum(char *file, unsigned size)
{
    unsigned i; uint8_t sum = 0;
    for (i = 0; i + 1 < size; ++i) sum ^= (uint8_t)file[i];
    file[size - 1] = (char)sum;
}
static void empty_lists(void)
{
    favorite_open = slot_failure = atomic_failure = read_fault = close_failure = 0;
    trailing_file = 0;
    favorite_size = blocked_size = read_fragment = BYTES; open_errno = ROM_ERR_ENOENT;
    assert(saved_load_all() && saved_ready(0) && saved_ready(1));
}
/* The first format: magic, eight NUL-terminated hex serials, XOR; 141 bytes. Entries a and b
   go in list's entries 0 and 3; the other list is an empty file of that format. */
static void old_file(uint8_t list, const char *a, const char *b)
{
    uint8_t l;
    for (l = 0; l < 2; ++l) {
        char *file = l ? saved_blocked : saved_favorites;
        memset(file, 0, BYTES);
        memcpy(file, l ? "OZB1" : "OZF1", 4);
        if (l == list) { strcpy(file + 4, a); strcpy(file + 4 + 3 * 17, b); }
        checksum(file, 141);
    }
    favorite_open = 1; favorite_size = blocked_size = read_fragment = 141;
}

/* A list edited outside, with a valid checksum: serial 11..11 in entries 2 and 5. */
static void repeated(uint8_t list)
{
    uint8_t l;
    for (l = 0; l < 2; ++l) {
        char *file = l ? saved_blocked : saved_favorites;
        memset(file, 0, BYTES);
        memcpy(file, l ? "OZB2" : "OZF2", 4);
        if (l == list) { memset(file + 4 + 2 * 8, 0x11, 8); memset(file + 4 + 5 * 8, 0x11, 8); }
        checksum(file, BYTES);
    }
    favorite_open = 1; favorite_size = blocked_size = read_fragment = BYTES;
}

int main(void)
{
    uint8_t list;
    unsigned i;
    char original[BYTES], id[17];
    for (list = 0; list < 2; ++list) {
        char *file = list ? saved_blocked : saved_favorites;
        empty_lists();
        assert(!saved_entry(list, 0) && set(list, id_a, 1) && has(list, id_a));
        {
            unsigned before = scratch_loans;
            assert(has(list, id_a) && !has(list, id_b) && !has(list, "0000000000000000"));
            assert(scratch_loans == before); /* An arrival keeps the XFS scroll window warm. */
        }
        assert(!memcmp(file, list ? "OZB2" : "OZF2", 4));
        assert(!set(list, "invalid", 1) && !set(list, 0, 1) && !set(list, "111111111111111A", 1));
        assert(!set(list, "0000000000000000", 1)); /* all zero marks a free entry */
        memcpy(original, file, sizeof original);
        favorite_open = 1; atomic_failure = 1; /* the file reads back unchanged */
        assert(!set(list, id_b, 1) && !has(list, id_b) && has(list, id_a));
        assert(!saved_remove(list, 0) && has(list, id_a));
        assert(!memcmp(original, file, sizeof original)); atomic_failure = 0;
        /* Reload both real files through short XFS reads. */
        assert(set(!list, id_b, 1)); favorite_open = 1; read_fragment = 17;
        assert(saved_load_all() && has(list, id_a) && has(!list, id_b));
        assert(read_calls == (BYTES + 16) / 17 + 1 && favorite_closes == 1); /* + the length check */
        trailing_file = file;
        assert(!saved_load_all() && !saved_ready(list) && saved_ready(!list));
        assert(!set(list, id_a, 0) && !saved_remove(list, 0));
        trailing_file = 0; read_fragment = BYTES;
        assert(saved_load_all() && has(list, id_a) && has(!list, id_b));
        /* RENAME published the change although the call failed: the file read back decides. */
        atomic_failure = 2;
        assert(set(list, id_b, 1) == 1 && has(list, id_b));
        /* Unreadable after a failure: the last known list stays, read-only until reloaded. */
        read_fault = -1; read_fragment = 0;
        assert(set(list, id_b, 0) == SAVED_LIST_UNVERIFIED && has(list, id_b) && saved_ready(list));
        assert(saved_remove(list, 0) == SAVED_LIST_UNVERIFIED && set(list, id_a, 0) == SAVED_LIST_UNVERIFIED);
        atomic_failure = read_fault = 0; read_fragment = 17;
        assert(saved_load_all() && !has(list, id_b) && has(list, id_a) && set(list, id_b, 0) == 1);
        memcpy(file, original, sizeof original); set(!list, id_b, 1);
        assert(saved_load_all() && has(list, id_a) && has(!list, id_b));
        read_fault = -1; assert(!saved_load_all() && !saved_ready(list));
        assert(!set(list, id_a, 0) && !saved_remove(list, 0));
        assert(!memcmp(original, file, sizeof original));
        read_fault = BYTES + 1; assert(!saved_load_all());
        read_fault = 0; favorite_size = blocked_size = BYTES - 1; assert(!saved_load_all());
        favorite_size = blocked_size = 0; assert(!saved_load_all()); favorite_size = blocked_size = BYTES;
        assert(saved_load_all() && has(list, id_a));
        file[BYTES - 1] ^= 1;
        assert(!saved_load_all() && !saved_ready(list) && saved_ready(!list));
        assert(!set(list, id_a, 0)); memcpy(file, original, sizeof original);
        file[3] = '1'; assert(!saved_load_all()); memcpy(file, original, sizeof original);
        assert(saved_load_all() && has(list, id_a));
        favorite_open = 0; open_errno = ROM_ERR_EIO;
        assert(!saved_load_all() && !set(list, id_a, 0));
        rom_error = ROM_ERR_ENOENT; open_errno = 0;
        assert(!saved_load_all() && !set(list, id_a, 0));
        slot_failure = 1; open_errno = ROM_ERR_ENOENT;
        assert(!saved_load_all() && !set(list, id_a, 0));
        assert(!memcmp(original, file, sizeof original));
        empty_lists();
        for (i = 0; i < SAVED_LIMIT; ++i) {
            sprintf(id, "%016x", i + 1); assert(set(list, id, 1));
        }
        favorite_open = 1; read_fragment = 17;
        assert(saved_load_all() && !strcmp(saved_entry(list, SAVED_LIMIT - 1u), id));
        assert(!set(list, id_a, 1) && !saved_remove(2, 0) && !saved_entry(list, SAVED_LIMIT));
        assert(saved_remove(list, 7) && !saved_entry(list, 7) && !saved_remove(list, 7));
        assert(set(list, id_a, 1) && !strcmp(saved_entry(list, 7), id_a));
        assert(set(list, id_a, 0) && !has(list, id_a));
        /* A repeated serial leaves with every copy, taken out by contact or by entry. */
        for (i = 0; i < 2; ++i) {
            repeated(list);
            assert(saved_load_all() && has(list, id_a) && saved_entry(list, 2) && saved_entry(list, 5));
            assert(i ? saved_remove(list, 5) : set(list, id_a, 0));
            favorite_open = 1;
            assert(saved_load_all() && !has(list, id_a));
        }
        /* Close errors and foreign read-backs must never authorize writes or replace SRAM. */
        empty_lists();
        assert(set(list, id_a, 1)); favorite_open = 1;
        close_failure = 1;
        assert(!saved_load_all() && !saved_ready(list));
        close_failure = 0;
        assert(saved_load_all() && has(list, id_a));
        atomic_failure = 2; close_failure = 1;
        assert(set(list, id_b, 1) == SAVED_LIST_UNVERIFIED && has(list, id_a) && !has(list, id_b));
        close_failure = atomic_failure = 0;
        assert(saved_load_all() && has(list, id_b));
        assert(set(list, id_b, 0));
        atomic_failure = 3;
        assert(set(list, id_b, 1) == SAVED_LIST_UNVERIFIED && has(list, id_a) && !has(list, id_b));
        assert(set(list, id_a, 0) == SAVED_LIST_UNVERIFIED);
        /* A first-format file is read, case folded, and rewritten in this one on the next change. */
        empty_lists();
        old_file(list, "00000000000000AB", id_b);
        read_fragment = 17;
        assert(saved_load_all() && has(list, "00000000000000ab") && has(list, id_b));
        assert(!strcmp(saved_entry(list, 0), "00000000000000ab") && !strcmp(saved_entry(list, 3), id_b));
        assert(!saved_entry(list, 1) && !memcmp(file, list ? "OZB1" : "OZF1", 4));
        assert(set(list, id_a, 1) && !memcmp(file, list ? "OZB2" : "OZF2", 4));
        /* Reload a newly packed list alongside a still-legacy empty list. */
        assert(saved_load_all() && has(list, id_a) && has(list, id_b));
        assert(set(!list, id_a, 1)); favorite_size = blocked_size = read_fragment = BYTES;
        assert(saved_load_all() && has(list, id_a) && has(list, id_b) && has(list, "00000000000000ab"));
        old_file(list, id_a, id_b); file[140] ^= 1; assert(!saved_load_all() && !saved_ready(list));
        old_file(list, "000000000000000g", id_b); assert(!saved_load_all());
        old_file(list, id_a, id_b); file[4 + 16] = 'x'; checksum(file, 141); assert(!saved_load_all());
        old_file(list, id_a, id_b); memcpy(file, list ? "OZF1" : "OZB1", 4); checksum(file, 141);
        assert(!saved_load_all());
        favorite_open = 0;
    }
    /* /OUIJAZX.CFG: ENOENT defaults, OZC2 atomic save/load, OZC1 legacy migration, invalid bounds & errors. */
    cfg_open = slot_failure = atomic_failure = read_fault = close_failure = 0;
    cfg_size = 8; read_fragment = 8; open_errno = ROM_ERR_ENOENT; trailing_file = 0;
    assert(saved_load_config() && saved_config()->sound_mask == 0x1F && saved_config()->theme == 1 &&
           saved_config()->startup == 0 && saved_config()->filter == 0 && saved_config()->hide_logo == 0);
    open_errno = ROM_ERR_EIO; assert(!saved_load_config() && saved_config()->sound_mask == 0x1F);
    open_errno = ROM_ERR_ENOENT;
    {
        SavedConfig want = {0x0D, -5, 3, 2, 1, 1}, bad_cfg = {0x01, 1, 1, 0, 0, 0};
        atomic_failure = 1;
        assert(saved_save_config(&want) == 0 && !cfg_open);
        atomic_failure = 0;
        assert(saved_save_config(&want));
        assert(!memcmp(saved_cfg, "OZC2", 4) && (saved_cfg[6] & 0x20));
        assert(saved_config()->sound_mask == 0x0D && saved_config()->utc_hours == -5 &&
               saved_config()->theme == 3 && saved_config()->startup == 2 && saved_config()->filter == 1 && saved_config()->hide_logo == 1);
        read_fragment = 3;
        assert(saved_load_config() && saved_config()->utc_hours == -5 && saved_config()->theme == 3 &&
               saved_config()->startup == 2 && saved_config()->filter == 1 && saved_config()->hide_logo == 1);
        saved_cfg[5] = (uint8_t)15; checksum(saved_cfg, 8);
        assert(!saved_load_config() && saved_config()->utc_hours == -5);
        saved_cfg[5] = (uint8_t)-5; saved_cfg[6] = 0x40; checksum(saved_cfg, 8);
        assert(!saved_load_config() && saved_config()->theme == 3);
        saved_cfg[6] = 0x1A; checksum(saved_cfg, 8); /* Old OZC2: all existing fields survive, logo defaults ON. */
        assert(saved_load_config() && saved_config()->utc_hours == -5 && saved_config()->theme == 3 &&
               saved_config()->startup == 2 && saved_config()->filter == 1 && saved_config()->hide_logo == 0);
        memcpy(saved_cfg, "OZC1", 4); saved_cfg[4] = 0x15; saved_cfg[5] = saved_cfg[6] = 0; checksum(saved_cfg, 8);
        assert(saved_load_config() && saved_config()->sound_mask == 0x15 && saved_config()->theme == 1 &&
               saved_config()->startup == 0 && saved_config()->filter == 0 && saved_config()->hide_logo == 0);
        /* A stored mask the session reads as silence loads as 0. */
        saved_cfg[4] = 0x1E; checksum(saved_cfg, 8); assert(saved_load_config() && saved_config()->sound_mask == 0);
        saved_cfg[4] = 0x01; checksum(saved_cfg, 8); assert(saved_load_config() && saved_config()->sound_mask == 0);
        saved_cfg[4] = 0x03; checksum(saved_cfg, 8); assert(saved_load_config() && saved_config()->sound_mask == 0x03);
        assert(saved_save_config(&want));
        saved_cfg[7] ^= 1; assert(!saved_load_config() && saved_config()->sound_mask == 0x0D);
        saved_cfg[7] ^= 1; trailing_file = saved_cfg; assert(!saved_load_config() && saved_config()->sound_mask == 0x0D);
        trailing_file = 0; read_fragment = 8; atomic_failure = 1;
        assert(!saved_save_config(&bad_cfg) && saved_config()->sound_mask == 0x0D && saved_config()->theme == 3);
        atomic_failure = 2;
        assert(saved_save_config(&bad_cfg) == 1 && saved_config()->sound_mask == 1);
        close_failure = 1;
        assert(saved_save_config(&want) == SAVED_LIST_UNVERIFIED && saved_config()->sound_mask == 1);
        close_failure = 0;
        assert(saved_load_config() && saved_config()->sound_mask == 0x0D);
        /* A-14.5: post-failure OZC2 readback with invalid tz or flags returns SAVED_LIST_UNVERIFIED;
           valid flags with filter/hide_logo bits (0x3A) remain verified. */
        atomic_failure = 1;
        assert(saved_save_config(&bad_cfg) == 0 && saved_config()->sound_mask == 0x0D);
        saved_cfg[5] = (uint8_t)15; checksum(saved_cfg, 8);
        assert(saved_save_config(&bad_cfg) == SAVED_LIST_UNVERIFIED && saved_config()->sound_mask == 0x0D);
        saved_cfg[5] = (uint8_t)-5; saved_cfg[6] = 0x40; checksum(saved_cfg, 8);
        assert(saved_save_config(&bad_cfg) == SAVED_LIST_UNVERIFIED && saved_config()->sound_mask == 0x0D);
        atomic_failure = 0;
    }
    empty_lists();
    assert(saved_set_favorite(id_a, 1));
    assert(!saved_friend_name(0) && !saved_store_friend(id_b, "Unknown"));
    assert(saved_store_friend(id_a, "Ada") && !strcmp(saved_friend_name(0), "Ada"));
    assert(!strcmp(saved_cached_friend(id_a), "Ada") && !saved_cached_friend(id_b));
    assert(!saved_cached_friend("invalid") && !saved_cached_friend("0000000000000000"));
    read_fragment = 2;
    assert(saved_store_friend(id_a, "Ada renamed") && !strcmp(saved_friend_name(0), "Ada renamed"));
    assert(!strcmp(saved_cached_friend(id_a), "Ada renamed"));
    atomic_failure = 1;
    assert(!saved_store_friend(id_a, "No write") && !strcmp(saved_friend_name(0), "Ada renamed"));
    assert(!strcmp(saved_cached_friend(id_a), "Ada renamed"));
    /* A-14.5: post-RENAME failure recovers cache and returns 1 when readback matches expected;
       close error or truncated readback returns 0 and preserves existing cache. */
    memset(friend_files[0], 0, 22);
    memset(friend_files[0], 0x11, 8);
    strcpy(friend_files[0] + 8, "Published");
    checksum(friend_files[0], 22);
    friend_sizes[0] = 22;
    assert(saved_store_friend(id_a, "Published") == 1 && !strcmp(saved_cached_friend(id_a), "Published"));
    strcpy(friend_files[0] + 8, "LostClose");
    checksum(friend_files[0], 22);
    close_failure = 1;
    assert(saved_store_friend(id_a, "LostClose") == 0 && !strcmp(saved_cached_friend(id_a), "Published"));
    close_failure = 0;
    friend_sizes[0] = 5;
    assert(saved_store_friend(id_a, "ShortRead") == 0 && !strcmp(saved_cached_friend(id_a), "Published"));
    atomic_failure = 0;
    assert(saved_store_friend(id_a, "Ada renamed"));
    assert(saved_remove(0, 0) && !friend_sizes[0] && !saved_friend_name(0));
    assert(!saved_cached_friend(id_a));
    assert(saved_set_favorite(id_b, 1) && !saved_cached_friend(id_b));
    assert(saved_store_friend(id_b, "Reused") && !strcmp(saved_cached_friend(id_b), "Reused"));
    assert(saved_remove(0, 0) && !saved_cached_friend(id_b));
    memset(saved_favorites + 4 + 8 * 31, 0x22, 8);
    checksum(saved_favorites, BYTES);
    memset(saved_blocked, 0, BYTES);
    memcpy(saved_blocked, "OZB2", 4);
    checksum(saved_blocked, BYTES);
    favorite_open = 1;
    assert(saved_load_all() && saved_store_friend(id_b, "Thirty Two"));
    assert(friend_sizes[31] && !strcmp(saved_friend_name(31), "Thirty Two") && !saved_friend_name(32));
    assert(!strcmp(saved_cached_friend(id_b), "Thirty Two"));
    assert(saved_load_all() && !saved_cached_friend(id_b));
    assert(!strcmp(saved_friend_name(31), "Thirty Two") && !strcmp(saved_cached_friend(id_b), "Thirty Two"));
    close_failure = 1;
    assert(!saved_load_all() && !saved_cached_friend(id_b));
    close_failure = 0;
    assert(!saved_load_name());
    atomic_failure = 1;
    assert(saved_store_name("Unpublished") == 0 && !name_size);
    atomic_failure = 0;
    read_fragment = 2;
    assert(saved_store_name("ALTO 1234567") && !strcmp(saved_load_name(), "ALTO 1234567"));
    atomic_failure = 1;
    assert(!saved_store_name("changed") && !strcmp(saved_load_name(), "ALTO 1234567"));
    atomic_failure = 2;
    assert(saved_store_name("Published") == 1 && !strcmp(saved_load_name(), "Published"));
    close_failure = 1;
    assert(saved_store_name("Unreadable") == SAVED_LIST_UNVERIFIED);
    close_failure = 0;
    assert(!strcmp(saved_load_name(), "Unreadable"));
    atomic_failure = 0;
    trailing_file = saved_name;
    assert(!saved_load_name());
    trailing_file = NULL;
    assert(!saved_store_name("1234567890123") && !saved_store_name("x\\"));
    close_failure = 1;
    assert(!saved_load_name());
    close_failure = 0;
    assert(saved_store_name("") && name_size == 1 && !strcmp(saved_load_name(), ""));
    puts("saved headless: preferences, 32-entry capacity, short reads, invalid files, first-format migration and atomic rollback, read-back after RENAME and unverified lists PASS");
    return 0;
}
