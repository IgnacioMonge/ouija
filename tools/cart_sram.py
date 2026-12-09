"""The cartridge calls Memoria makes, emulated for the Z80 tests: PAGEIN/PAGEOUT, Page B with
PUSHPAGEB/POPPAGEB, and RESERVEPAGE and FREEPAGE over the firmware's owner table and a dict of
4 KB SRAM pages (docs/memory.md, SpectraNext).

Importing this module replaces z80.Z80Machine for every test that builds a machine after it. Each
entry checks its contract: interrupts disabled, the cartridge paged in, the pair balanced, a
non-zero owner tag. What was at $2000-$2FFF while unpaged (test scratch) comes back unchanged.
While paged in, the machine reads what firmware 1.4 shows there: the RESERVEPAGE and FREEPAGE
vectors, their code and the owner table. The table and the pages outlive a load, as on the
cartridge until it restarts: a test reloads the client on the same machine."""
import z80

PAGEIN, PAGEOUT, SETPAGEB, PUSHPAGEB, POPPAGEB, RESERVEPAGE, FREEPAGE = (
    0x3FF9, 0x007C, 0x3E36, 0x3E87, 0x3E8A, 0x3E9F, 0x3EA2)
WINDOW, PAGE = 0x2000, 4096
# Firmware 1.4 keeps one owner byte per page at $3FD4 for $C1-$D7, 0 when free, and its own
# modules take the first three at boot: 20 pages are left.
OWNERS, TABLE_FIRST, SLOTS = 0x3FD4, 0xC1, 23
FIRST_PAGE, LAST_PAGE = 0xC4, 0xD7
FIRMWARE_TAGS = (0x03, 0x0D, 0xD7)  # a module's flash page or a constant, as the ROM tags them
OTHER = ord("S")                    # another program's tag: the SDK installer's
# The routines behind both vectors in every image from 0.8 to 1.6; 0.8 counts 25 slots.
CODE_AT = 0x0D31
RESERVEPAGE_CODE = bytes.fromhex("061721d43f087ea728052c10f937c908777dd6d4c6c1c9")
FREEPAGE_CODE = bytes.fromhex("21d43fd6c1856f3600c9")
_Base = z80.Z80Machine


class CartMachine(_Base):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.sram = {}
        self.owners = bytearray(FIRMWARE_TAGS) + bytes(SLOTS - len(FIRMWARE_TAGS))
        self.reserve_code = RESERVEPAGE_CODE  # a test swaps in another firmware's routine
        self.frees = []
        self.paged_in = False
        self.page_b = None          # None: the unpaged window, the test's own bytes
        self.page_stack = []
        self.unpaged = None
        self.under_rom = None       # the test's bytes where the firmware shows while paged in
        self.sram_copies = 0
        for address in (PAGEIN, PAGEOUT, SETPAGEB, PUSHPAGEB, POPPAGEB, RESERVEPAGE, FREEPAGE):
            self.set_breakpoint(address)

    def _firmware(self):
        free_at = CODE_AT + len(self.reserve_code)
        vectors = b"\xc3" + CODE_AT.to_bytes(2, "little") + b"\xc3" + free_at.to_bytes(2, "little")
        return ((CODE_AT, self.reserve_code + FREEPAGE_CODE), (RESERVEPAGE, vectors), (OWNERS, bytes(self.owners)))

    def _tag(self, slot, tag):
        self.owners[slot] = tag
        self.memory[OWNERS + slot] = tag

    def leave(self, free):
        """Another program holds every free page but the last `free`."""
        assert not self.paged_in
        empty = [slot for slot, tag in enumerate(self.owners) if not tag]
        for slot in empty[:max(0, len(empty) - free)]:
            self.owners[slot] = OTHER

    def release(self, tag=OTHER):
        """The program with that tag frees its pages, as a power cycle would every page."""
        assert not self.paged_in
        for slot, held in enumerate(self.owners):
            if held == tag:
                self.owners[slot] = 0

    def window(self):
        return bytes(self.memory[WINDOW:WINDOW + PAGE])

    def _map(self, page):
        if self.page_b is None:
            self.unpaged = self.window()
        else:
            self.sram[self.page_b] = self.window()
        self.page_b = page
        self.set_memory_block(WINDOW, self.unpaged if page is None else self.sram.setdefault(page, bytes(PAGE)))

    def _cartridge(self):
        pc = self.pc
        assert not self.iff1, ("cartridge entry with interrupts enabled", hex(pc))
        if pc == PAGEIN:
            assert not self.paged_in, "PAGEIN twice"
            self.paged_in = True
            view = self._firmware()
            self.under_rom = [(at, bytes(self.memory[at:at + len(data)])) for at, data in view]
            for at, data in view:
                self.set_memory_block(at, data)
        elif pc == PAGEOUT:
            assert self.paged_in and not self.page_stack, "PAGEOUT with Page B still pushed"
            assert all(bytes(self.memory[at:at + len(data)]) == data for at, data in self._firmware()), \
                "the client wrote over the firmware's code or table"
            for at, data in self.under_rom:
                self.set_memory_block(at, data)
            self.paged_in = False
        else:
            assert self.paged_in, ("jump-table entry with the cartridge out", hex(pc))
            if pc == PUSHPAGEB:
                slot = self.a - TABLE_FIRST
                assert 0 <= slot < SLOTS and self.owners[slot] and self.a in self.sram, ("unreserved page", self.a)
                self.page_stack.append(self.page_b)
                self._map(self.a)
                self.sram_copies += 1
            elif pc == POPPAGEB:
                assert self.page_stack, "POPPAGEB without PUSHPAGEB"
                self._map(self.page_stack.pop())
            elif pc == SETPAGEB:
                raise AssertionError("Memoria pairs PUSHPAGEB/POPPAGEB; SETPAGEB is not used")
            elif pc == RESERVEPAGE:
                assert self.a, "RESERVEPAGE with a zero owner tag"
                if 0 in self.owners:
                    slot = self.owners.index(0)
                    self._tag(slot, self.a)
                    self.a = TABLE_FIRST + slot
                    self.sram.setdefault(self.a, bytes(PAGE))  # a page keeps what an earlier load left
                    self.f &= 0xFE
                else:
                    self.f |= 1
            elif pc == FREEPAGE:
                slot = self.a - TABLE_FIRST
                assert 0 <= slot < SLOTS, ("FREEPAGE outside the table", self.a)
                self.frees.append(self.a)
                self._tag(slot, 0)
                self.hl = OWNERS + slot   # the ROM leaves both behind
                self.a = self.hl & 0xFF
        target = self.memory[self.sp] | self.memory[self.sp + 1] << 8
        self.sp += 2
        self.pc = target

    def page(self, page):
        """The SRAM page as it stands, whether or not it is mapped now."""
        return self.window() if page == self.page_b else self.sram.get(page, bytes(PAGE))

    def run(self):
        while True:
            events = super().run()
            if events & self._BREAKPOINT_HIT and self.pc in (PAGEIN, PAGEOUT, SETPAGEB, PUSHPAGEB, POPPAGEB, RESERVEPAGE, FREEPAGE):
                self._cartridge()
                if self.ticks_to_stop > 0:
                    continue
            return events


z80.Z80Machine = CartMachine
