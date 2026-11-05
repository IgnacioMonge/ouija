"""Probe public MATCH with synthetic identities and persistent ordinary UDP.

Uses an explicit loopback STUN fixture: this proves the API lifecycle, not NAT
traversal, firmware, identity authentication, encryption, or message reliability.
"""

import argparse
import hashlib
import json
import queue
import secrets
import select
import socket
import struct
import threading
import time
import urllib.error
import urllib.request
from datetime import datetime, timezone
from pathlib import Path


ENDPOINT = "https://match.spectranext.net/match"
COOKIE = 0x2112A442


def stun_reply(transaction, address):
    ip = int.from_bytes(socket.inet_aton(address[0]), "big") ^ COOKIE
    value = struct.pack("!BBHI", 0, 1, address[1] ^ (COOKIE >> 16), ip)
    return struct.pack("!HHI12sHH", 0x0101, 12, COOKIE, transaction, 0x0020, 8) + value


def stun_address(packet, transaction):
    if len(packet) < 20:
        raise ValueError("short STUN header")
    kind, length, cookie, received = struct.unpack("!HHI12s", packet[:20])
    if kind != 0x0101 or cookie != COOKIE or received != transaction:
        raise ValueError("invalid STUN response identity")
    if len(packet) != 20 + length or length % 4:
        raise ValueError("invalid STUN response length")
    offset = 20
    while offset + 4 <= len(packet):
        kind, size = struct.unpack("!HH", packet[offset:offset + 4])
        offset += 4
        if offset + size > len(packet):
            raise ValueError("truncated STUN attribute")
        if kind == 0x0020:
            if size != 8:
                raise ValueError("invalid IPv4 XOR-MAPPED-ADDRESS length")
            reserved, family, port, ip = struct.unpack("!BBHI", packet[offset:offset + size])
            if reserved != 0 or family != 1:
                raise ValueError("unsupported STUN address family")
            return socket.inet_ntoa((ip ^ COOKIE).to_bytes(4, "big")), port ^ (COOKIE >> 16)
        offset += (size + 3) & ~3
    raise ValueError("missing XOR-MAPPED-ADDRESS")


class Client:
    def __init__(self, name):
        self.name = name
        self.device = "probe-" + secrets.token_hex(8)
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", 0))
        self.address = self.udp.getsockname()
        self.responses = queue.Queue()
        self.used = False
        self.new_instance()

    def new_instance(self):
        self.instance = secrets.token_hex(16)
        self.sequence = 0


class DatagramHarness:
    def __init__(self):
        self.clients = [Client(name) for name in "ABC"]
        self.fixture = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.fixture.bind(("127.0.0.1", 0))
        self.tag = secrets.token_bytes(8)
        self.links = []
        self.received = {a + b: 0 for a in "ABC" for b in "ABC" if a != b}
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self.pump, daemon=True)
        self.thread.start()

    def pump(self):
        sockets = [self.fixture] + [c.udp for c in self.clients]
        next_send = 0
        sequence = 0
        while not self.stop.is_set():
            if time.monotonic() >= next_send:
                for a, b in tuple(self.links):
                    for source, target in ((a, b), (b, a)):
                        payload = b"OUJ1" + self.tag + bytes((source, target)) + struct.pack("!I", sequence)
                        self.clients[source].udp.sendto(payload, self.clients[target].address)
                sequence += 1
                next_send = time.monotonic() + 0.1
            for udp in select.select(sockets, [], [], 0.02)[0]:
                packet, source = udp.recvfrom(2048)
                if udp is self.fixture:
                    if len(packet) == 20 and packet[:8] == struct.pack("!HHI", 1, 0, COOKIE):
                        udp.sendto(stun_reply(packet[8:20], source), source)
                    continue
                target = sockets.index(udp) - 1
                if source == self.fixture.getsockname():
                    self.clients[target].responses.put(packet)
                elif len(packet) == 18 and packet[:12] == b"OUJ1" + self.tag:
                    origin, destination = packet[12:14]
                    if origin < 3 and destination == target and source == self.clients[origin].address:
                        self.received["ABC"[origin] + "ABC"[target]] += 1

    def discover(self, client):
        transaction = secrets.token_bytes(12)
        request = struct.pack("!HHI12s", 1, 0, COOKIE, transaction)
        client.udp.sendto(request, self.fixture.getsockname())
        address = stun_address(client.responses.get(timeout=2), transaction)
        if address != client.address or client.udp.getsockname() != client.address:
            raise RuntimeError("STUN did not discover the persistent application socket")
        return {"ip": address[0], "port": address[1]}

    def link(self, a, b):
        self.links.append(("ABC".index(a), "ABC".index(b)))
        self.wait_traffic(a, b, dict(self.received))

    def wait_traffic(self, a, b, before):
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            if self.received[a + b] > before[a + b] and self.received[b + a] > before[b + a]:
                return
            time.sleep(0.02)
        raise RuntimeError("persistent UDP traffic stopped for " + a + b)

    def close(self):
        self.stop.set()
        self.thread.join(timeout=2)
        for client in self.clients:
            client.udp.close()
        self.fixture.close()


