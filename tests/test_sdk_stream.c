/* Exercise the staged production SDK against a strict ROM boundary. */
#include "spxn_internal.h"
#include "spxn_rom.h"

#include <assert.h>
#include <stdio.h>

struct spxn_regs spxn_regs;
static struct {
    uint16_t addr, bc, out_bc;
    uint8_t fd, flags, out_a;
} steps[4];
static unsigned queued, consumed;
static const uint8_t ip[4] = {192, 0, 2, 1};
static char buffer[8];

static void expect(uint16_t addr, uint8_t fd, uint16_t bc,
                   uint8_t flags, uint8_t out_a, uint16_t out_bc)
{
    if (queued == consumed) queued = consumed = 0;
    assert(queued < sizeof steps / sizeof steps[0]);
    steps[queued].addr = addr;
    steps[queued].fd = fd;
    steps[queued].bc = bc;
    steps[queued].flags = flags;
    steps[queued].out_a = out_a;
    steps[queued++].out_bc = out_bc;
}

uint8_t spxn_rom_hlcall(uint16_t addr)
{
    unsigned i = consumed++;
    assert(i < queued && steps[i].addr == addr);
    if (addr != ROM_SOCKET) assert(spxn_regs.a == steps[i].fd);
    if (addr == ROM_SOCKET || addr == ROM_CONNECT || addr == ROM_RECV || addr == ROM_SEND)
        assert(spxn_regs.bc == steps[i].bc);
    if (addr == ROM_SOCKET) assert(spxn_regs.de == SPXN_SELECT_TLS);
    spxn_regs.a = steps[i].out_a;
    spxn_regs.bc = steps[i].out_bc;
    return steps[i].flags;
}

int16_t spxn_rom_detect(void) { return 1; }

static int16_t connect_stream(void)
{
    return spxn_internal_connect_offload(ip, 443, SPXN_SELECT_TLS);
}

static void poll_result(uint8_t flags, uint16_t bits, int16_t result)
{
    expect(ROM_POLLFD, 7, 0, flags, 0, bits);
    assert(spxn_poll() == result);
}

int main(void)
{
    unsigned bits;
    assert(spxn_detect() == 1);
    assert(spxn_internal_require_closed() == SPXN_OK);
    assert(spxn_poll() == SPXN_EBADSTATE);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EBADSTATE);
    assert(spxn_send(buffer, sizeof buffer) == SPXN_EBADSTATE);
    spxn_close();

    expect(ROM_SOCKET, 0, SOCK_STREAM, ROM_CARRY, 0, 0);
    assert(connect_stream() == SPXN_EROM);
    assert(spxn_internal_require_closed() == SPXN_OK);
    expect(ROM_SOCKET, 0, SOCK_STREAM, 0, 7, 0);
    expect(ROM_CONNECT, 7, 443, ROM_CARRY, 0, 0);
    expect(ROM_CLOSE, 7, 0, ROM_CARRY, 0, 0);
    assert(connect_stream() == SPXN_EROM);
    spxn_close();

    expect(ROM_SOCKET, 0, SOCK_STREAM, 0, 7, 0);
    expect(ROM_CONNECT, 7, 443, 0, 0, 0);
    assert(connect_stream() == SPXN_OK);
    assert(connect_stream() == SPXN_EBADSTATE);
    assert(spxn_internal_require_closed() == SPXN_EBADSTATE);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);

    /* Preserve every ROM bit except persistent CON; exactly one read per IN. */
    for (bits = 0; bits <= 255; ++bits) {
        poll_result(0, (uint16_t)(0xAB00u | bits), (int16_t)(bits & ~SPXN_POLLCON));
        if (bits & SPXN_POLLIN) {
            assert(spxn_recv(buffer, 0) == 0);
            expect(ROM_RECV, 7, sizeof buffer, 0, 0, 1);
            assert(spxn_recv(buffer, sizeof buffer) == 1);
        }
        assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);
    }
    poll_result(0, SPXN_POLLIN, SPXN_POLLIN);
    poll_result(ROM_ZERO, SPXN_POLLIN, 0);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);
    poll_result(0, SPXN_POLLIN, SPXN_POLLIN);
    poll_result(ROM_CARRY | ROM_ZERO, SPXN_POLLIN, SPXN_EROM);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);
    poll_result(0, SPXN_POLLIN, SPXN_POLLIN);
    poll_result(0, SPXN_POLLCON, 0);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);
    poll_result(0, SPXN_POLLIN, SPXN_POLLIN);
    expect(ROM_RECV, 7, sizeof buffer, ROM_CARRY, 0, 0);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EROM);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);
    poll_result(0, SPXN_POLLIN, SPXN_POLLIN);
    expect(ROM_RECV, 7, sizeof buffer, 0, 0, sizeof buffer + 1);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPROTO);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);

    expect(ROM_SEND, 7, SPXN_SEND_MAX, 0, 0, 3);
    assert(spxn_send(buffer, 3000) == 3);
    poll_result(0, SPXN_POLLIN, SPXN_POLLIN);
    expect(ROM_CLOSE, 7, 0, ROM_CARRY, 0, 0);
    spxn_close();
    spxn_close();
    assert(spxn_poll() == SPXN_EBADSTATE);
    expect(ROM_SOCKET, 0, SOCK_STREAM, 0, 7, 0);
    expect(ROM_CONNECT, 7, 443, 0, 0, 0);
    assert(connect_stream() == SPXN_OK);
    assert(spxn_recv(buffer, sizeof buffer) == SPXN_EPOLLIN);
    expect(ROM_CLOSE, 7, 0, 0, 0, 0);
    spxn_close();
    assert(queued == consumed);
    puts("staged SDK stream: CLOSED/CONNECTED, 256 poll masks, receive grants and closes PASS");
    return 0;
}
