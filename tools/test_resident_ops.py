"""Exercise the cartridge implementations of list lookup, verification and draft editing."""

import struct


def check_resident_ops(machine, table, call):
    check_stun(machine, table, call)
    check_endpoint_and_nonce(machine, table, call)
    check_links(machine, table, call)
    check_pair_favorite(machine, table, call)
    clock = 0x2301
    for seconds in (
        0,
        3,
        59,
        3599,
        65535,
        86399,
        86400,
        0x7FFFFFFF,
        0xFFFFFFFC,
        0xFFFFFFFF,
    ):
        for shift in (0, 1, 15, 900, 21599, 21600):
            machine.set_memory_block(clock - 1, b"#####")
            args = struct.pack("<IHH", seconds, shift, clock)
            call(machine, "_day_time", iff=shift & 1, stack_args=args)
            wall = (seconds + 4 * shift) % 86400
            expected = bytes((wall // 3600, wall // 60 % 60, wall % 60))
            assert (
                bytes(machine.memory[clock - 1 : clock + 4]) == b"#" + expected + b"#"
            )
    scratch = 0x5B00
    page_slot = table[
        "_memory_pages"
    ]  # MEMORY_LISTS: the directory's page, from MEMORY_LISTS_AT
    page = machine.memory[page_slot]
    original = machine.sram[page]
    data = bytearray(original)
    for which in range(2):
        begin = 2688 + which * 261 + 4
        keys = [bytes([which + 1] * 7 + [index]) for index in range(32)]
        payload = b"".join(keys)
        data[begin : begin + 256] = payload
        machine.sram[page] = bytes(data)
        args = struct.pack("<BH", which, scratch)
        for index, key in enumerate(keys):
            machine.set_memory_block(scratch, key)
            before = machine.sram_copies
            call(machine, "_memory_find_key", iff=index & 1, stack_args=args)
            assert machine.l == index and machine.sram_copies == before + 1
        for byte in range(8):
            key = bytearray(keys[-1])
            key[byte] ^= 128
            machine.set_memory_block(scratch, key)
            call(machine, "_memory_find_key", stack_args=args)
            assert machine.l == 32
        machine.set_memory_block(scratch, payload)
        call(machine, "_memory_list_matches", iff=1, stack_args=args)
        assert machine.l == 1
        for byte in range(256):
            machine.memory[scratch + byte] ^= 128
            call(machine, "_memory_list_matches", iff=byte & 1, stack_args=args)
            assert machine.l == 0
            machine.memory[scratch + byte] ^= 128
    for which in (2, 255, 0):
        if which == 0:
            machine.memory[page_slot] = 0
        before = machine.sram_copies
        for symbol, default in (("_memory_find_key", 32), ("_memory_list_matches", 0)):
            call(machine, symbol, iff=1, stack_args=struct.pack("<BH", which, scratch))
            assert machine.l == default and machine.sram_copies == before
    machine.memory[page_slot] = page
    machine.sram[page] = original
    assert not machine.paged_in and not machine.page_stack

    slot = 117
    call(machine, "_conversation_init")
    call(machine, "_conversation_open", slot)
    call(machine, "_conversation_draft", slot)
    draft = machine.hl
    call(machine, "_conversation_state", slot)
    state = machine.hl
    for length in (0, 1, 39, 117, 118, 119, 120):
        source = bytes(65 + i % 26 for i in range(length))
        for cursor in (*range(length + 1), 255):
            pos = min(cursor, length)
            for key in (8, 9, 12, 31, 32, 126, 127):
                expected, dest, changed = source, cursor, False
                if key == 8 and pos:
                    dest, changed = pos - 1, True
                elif key == 9 and pos < length:
                    dest, changed = pos + 1, True
                elif key == 12 and pos:
                    expected, dest, changed = (
                        source[: pos - 1] + source[pos:],
                        pos - 1,
                        True,
                    )
                elif 32 <= key <= 126 and length < 118:
                    expected, dest, changed = (
                        source[:pos] + bytes([key]) + source[pos:],
                        pos + 1,
                        True,
                    )
                machine.set_memory_block(draft, source + b"\0")
                machine.set_memory_block(state + 1, bytes([length, cursor]))
                call(
                    machine,
                    "_conversation_edit",
                    iff=key & 1,
                    stack_args=bytes([slot, key]),
                )
                assert machine.l == changed
                assert bytes(machine.memory[state + 1 : state + 3]) == bytes(
                    [len(expected), dest]
                )
                assert (
                    bytes(machine.memory[draft : draft + len(expected) + 1])
                    == expected + b"\0"
                )
    for absent in (0, 127, 128, 255):
        call(machine, "_conversation_edit", stack_args=bytes([absent, 65]))
        assert not machine.l


def check_endpoint_and_nonce(machine, table, call):
    endpoint = bytes.fromhex("c0000201cdab3412")
    machine.set_memory_block(0x2300, endpoint)
    for changed in range(9):
        other = bytearray(endpoint)
        if changed < 8:
            other[changed] ^= 0x80
        machine.set_memory_block(0x2310, other)
        call(
            machine,
            "_same_endpoint",
            iff=changed & 1,
            stack_args=struct.pack("<HH", 0x2300, 0x2310),
        )
        assert machine.l == (changed >= 6)

    def word(state):
        state = state or 1
        state ^= (state << 24) & 0xFFFFFFFF
        state ^= state >> 25
        return (state ^ (state << 3)) & 0xFFFFFFFF

    token = bytes(range(16))
    machine.set_memory_block(table["_links"] + 8, token)
    machine.memory[table["_links"] + 25] = 128
    for slot, entropy in ((127, token), (0, bytes(16))):
        for seed, ticks, port in ((0, 0, 0), (0x12345678, 0xAB32, 0x08EF)):
            machine.set_memory_block(table["_random_state"], struct.pack("<I", seed))
            machine.set_memory_block(table["_ticks"], struct.pack("<H", ticks))
            machine.set_memory_block(
                table["_public_address"] + 4, struct.pack("<H", port)
            )
            state = seed ^ (ticks << 16) ^ port
            for byte in entropy:
                state = word(state ^ byte)
            state = word(state)
            call(machine, "_connection_nonce", slot, iff=slot & 1)
            assert (machine.de << 16 | machine.hl) == (state | 1)
            assert bytes(
                machine.memory[table["_random_state"] : table["_random_state"] + 4]
            ) == struct.pack("<I", state)


def check_links(machine, table, call):
    """The link walks step 31 B: a free link is cleared whole and owned, then found again."""
    links = table["_links"]
    machine.set_memory_block(links, b"\xa5" * 13 * 31)
    machine.memory[links + 24] = 1  # links[0]: live, owned by contact 127
    machine.memory[links + 25] = 128
    machine.memory[links + 31 + 24] = 0  # links[1]: free
    call(machine, "_link_take", 5)
    assert machine.hl == links + 31
    cleared = bytes(25) + b"\6" + bytes(5)  # owner = slot + 1
    assert bytes(machine.memory[links + 31 : links + 62]) == cleared
    assert machine.memory[links + 30] == machine.memory[links + 62] == 0xA5
    call(machine, "_link_at", 5)
    assert machine.hl == links + 31


def check_pair_favorite(machine, table, call):
    """The real PAIR handler resets the favourite byte even when it reuses a live link."""
    call(machine, "_app_init")
    machine.set_memory_block(table["_serial"], b"00000000000000ab\0")
    links = table["_links"]
    machine.set_memory_block(links, bytes(13 * 31))
    machine.memory[links + 25] = 1  # contact 0 already owns this link
    reply = bytearray(90)
    struct.pack_into("<HBB", reply, 0, 200, 2, 0)  # MATCH_REPLY_PAIR
    reply[4:41] = b"00112233-4455-6677-8899-aabbccddeeff\0"
    reply[41:49] = bytes.fromhex("cb00710a18790000")
    reply[49:66] = b"000000000000000a\0"
    reply[66:73] = b"0|Peer\0"
    machine.set_memory_block(0x2500, reply)
    machine.set_memory_block(table["_ticks"], struct.pack("<H", 1000))
    for favorite in (1, 2):
        machine.memory[links + 24] = 2
        machine.memory[links + 30] = favorite
        for symbol, value in (("_action", 2), ("_select_slot", 0), ("_wanted", 0)):
            machine.memory[table[symbol]] = value
        call(machine, "_handle_reply", 0x2500, iff=favorite & 1)
        assert machine.memory[links + 24] == 1 and machine.memory[links + 30] == 0
        assert machine.memory[links + 25] == 1 and machine.memory[table["_pair_slot"]] == 0
        assert bytes(machine.memory[links : links + 8]) == reply[41:49]
        assert bytes(machine.memory[links + 8 : links + 24]) == bytes.fromhex("00112233445566778899aabbccddeeff")
        assert bytes(machine.memory[links + 26 : links + 30]) == struct.pack("<HH", 1000, 975)


def check_stun(machine, table, call):
    """Decode a mapped IPv4 endpoint, including when a padded attribute precedes it."""
    token = bytes.fromhex("2112a44200112233445566778899aabb")
    endpoint = bytes((192, 168, 0, 101))
    port = 16410
    address = bytes(a ^ b for a, b in zip(endpoint, token[:4]))
    value = b"\0\1" + (port ^ 0x2112).to_bytes(2, "big") + address
    mapped = struct.pack(">HH", 0x20, len(value)) + value
    machine.set_memory_block(table["_discovery_request"] + 4, token)

    def decode(packet, length, ok):
        machine.set_memory_block(table["_packet"], packet)
        call(machine, "_parse_stun", length, iff=length & 1)
        assert machine.l == ok
        if ok:
            target = table["_public_address"]
            assert bytes(machine.memory[target : target + 6]) == endpoint + struct.pack(
                "<H", port
            )

    for padding in range(13):
        prefix = struct.pack(">HH", 0x8022, padding) + bytes((padding + 3) & ~3)
        attrs = prefix + mapped
        packet = struct.pack(">HH", 0x101, len(attrs)) + token + attrs
        decode(packet, len(packet), True)
        for length in (0, 19, len(packet) - 1, 148, 256):
            decode(packet, length, False)
        for offset in range(4, 20):
            damaged = bytearray(packet)
            damaged[offset] ^= 128
            decode(damaged, len(damaged), False)