class PublicApi:
    def __init__(self, harness, proof):
        self.harness = harness
        self.proof = proof
        self.service = "ouijazx.verify." + secrets.token_hex(6)
        self.last_request = 0

    def request(self, url, body=None, headers=None):
        data = None if body is None else json.dumps(body, separators=(",", ":")).encode("ascii")
        for attempt in range(2):
            time.sleep(max(0, 1.1 - (time.monotonic() - self.last_request)))
            self.last_request = time.monotonic()
            request = urllib.request.Request(url, data=data, headers=headers or {})
            try:
                with urllib.request.urlopen(request, timeout=12) as response:
                    status, raw = response.status, response.read(16385)
                break
            except urllib.error.HTTPError as error:
                status, raw = error.code, error.read(16385)
                break
            except (urllib.error.URLError, TimeoutError, OSError):
                if attempt:
                    raise
        if len(raw) > 16384:
            raise RuntimeError("API response exceeded probe limit")
        try:
            decoded = json.loads(raw)
        except (ValueError, UnicodeError):
            raise RuntimeError("API returned non-JSON HTTP " + str(status)) from None
        if not isinstance(decoded, dict):
            raise RuntimeError("API response is not an object")
        return status, decoded

    def post(self, client, action=None, **fields):
        client.sequence += 1
        body = {"service": self.service, "device": client.device, **fields}
        if action not in ("leave", "cancel"):
            body["address"] = self.harness.discover(client)
        if action:
            body[action] = True
        elif not fields:
            body.update(name="Ouija probe " + client.name, transport="udp")
        client.used = True
        status, response = self.request(ENDPOINT, body, {
            "Content-Type": "application/json", "X-Match-Instance": client.instance,
            "X-Match-Request": str(client.sequence), "User-Agent": "OuijaZX-contract-probe/1",
        })
        self.proof["requests"].append({
            "client": client.name, "instance": client.instance, "sequence": client.sequence,
            "action": action or ("connect_to" if "connect_to" in fields else "advertise"),
            "status": status, "response": response, "udp_received": dict(self.harness.received),
        })
        if status != 200 or "error" in response:
            raise RuntimeError(f"{client.name} {action or 'advertise/select'}: HTTP {status} {response}")
        return response

    def advertise(self, client):
        response = self.post(client)
        peers = response.get("peers")
        if not isinstance(peers, list) or any(not isinstance(peer, dict) for peer in peers):
            raise RuntimeError("expected available peer list for " + client.name)
        known = {c.device for c in self.harness.clients if c is not client}
        ids = [peer.get("device") for peer in peers]
        if any(device not in known for device in ids) or len(set(ids)) != len(ids):
            raise RuntimeError("unexpected or duplicate peer in exclusive test namespace")
        return set(ids)

    def pair(self, a, b):
        before = dict(self.harness.received)
        response = self.post(a, connect_to=b.device)
        connection = response.get("connection")
        if not isinstance(connection, str) or response.get("peer", {}).get("device") != b.device:
            raise RuntimeError("invalid outgoing pairing")
        incoming = self.post(b)
        if incoming.get("connection") != connection or incoming.get("peer", {}).get("device") != a.device:
            raise RuntimeError("incoming pairing differs")
        for reply, peer in ((response, b), (incoming, a)):
            if reply["peer"].get("address") != {"ip": peer.address[0], "port": peer.address[1]}:
                raise RuntimeError("API changed the advertised endpoint")
        self.harness.link(a.name, b.name)
        for client in (a, b):
            if self.post(client, "connected", connection=connection) != {}:
                raise RuntimeError("completion was not acknowledged")
        for client in (a, b):
            client.new_instance()
            self.advertise(client)
        if a.name + b.name != "AB":
            self.harness.wait_traffic("A", "B", before)


