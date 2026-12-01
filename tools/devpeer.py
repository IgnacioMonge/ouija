"""Echo contact for testing the client on one LAN, through the public MATCH.

Both ends sit behind the same NAT, and a router without UDP hairpin cannot link
two public addresses (dossier, 2026-11-07). So this host answers STUN itself:
a client built with  tools/build.py --stun HOST_IP --stun-port 3478 --service
ouijazx.dev  advertises its LAN address, and this peer advertises its own. MATCH,
lobby, pairing and OZ1 messaging are the real ones; NAT traversal is not tested.

The peer appears in the lobby as ECHO, links when the client presses Enter on
its row, acknowledges every message and answers "echo: TEXT".
"""

import argparse
import json
import secrets
import socket
import struct
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENDPOINT = "https://match.spectranext.net/match"
COOKIE = 0x2112A442
HEADER = 22
RETRY, KEEPALIVE, GIVE_UP = (
    0.5,
    5.0,
    30.0,
)  # client: COMM_RETRY 25, 'K' every 250, DEADLINE 1500 ticks


def stun_reply(request, address):
    """RFC 5389 binding response with the XOR-MAPPED-ADDRESS the request came from, or None."""
    if (
        len(request) != 20
        or request[:2] != b"\0\1"
        or struct.unpack("!I", request[4:8])[0] != COOKIE
    ):
        return None
    ip = int.from_bytes(socket.inet_aton(address[0]), "big") ^ COOKIE
    value = struct.pack("!BBHI", 0, 1, address[1] ^ (COOKIE >> 16), ip)
    return (
        struct.pack("!HHI12sHH", 0x0101, 12, COOKIE, request[8:20], 0x0020, 8) + value
    )


def oz1(kind, token, ident=0, body=b""):
    return b"OZ1" + kind + token + struct.pack("<H", ident) + body


class Link:
    def __init__(self, endpoint, token):
        self.endpoint, self.token = endpoint, token
        self.seen = self.keepalive = time.monotonic()
        self.next_id, self.outbox, self.echoed = (
            1,
            {},
            set(),
        )  # outbox: id -> (payload, first, last)


class Peer:
    def __init__(self, ip, port, stun_port, service, name):
        self.ip, self.port, self.service, self.name = ip, port, service, name
        self.interval = 2.0  # seconds between advertisements; --count stretches it
        self.state = 0  # presence shown in the lobby: 0 available, 1 away, 2 busy
        self.device = secrets.token_hex(8)
        self.session = secrets.token_bytes(4)
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("0.0.0.0", port))
        self.stun = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.stun.bind(("0.0.0.0", stun_port))
        self.links, self.pairs, self.lock = {}, {}, threading.Lock()
        self.new_instance()

    def new_instance(self):
        self.instance, self.sequence = secrets.token_hex(16), 0

    def log(self, text):
        print(time.strftime("%H:%M:%S"), self.name, text, flush=True)

    # MATCH: advertise every 2 s like the client; complete a PAIR once its link answers.
    def post(self, body):
        self.sequence += 1
        request = urllib.request.Request(
            ENDPOINT,
            json.dumps(body).encode(),
            {
                "Content-Type": "application/json",
                "X-Match-Instance": self.instance,
                "X-Match-Request": str(self.sequence),
                "User-Agent": "OuijaZX-devpeer/1",
            },
        )
        try:
            with urllib.request.urlopen(request, timeout=12) as response:
                return response.status, json.loads(response.read() or b"{}")
        except urllib.error.HTTPError as error:
            return error.code, json.loads(error.read() or b"{}")

    def match_loop(self):
        address = {"ip": self.ip, "port": self.port}
        lobby = None
        while True:
            try:
                with self.lock:
                    done = [c for c, token in self.pairs.items() if token in self.links]
                for connection in done:
                    self.post(
                        {
                            "service": self.service,
                            "device": self.device,
                            "connection": connection,
                            "connected": True,
                            "address": address,
                        }
                    )
                    with self.lock:
                        del self.pairs[connection]
                    self.new_instance()
                    self.log("MATCH pairing completed")
                status, reply = self.post(
                    {
                        "service": self.service,
                        "device": self.device,
                        "name": f"{self.state}|{self.name}",
                        "transport": "udp",
                        "address": address,
                    }
                )
                if "connection" in reply:
                    peer = reply.get("peer", {})
                    token = bytes.fromhex(reply["connection"].replace("-", ""))
                    with self.lock:
                        self.pairs[reply["connection"]] = token
                    self.log(
                        f"MATCH PAIR from {peer.get('name')} at {peer.get('address')}"
                    )
                elif "peers" in reply:
                    names = sorted(p.get("name", "?") for p in reply["peers"])
                    if names != lobby:
                        lobby = names
                        self.log(f"lobby {self.service}: {names or 'empty'}")
                elif status != 200:
                    self.log(f"MATCH HTTP {status} {reply}")
                    if status == 409:
                        self.new_instance()
            except (OSError, ValueError) as error:
                self.log(f"MATCH error: {error}")
            time.sleep(self.interval)

    def stun_loop(self):
        while True:
            request, source = self.stun.recvfrom(2048)
            reply = stun_reply(request, source)
            if reply:
                self.stun.sendto(reply, source)

    def send(self, link, kind, ident=0, body=b""):
        if kind in (b"H", b"R", b"K"):
            body += bytes((self.state,))
        self.udp.sendto(oz1(kind, link.token, ident, body), link.endpoint)

    def receive(self, packet, source):
        if len(packet) < HEADER or packet[:3] != b"OZ1":
            return
        kind, token, ident = (
            packet[3:4],
            packet[4:20],
            struct.unpack("<H", packet[20:22])[0],
        )
        with self.lock:
            link = self.links.get(token)
            if link is None:
                if kind != b"H":
                    return
                # Any client calling us with a fresh pairing token is accepted, like a favourite.
                link = self.links[token] = Link(source, token)
                self.log(f"linked with {source[0]}:{source[1]}")
            if source != link.endpoint:
                return
            link.seen = time.monotonic()
            if kind == b"H":
                self.send(link, b"R")
            elif kind == b"M" and len(packet) > HEADER + 4:
                self.send(link, b"A", ident)
                text = packet[HEADER + 4 :].decode("ascii", "replace")
                key = (packet[HEADER : HEADER + 4], ident)
                if key not in link.echoed:
                    link.echoed.add(key)
                    self.log(f"< {text}")
                    reply = ("echo: " + text)[:120].encode("ascii", "replace")
                    now = time.monotonic()
                    link.outbox[link.next_id] = (self.session + reply, now, now - RETRY)
                    link.next_id += 1
            elif kind == b"A" and link.outbox.pop(ident, None):
                self.log(f"> acknowledged #{ident}")

    def tick(self):
        now = time.monotonic()
        with self.lock:
            for token, link in list(self.links.items()):
                if now - link.seen > GIVE_UP:
                    del self.links[token]
                    self.log(f"link {link.endpoint[0]} timed out")
                    continue
                if now - link.keepalive >= KEEPALIVE:
                    self.send(link, b"K")
                    link.keepalive = now
                for ident, (payload, first, last) in list(link.outbox.items()):
                    if now - first > GIVE_UP:
                        del link.outbox[ident]
                    elif now - last >= RETRY:
                        self.send(link, b"M", ident, payload)
                        link.outbox[ident] = (payload, first, now)

    def run(self):
        self.log(
            f"ECHO {self.device} on {self.ip}:{self.port}, STUN :{self.stun.getsockname()[1]}, "
            f"service {self.service}"
        )
        for loop in (self.match_loop, self.stun_loop):
            threading.Thread(target=loop, daemon=True).start()
        self.udp.settimeout(0.1)
        while True:
            try:
                self.receive(*self.udp.recvfrom(2048))
            except socket.timeout:
                pass
            except (
                ConnectionResetError
            ):  # Windows reports an ICMP port-unreachable here
                pass
            self.tick()


