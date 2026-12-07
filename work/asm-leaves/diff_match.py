"""Fuzz the linked MATCH client on the Z80: requests, HTTP framing, JSON and transport faults.
One line per case: rows delivered, polls taken, result, two polls after it, a hash of every MatchReply seen, and the
calls that reached the SDK (t: TLS connect, s: bytes sent and their hash, c: close)."""
import hashlib, random, struct, sys
sys.path.insert(0, "tools")
import z80
from test_ui import STACK_TOP, TABLE, call, load_client, stage_client
m = z80.Z80Machine(); load_client(m); m.set_breakpoint(0x1003); stage_client(m); call(m, "_memory_boot")
JSON, INSTANCE = 0x4000, 0x4800  # request text outside the client: the display file, which MATCH never touches
wire = {"data": b"", "at": 0, "hup": 0, "step": 64, "boot": None, "fault": "", "where": 0, "code": 128,
        "connect": 0, "sendfail": 0, "log": []}
def word(at): return m.memory[at] | m.memory[at + 1] << 8
def poll():
    at, left = wire["at"], wire["at"] < len(wire["data"])
    if wire["boot"] is not None: m.hl = wire["boot"]  # the poll that start() makes on a kept stream
    elif wire["fault"] == "nval" and at >= wire["where"]: m.hl = wire["code"]
    elif wire["fault"] == "cut" and at >= wire["where"]: m.hl = 2
    elif left: m.hl = 6 if wire["fault"] == "both" and at >= wire["where"] else 4
    else: m.hl = wire["hup"]
def recv():
    if wire["fault"] in ("neg", "zero") and wire["at"] >= wire["where"]:
        m.hl = 0xFFFB if wire["fault"] == "neg" else 0; wire["fault"] = ""; return
    chunk = wire["data"][wire["at"]:wire["at"] + min(wire["step"], word(m.sp + 4))]
    m.set_memory_block(word(m.sp + 2), chunk); wire["at"] += len(chunk); m.hl = len(chunk)
def close(): wire["log"].append("c"); m.hl = 0
def connect():
    name = bytes(m.memory[m.hl:m.hl + 40]).split(b"\0")[0].decode("latin-1")
    wire["log"].append("t" + name[:5]); m.hl = wire["connect"]
def send():
    data = bytes(m.memory[a & 0xFFFF] for a in range(word(m.sp + 2), word(m.sp + 2) + word(m.sp + 4)))
    wire["log"].append("s%d:%s:%d" % (len(data), hashlib.sha256(data).hexdigest()[:8], word(m.sp + 6)))
    wire["sendfail"] -= 1; m.hl = 0xFFFF if wire["sendfail"] == 0 else 0
stubs = {TABLE["_spxn_poll"]: (poll, 2), TABLE["_spxn_recv"]: (recv, 6), TABLE["_spxn_close"]: (close, 2),
         TABLE["_spxtls_connect"]: (connect, 2), TABLE["_spxn_send_all"]: (send, 8)}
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
                  "-1", "1.5", "1e5", "1E+2", "1e-", "1e-5", "2E-3", "1e+-5", "1e-+5", "1.", ".5", "12a", "", "4294967296")
def ip():
    return mostly(pick("192.0.2.42", "1.2.3.4", "255.255.255.255", "0.0.0.0"), "256.1.1.1", "1.2.3", "1.2.3.4.5", "01.2.3.4", "1..2.3",
                  "a.b.c.d", "1.2.3.4 ", "999999.1.1.1")
def junk(depth=0):
    kind = rng.randrange(8 if depth < 5 else 4)
    if kind == 0: return pick("0", "1", "-12", "1.5", "1e5", "1E+2", "1e-5", "2.5E-3", "1e+-5", "65536", number())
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
def header_line():
    kind = rng.randrange(17) if rng.random() < 0.3 else pick(0, 1, 6, 17, 17)
    if kind < 4: return b"Connection: %s\r\n" % pick(b"keep-alive", b"keep-alive", b"Keep-Alive", b"close", b"keep-alive ", b"", b"keep-aliv")
    if kind < 6: return b"connection:%s\r\n" % pick(b"keep-alive", b"close", b"\tkeep-alive")
    if kind < 9: return b"X-Long: " + b"a" * pick(60, 117, 118, 119, 120, 130) + b"\r\n"
    if kind < 11: return pick(b"NoColon\r\n", b": empty\r\n", b" lead: x\r\n", b"\tlead: x\r\n", b"X\x01: y\r\n", b"X: \xe9\r\n")
    if kind < 13: return pick(b"X:\ty\r\n", b"X: y\rZ\r\n", b"X: y\n", b"x:\r\n", b"A:B:C\r\n", b"X-Upper: ABCxyz[]@`\r\n")
    if kind < 15: return b"Content-Length: %s\r\n" % pick(b"5", b"0", b"12 ", b"12;", b" 12", b"1e1", b"65535", b"65536", b"00")
    if kind < 17: return b"Transfer-Encoding: %s\r\n" % pick(b"chunked", b"gzip", b"chunked ", b"chunked, x", b"CHUNKED", b"chunke")
    return b"X-Any: Thing\r\n"
