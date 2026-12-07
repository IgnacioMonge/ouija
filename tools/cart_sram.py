"""The cartridge calls Memoria makes, emulated for the Z80 tests: PAGEIN/PAGEOUT, Page B with
PUSHPAGEB/POPPAGEB, and RESERVEPAGE, over a dict of 4 KB SRAM pages (docs/memory.md, SpectraNext).

Importing this module replaces z80.Z80Machine for every test that builds a machine after it. Each
entry checks its contract: interrupts disabled, the cartridge paged in, the pair balanced, a
non-zero owner tag. What was at $2000-$2FFF while unpaged (test scratch) comes back unchanged."""
import z80

PAGEIN, PAGEOUT, SETPAGEB, PUSHPAGEB, POPPAGEB, RESERVEPAGE = 0x3FF9, 0x007C, 0x3E36, 0x3E87, 0x3E8A, 0x3E9F
WINDOW, PAGE = 0x2000, 4096
# Firmware 1.4 hands out $C1-$D7 and its own modules take the first three at boot: 20 pages are left.
FIRST_PAGE, LAST_PAGE = 0xC4, 0xD7
_Base = z80.Z80Machine


class CartMachine(_Base):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.sram = {}
        self.next_page = FIRST_PAGE
        self.paged_in = False
        self.page_b = None          # None: the unpaged window, the test's own bytes
        self.page_stack = []
        self.unpaged = None
        self.sram_copies = 0
        for address in (PAGEIN, PAGEOUT, SETPAGEB, PUSHPAGEB, POPPAGEB, RESERVEPAGE):
            self.set_breakpoint(address)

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
        elif pc == PAGEOUT:
            assert self.paged_in and not self.page_stack, "PAGEOUT with Page B still pushed"
            self.paged_in = False
        else:
            assert self.paged_in, ("jump-table entry with the cartridge out", hex(pc))
            if pc == PUSHPAGEB:
                assert FIRST_PAGE <= self.a <= LAST_PAGE and self.a in self.sram, ("unreserved page", self.a)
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
                if self.next_page > LAST_PAGE:
                    self.f |= 1
                else:
                    self.sram[self.next_page] = bytes(PAGE)
                    self.a = self.next_page
                    self.next_page += 1
                    self.f &= 0xFE
        target = self.memory[self.sp] | self.memory[self.sp + 1] << 8
        self.sp += 2
        self.pc = target

    def page(self, page):
        """The SRAM page as it stands, whether or not it is mapped now."""
        return self.window() if page == self.page_b else self.sram.get(page, bytes(PAGE))

    def run(self):
        while True:
            events = super().run()
            if events & self._BREAKPOINT_HIT and self.pc in (PAGEIN, PAGEOUT, SETPAGEB, PUSHPAGEB, POPPAGEB, RESERVEPAGE):
                self._cartridge()
                if self.ticks_to_stop > 0:
                    continue
            return events


z80.Z80Machine = CartMachine
