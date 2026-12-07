"""Fuzz the linked MATCH parser on the Z80: one hash per reply (rows, result, MatchReply)."""
import hashlib, random, struct, sys
sys.path.insert(0, "tools")
import z80
from test_ui import STACK_TOP, TABLE, call, load_client, stage_client
m = z80.Z80Machine(); load_client(m); m.set_breakpoint(0x1003); stage_client(m); call(m, "_memory_boot")
m.set_memory_block(0x2000, b"{}\0safe\0")
wire = {"data": b"", "at": 0, "hup": 0}
def word(at): return m.memory[at] | m.memory[at + 1] << 8
def poll(): m.hl = 4 if wire["at"] < len(wire["data"]) else wire["hup"]
def recv():
    chunk = wire["data"][wire["at"]:wire["at"] + min(wire["step"], word(m.sp + 4))]
    m.set_memory_block(word(m.sp + 2), chunk); wire["at"] += len(chunk); m.hl = len(chunk)
def ok(): m.hl = 0
stubs = {TABLE["_spxn_poll"]: (poll, 2), TABLE["_spxn_recv"]: (recv, 6), TABLE["_spxn_close"]: (ok, 2),
         TABLE["_spxtls_connect"]: (ok, 2), TABLE["_spxn_send_all"]: (ok, 8)}
for address in stubs: m.set_breakpoint(address)
def run(name, stack_args=b""):
    m.set_memory_block(0x1000, b"\xcd" + TABLE[name].to_bytes(2, "little"))
    m.pc, m.sp = 0x1000, (STACK_TOP - len(stack_args)) & 0xFFFF
    if stack_args: m.set_memory_block(m.sp, stack_args)
    m.ix, m.iy = 0x1234, 0x5678; m.ticks_to_stop = 20_000_000
    while True:
        events = m.run()
        if events & m._TICKS_LIMIT_HIT: raise AssertionError("ticks " + name)
        if events & m._BREAKPOINT_HIT:
            if m.pc == 0x1003: break
            action, drop = stubs[m.pc]; target = word(m.sp); action(); m.sp += drop; m.pc = target
    assert (m.ix, m.iy) == (0x1234, 0x5678), name
    return m.l