def self_test():
    request = struct.pack("!HHI12s", 1, 0, COOKIE, bytes(range(12)))
    reply = stun_reply(request, ("192.168.0.101", 4660))
    assert reply[20:24] == b"\0\x20\0\x08" and reply[8:20] == bytes(range(12))
    port, ip = struct.unpack("!HI", reply[26:32])
    assert (
        port ^ (COOKIE >> 16) == 4660
        and socket.inet_ntoa((ip ^ COOKIE).to_bytes(4, "big")) == "192.168.0.101"
    )
    assert stun_reply(request[:-1], ("1.2.3.4", 1)) is None
    assert oz1(b"A", bytes(16), 0x1234) == b"OZ1A" + bytes(16) + b"\x34\x12"
    print("PASS: STUN reply and OZ1 header")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--ip", help="LAN IPv4 of this host (default: detected)")
    ap.add_argument("--port", type=int, default=16400, help="peer UDP port")
    ap.add_argument("--stun-port", type=int, default=3478)
    ap.add_argument("--service", default="ouijazx.dev")
    ap.add_argument("--name", default="ECHO")
    ap.add_argument("--count", type=int, default=1,
                    help="contacts NAME01..NAMEnn on consecutive ports, presences mixed")
    ap.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    ip = args.ip
    if not ip:
        sys.path.insert(0, str(args.spectranext / "tools"))
        import dev

        ip = dev.lan_ip(None)
    if args.count == 1:
        return Peer(ip, args.port, args.stun_port, args.service, args.name).run()
    # MATCH answers 503/429 to bursts of about 5 requests/s from one public IP, which the
    # Spectrum under test shares: keep the whole group near 1.5 requests/s, and each one
    # inside the ~41 s presence TTL.
    interval = min(25.0, max(2.0, args.count / 1.5))
    for i in range(args.count):
        # Only the first answers STUN; the rest bind an unused ephemeral port.
        peer = Peer(ip, args.port + i, args.stun_port if i == 0 else 0, args.service, f"{args.name}{i + 1:02d}")
        peer.state = i % 3
        peer.interval = interval
        threading.Thread(target=peer.run, daemon=True).start()
        time.sleep(interval / args.count)  # spread the advertise clocks over MATCH
    threading.Event().wait()


if __name__ == "__main__":
    main()
