"""Stack the 48K ROM's IM1 handler ($0038) needs, over every single key and key pair."""
import itertools, sys
sys.path.insert(0, r"C:/dev/OuijaZX/.claude/worktrees/memory-audit-34361e/tools")
import z80
rom = open(r"C:/dev/OuijaZX/build/fusex/1.10.0-fusex-0.8/roms/" + sys.argv[1], "rb").read()
ROWS = [0xFE, 0xFD, 0xFB, 0xF7, 0xEF, 0xDF, 0xBF, 0x7F]
worst = (0, None)
def run(pressed, kstate):
    m = z80.Z80Machine()
    m.set_memory_block(0, rom)
    m.set_memory_block(0x5B00, b"Z" * 0x100)
    m.set_memory_block(0x5D0C, b"Z" * (0x6000 - 0x5D0C))
    m.set_memory_block(0x5C00, kstate)             # KSTATE: both key sets
    m.memory[0x5C09], m.memory[0x5C0A] = 35, 5      # REPDEL, REPPER
    m.iy = 0x5C3A
    def port(addr):
        if addr & 1: return 0xFF
        v = 0x1F
        for r, bits in pressed:
            if not (addr >> 8) & (ROWS[r] ^ 0xFF): v &= ~bits
        return v | 0xE0
    m.set_input_callback(port)
    SP = 0xFF00
    m.set_memory_block(0xFE00, b"\xA5" * 0x100)
    m.set_memory_block(SP, bytes((0x00, 0x90)))     # return to $9000
    m.sp, m.pc = SP, 0x0038
    m.set_breakpoint(0x9000)
    m.ticks_to_stop = 200000
    m.run()
    assert m.pc == 0x9000, hex(m.pc)
    assert bytes(m.memory[0x5B00:0x5C00]) == b"Z" * 0x100, "IM1 wrote the printer buffer"
    assert bytes(m.memory[0x5D0C:0x6000]) == b"Z" * (0x6000 - 0x5D0C), "IM1 wrote below the origin"
    low = min((i for i in range(0x100) if m.memory[0xFE00 + i] != 0xA5), default=0x100)
    return SP - (0xFE00 + low) + 2                   # plus the interrupt's own return address
keys = [(r, 1 << b) for r in range(8) for b in range(5)]
for kstate in (bytes(8), bytes((0xFF, 0, 0, 0, 0xFF, 0, 0, 0)), bytes((0x21, 1, 1, 0x41, 0xFF, 0, 0, 0))):
    for combo in itertools.chain([()], ((k,) for k in keys), itertools.combinations(keys, 2)):
        used = run(combo, kstate)
        if used > worst[0]: worst = (used, (combo, kstate.hex()))
print("IM1 worst stack bytes (including its return address):", worst)