# The parser lives in the MATCH overlay: a mutation goes in once the overlay is in its slot.
import re, pathlib
OVL = {n: int(v, 16) for n, v in re.findall(r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)", pathlib.Path("build/ovl_match.map").read_text(), re.M)}
run("_match_api_close")
patched = []
for spec in [a for a in sys.argv[2:] if "," in a]:
    sym, off, val = spec.split(","); m.memory[OVL[sym] + int(off)] = int(val); patched.append((OVL[sym] + int(off), int(val)))
rng = random.Random(20261210)
HEX = "0123456789abcdef"
def pick(*options): return rng.choice(options)
def mostly(good, *bad, p=0.85): return good if rng.random() < p else rng.choice(bad)
def hexrun(n, alphabet=HEX): return "".join(rng.choice(alphabet) for _ in range(n))
def device():
    return mostly(hexrun(16), hexrun(15), hexrun(17), hexrun(16, HEX + "AFg-"), "")
def uuid():
    good = "-".join(hexrun(n) for n in (8, 4, 4, 4, 12))
    return mostly(good, good[:-1], good + "0", good.replace("-", "_", 1), good.upper(), good[:8] + good[9:])
PIECES = ("a", "Z", "0", " ", "_", "|", "~", "\\\"", "\\\\", "\\/", "\\n", "\\t", "\\b", "\\f", "\\r", "\\u0041", "\\u007e",
          "\\u00e9", "\\u0100", "\\u00", "\\uzzzz", "\\x", "{", "}", "[", "]", ",", ":", "\x7f", "\xe9", "\x01", "'")
def name():
    n = pick(1, 3, 8, 12, 22, 23, 23, mostly(5, 0, 24, 40, 130))
    kind = mostly(0, 1, 1, 2, p=0.6)
    return "".join(rng.choice(PIECES if kind == 2 and rng.random() < 0.3 else PIECES[:17] if kind and rng.random() < 0.3 else PIECES[:7])
                   for _ in range(n))
def number():
    return mostly(pick("1", "80", "65535", "65529", "65530", "6553", "6554", "40000"), "0", "65536", "70000", "99999999", "007", "00",
                  "-1", "1.5", "1e5", "1E+2", "1e-", "1.", ".5", "12a", "", "4294967296")
def ip():
    return mostly(pick("192.0.2.42", "1.2.3.4", "255.255.255.255", "0.0.0.0"), "256.1.1.1", "1.2.3", "1.2.3.4.5", "01.2.3.4", "1..2.3",
                  "a.b.c.d", "1.2.3.4 ", "999999.1.1.1")
def junk(depth=0):
    kind = rng.randrange(8 if depth < 5 else 4)
    if kind == 0: return pick("0", "1", "-12", "1.5", "1e5", "1E+2", "65536", number())
    if kind == 1: return '"%s"' % name()
    if kind == 2: return mostly(pick("true", "false", "null"), "nul", "True")
    if kind == 3: return pick("[]", "{}", "[ ]", "{ }", '"]"', '"}{"', '"\\"["')
    if kind < 6: return "[" + ",".join(junk(depth + 1) for _ in range(rng.randrange(1, 4))) + "]"
    return "{" + ",".join('"%s":%s' % (pick("a", "device", "name", "peers", "x y"), junk(depth + 1)) for _ in range(rng.randrange(1, 4))) + "}"
def ws(): return pick("", "", "", " ", "\n", "\t ", "\r\n")
def obj(pairs):
    rng.random() < 0.15 and rng.shuffle(pairs)
    return "{" + ws() + ",".join('%s"%s"%s:%s%s' % (ws(), k, ws(), ws(), v) for k, v in pairs) + ws() + "}"
def address():
    pairs = [("ip", '"%s"' % ip()), ("port", number())]
    if rng.random() < 0.1: pairs.append((pick("x", "ip", "zone"), junk()))
    return obj(pairs)
def row(full):
    pairs = [("device", '"%s"' % device())]
    if rng.random() < 0.85: pairs.append(("name", '"%s"' % name()))
    if full or rng.random() < 0.4: pairs.append(("address", address()))
    if rng.random() < 0.1: pairs.append((pick("extra", "device", "name", "n"), junk()))
    return obj(pairs)
def body():
    kind = rng.randrange(20)
    if kind < 9:
        rows = [row(False) for _ in range(pick(0, 1, 2, 3, 5, 12, 40))]
        pairs = [("peers", "[" + ws() + ("," + ws()).join(rows) + ws() + "]")]
        if rng.random() < 0.15: pairs.append((pick("x", "error", "peers"), junk()))
        if rng.random() < 0.1: pairs.insert(0, ("pre", junk()))
        return obj(pairs)
    if kind < 17:
        pairs = [("connection", '"%s"' % uuid()), ("initiator", mostly('"%s"' % device(), junk())), ("peer", row(True))]
        if rng.random() < 0.2: pairs.append(("x", junk()))
        return obj(pairs)
    if kind < 19: return obj([("error", '"%s"' % name())])
    return junk()
ALPHA = '{}[]",:\\ 0123456789abcdefu-+.eE\tn/'
def mutate(text):
    data = list(text)
    for _ in range(mostly(0, 1, 1, 2, 5, p=0.8)):
        at = rng.randrange(len(data) + 1); act = rng.randrange(3)
        if act == 0 and at < len(data): data[at] = rng.choice(ALPHA)
        elif act == 1 and at < len(data): del data[at]
        else: data.insert(at, rng.choice(ALPHA))
    return "".join(data)
def message(text):
    payload = text.encode("latin-1")
    status = mostly(b"200 OK", b"201 Created", b"409 Conflict", b"500 Oops", b"99 X", b"2000 OK")
    kind = mostly(0, 5, 6, 6, 7, 7, p=0.6)
    wire["hup"] = 0
    if kind < 5: head, data = b"Content-Length: %d\r\n" % len(payload), payload
    elif kind == 5: head, data = b"content-length:  %s\r\n" % pick(b"0", b"70000", b"12x", b"007", b""), payload
    elif kind == 6:
        head, data, at = b"Transfer-Encoding: chunked\r\n", b"", 0
        while at < len(payload):
            n = rng.randrange(1, 200); part = payload[at:at + n]; at += n
            data += b"%x\r\n%s\r\n" % (len(part), part)
        data += pick(b"0\r\n\r\n", b"0\r\n\r\n", b"0\r\n", b"g\r\n\r\n")
    else: head, data, wire["hup"] = b"", payload, 2
    return b"HTTP/1.1 %s\r\n%sX-Any: Thing\r\n\r\n%s" % (status, head, data)
print("start", flush=True)
for case in range(int(sys.argv[1])):
    text = mutate(body())
    run("_match_api_close")
    wire["data"], wire["at"], wire["step"] = message(text), 0, pick(64, 64, 1, 7, 33)
    seen = hashlib.sha256()
    try:
        assert run("_match_api_start", struct.pack("<HHH", 0x2000, 0x2003, 42)) == 0
        rows = idle = 0; result = "stall"
        while idle < 40:
            idle = idle + 1 if wire["at"] >= len(wire["data"]) else 0
            got = run("_match_api_poll")
            if got:
                run("_match_api_reply"); seen.update(bytes([got]) + bytes(m.memory[m.hl:m.hl + 90]))
                if got == 2: rows += 1; idle = 0
                else: result = got; break
    except AssertionError as error:
        result = "assert " + str(error)[:40]
    print(case, len(text), rows, result, seen.hexdigest()[:16], flush=True)
    if "--show" in sys.argv: print(repr(wire["data"][:300]))
for at, val in patched: assert m.memory[at] == val, "the overlay was reloaded over the mutation"