def self_test():
    transaction = bytes(range(12))
    address = ("127.0.0.1", 49152)
    valid = stun_reply(transaction, address)
    assert stun_address(valid, transaction) == address
    for packet, expected in ((valid[:-1], transaction), (valid, b"x" * 12), (b"", transaction)):
        try:
            stun_address(packet, expected)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid STUN response accepted")
    harness = DatagramHarness()
    try:
        for client in harness.clients:
            assert harness.discover(client) == {"ip": client.address[0], "port": client.address[1]}
        harness.link("A", "B")
        before = dict(harness.received)
        harness.link("A", "C")
        harness.wait_traffic("A", "B", before)
        harness.link("B", "C")
    finally:
        harness.close()
    print("PASS: STUN parser, same-socket fixture and three-client UDP continuity")


def live_probe():
    proof = {
        "time_utc": datetime.now(timezone.utc).isoformat(), "status": "FAIL",
        "source_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        "endpoint": ENDPOINT, "stun": "explicit RFC5389 loopback fixture; NOT public NAT proof",
        "requests": [], "cleanup": [],
    }
    harness = DatagramHarness()
    api = PublicApi(harness, proof)
    proof["service"] = api.service
    proof["devices"] = {c.name: c.device for c in harness.clients}
    try:
        status, health = api.request("https://match.spectranext.net/health")
        proof["health"] = {"status": status, "response": health}
        if status != 200 or health.get("ok") is not True:
            raise RuntimeError("public MATCH health failed")
        for client in harness.clients:
            api.advertise(client)
        a, b, c = harness.clients
        api.pair(a, b)
        api.pair(a, c)
        api.pair(b, c)
        for client in harness.clients:
            expected = {other.device for other in harness.clients if other is not client}
            if api.advertise(client) != expected:
                raise RuntimeError("not all three clients reappeared in the available lists")
            if client.udp.getsockname() != client.address:
                raise RuntimeError("application UDP endpoint changed")
        proof["udp_received"] = dict(harness.received)
        proof["status"] = "PASS"
    except Exception as error:
        proof["error"] = f"{type(error).__name__}: {error}"
    finally:
        for client in harness.clients:
            if client.used:
                try:
                    response = api.post(client, "leave")
                    if response != {}:
                        raise RuntimeError("unexpected leave acknowledgement")
                    proof["cleanup"].append({"client": client.name, "status": "left"})
                except Exception as error:
                    proof["cleanup"].append({"client": client.name, "error": str(error)})
                    proof["status"] = "FAIL"
        harness.close()
    output = Path(__file__).resolve().parent.parent / "build" / "match-probe.json"
    output.parent.mkdir(exist_ok=True)
    output.write_text(json.dumps(proof, indent=2) + "\n", encoding="utf-8")
    print(proof["status"] + ": public MATCH lifecycle with explicit local UDP/STUN fixture")
    if "error" in proof:
        print(proof["error"])
    print("Evidence: " + str(output))
    print("Public NAT and Spectranext firmware/hardware: UNVERIFIED")
    return 0 if proof["status"] == "PASS" else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true", help="local checks only; no public API calls")
    args = parser.parse_args()
    if args.self_test:
        self_test()
    else:
        raise SystemExit(live_probe())