def message(text):
    payload = text.encode("latin-1")
    status = mostly(b"200 OK", b"201 Created", b"409 Conflict", b"500 Oops", b"99 X", b"2000 OK", b"204 No Content", b"204",
                    b"200", b"199 X", b"599 X", b"600 X", b"2x0 OK", b"200OK", b" 200 OK")
    version = mostly(b"HTTP/1.1 ", b"HTTP/1.0 ", b"HTTP/1.0 ", b"HTTP/1.2 ", b"http/1.1 ", b"HTTP/1.1", b"HTTP/2 ", p=0.9)
    kind = mostly(0, 5, 6, 6, 7, 7, p=0.6)
    wire["hup"] = 0
    if kind < 5: head, data = b"Content-Length: %d\r\n" % len(payload), payload
    elif kind == 5: head, data = b"content-length:  %s\r\n" % pick(b"0", b"70000", b"12x", b"007", b""), payload
    elif kind == 6:
        head, data, at = b"Transfer-Encoding: chunked\r\n", b"", 0
        while at < len(payload):
            n = rng.randrange(1, 200); part = payload[at:at + n]; at += n
            size = mostly(b"%x" % len(part), b"%X" % len(part), b"%x;ext=1" % len(part), b"%x ; e" % len(part), b"0%x" % len(part),
                          b"%x " % len(part), b"8000", b"7fff", b"ffff", b"1%04x" % len(part), b"", b";", p=0.985)
            data += b"%s\r\n%s%s\r\n" % (size, part, mostly(b"", b"X", b" ", p=0.995))
        data += mostly(b"0\r\n\r\n", b"0\r\n", b"g\r\n\r\n", b"0\r\nX-Trailer: 1\r\n\r\n", b"0;x\r\n\r\n", b"00\r\n\r\n",
                     b"0\r\nBad Trailer\r\n\r\n", p=0.75)
    else: head, data, wire["hup"] = b"", payload, 2
    extra = b"".join(header_line() for _ in range(mostly(0, 1, 1, 2, 4, p=0.6)))
    if rng.random() < 0.004: extra += (b"X-Fill: " + b"b" * 100 + b"\r\n") * pick(72, 73, 74, 75)
    if rng.random() < 0.3: head, extra = extra, head
    tail = mostly(b"", b"X", b"\r\n", b"HTTP/1.1 200 OK\r\n", p=0.97)
    if rng.random() < 0.03: wire["hup"] = 2
    return b"%s%s\r\n%s%sX-Any: Thing\r\n\r\n%s%s" % (version, status, head, extra, data, tail)
def request():
    """The three arguments of match_api_start and where its JSON lives."""
    kind = rng.randrange(20)
    if kind < 13:  # the client's own way: built in the request buffer, at the end of the HTTP buffer
        run("_match_api_request_buffer"); json = m.hl
        text = b"{" + bytes(rng.randrange(32, 127) for _ in range(pick(0, 1, 40, 150, 189))) + b"}"
    else:
        json, text = JSON, bytes(rng.randrange(32, 127) for _ in range(mostly(pick(0, 2, 100, 230, 260, 300, 1536), 1537, 1600, p=0.9)))
    m.set_memory_block(json, text + b"\0")
    if kind == 19 and rng.random() < 0.3: json = 0
    name = mostly(pick("safe", "safe", "a" * 64, "A-z_09", "-"), "a" * 65, "", "a b", "x.y", "\xe9", "ok!", "Z" * 63 + "~", p=0.97)
    m.set_memory_block(INSTANCE, name.encode("latin-1") + b"\0")
    return struct.pack("<HHH", json, INSTANCE, pick(0, 1, 42, 9999, 10000, 65535, rng.randrange(65536)))
print("start", flush=True)
def reply(seen, got):
    run("_match_api_reply"); seen.update(bytes([got]) + bytes(m.memory[m.hl:m.hl + 90]))
for case in range(int(sys.argv[1])):
    text = mutate(body())
    if rng.random() < 0.5: run("_match_api_close")  # otherwise the stream and the state of the last case stay
    args = request()
    data = message(text)
    fault = mostly("", "nval", "nval", "cut", "cut", "both", "neg", "zero", p=0.88)
    wire.update(data=data, at=0, step=pick(64, 64, 1, 7, 33), log=[], fault=fault, where=rng.randrange(len(data) + 1),
                code=pick(128, 0xFFFE, 0x84, 0x86), boot=pick(0, 0, 0, 2, 4, 128), connect=mostly(0, 0xFFFF, 0xFFFA, p=0.99),
                sendfail=mostly(0, 1, 2, p=0.985))
    seen = hashlib.sha256(); polls = 0
    try:
        got = run("_match_api_start", args)
        wire["boot"] = None
        rows = idle = polls = 0; result = "stall"; patience = 1600 if rng.random() < 0.02 else 40
        if got: result = "start %d" % got; reply(seen, got)
        while not got and idle < patience:
            idle = idle + 1 if wire["at"] >= len(wire["data"]) else 0
            got = run("_match_api_poll"); polls += 1
            if got:
                reply(seen, got)
                if got == 2: rows += 1; idle = got = 0
                else: result = got
        after = [run("_match_api_poll") for _ in range(2)]
        reply(seen, after[1])
        result = "%s %d %d" % (result, after[0], after[1])
    except AssertionError as error:
        result = "assert " + str(error)[:40]
    print(case, len(text), rows, polls, result, seen.hexdigest()[:16], " ".join(wire["log"]), flush=True)
    if "--show" in sys.argv: print(repr(wire["data"][:300]))
for at, val in patched: assert m.memory[at] == val, "the overlay was reloaded over the mutation"
