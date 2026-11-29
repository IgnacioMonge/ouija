/* One receive transcript for the standalone protocol and the cartridge UDP adapter. */
typedef struct { unsigned store_attempts, acks; } ReceiveResult;

static void run_receive_transcript(ReceiveResult (*receive)(uint16_t, const char *, uint8_t))
{
    static const struct {
        uint16_t id;
        const char *text;
        uint8_t storage_ok, store_attempts, acks;
    } steps[] = {
        {20, "FIRST",  0, 1, 0},
        {20, "FIRST",  1, 1, 1},
        {20, "FIRST",  0, 0, 1},
        {19, "OLD",    0, 0, 1},
        {21, "NO\n",   1, 0, 0},
        {21, "SECOND", 1, 1, 1},
    };
    unsigned i;
    for (i = 0; i < sizeof steps / sizeof steps[0]; ++i) {
        ReceiveResult r = receive(steps[i].id, steps[i].text, steps[i].storage_ok);
        assert(r.store_attempts == steps[i].store_attempts && r.acks == steps[i].acks);
    }
}
