"""Real UDP/MATCH clients for the local FuseX fixture; no message relay.

Ada_lab and Bruno_lab only answer. With --initiate, Carla_lab also opens a pairing to that
device, waits 30 s for it and greets it, so the client sees an incoming request."""
import argparse
import asyncio
import json
from pathlib import Path
import secrets
import socket
import struct
import time
import urllib.error
import urllib.request

ENDPOINT = "https://match.spectranext.net/match"
COOKIE = 0x2112A442

class Peer(asyncio.DatagramProtocol):
    def __init__(self, alias, serial, args, target=None):
        self.alias, self.serial, self.args, self.target = alias, serial, args, target
        self.instance = secrets.token_hex(16)
        self.sequence = 0
        self.links = {}
        self.pair = None
        self.complete = False
        self.queue = asyncio.Queue()
        self.stun_waiter = None
        self.stun_transaction = None
        self.address = None
        self.message_id = 0
        # Sender session nonce in every 'M'; nonzero, one per peer process.
        self.session = secrets.token_bytes(3) + b"\x01"
        self.sent_greeting = set()
        self.received = set()
        self.pending = {}
        self.running = True

    def connection_made(self, transport):
        self.transport = transport

    def datagram_received(self, data, address):
        if self.stun_waiter and data[:2] == b"\x01\x01":
            if len(data) >= 32 and data[4:20] == struct.pack("!I", COOKIE) + self.stun_transaction:
                kind, length, zero, family, port, ip = struct.unpack("!HHBBHI", data[20:32])
                if (kind, length, zero, family) == (0x20, 8, 0, 1):
                    self.address = (socket.inet_ntoa((ip ^ COOKIE).to_bytes(4, "big")), port ^ (COOKIE >> 16))
                    if not self.stun_waiter.done(): self.stun_waiter.set_result(self.address)
            return
        if len(data) < 22 or data[:3] != b"OZ1": return
        token, seq = data[4:20], int.from_bytes(data[20:22], "little")
        link = next((link for link in self.links.values() if link["address"] == address and link["token"] == token), None)
        if not link: return
        kind, payload = chr(data[3]), data[22:]
        link["seen"] = time.monotonic()
        if kind in "HRKP" and len(payload) == 1 and payload[0] <= 2:
            link["ready"] = True
            if kind == "H": self.send(link, "R")
            if self.pair is link: self.complete = True
        elif kind == "M" and seq and 5 <= len(payload) <= 124 and all(32 <= b <= 126 for b in payload[4:]):
            key = payload[:4], seq
            if key not in self.received:
                self.received.add(key)
                print(f"{self.alias}: received {seq} from {link['device']}", flush=True)
            self.send(link, "A", seq)
        elif kind == "A":
            self.pending.pop((token, seq), None)

    def send(self, link, kind, seq=0, text=None):
        payload = self.session + text.encode("ascii") if text is not None else (b"" if kind == "A" else b"\0")
        self.transport.sendto(b"OZ1" + kind.encode() + link["token"] + struct.pack("<H", seq) + payload, link["address"])
        link["sent"] = time.monotonic()

    async def stun(self):
        self.stun_transaction = secrets.token_bytes(12)
        self.stun_waiter = asyncio.get_running_loop().create_future()
        packet = struct.pack("!HHI", 1, 0, COOKIE) + self.stun_transaction
        try:
            for _ in range(3):
                self.transport.sendto(packet, ("127.0.0.1", self.args.stun_port))
                try: return await asyncio.wait_for(asyncio.shield(self.stun_waiter), 1)
                except asyncio.TimeoutError: pass
            raise RuntimeError("local STUN fixture unavailable")
        finally:
            self.stun_waiter = None

    async def post(self, action=None, **fields):
        self.sequence += 1
        body = {"service": self.args.service, "device": self.serial, **fields}
        if action not in ("leave", "cancel"):
            ip, port = await self.stun()
            body["address"] = {"ip": ip, "port": port}
        if action: body[action] = True
        elif not fields: body.update(name="0|" + self.alias, transport="udp")
        encoded = json.dumps(body, separators=(",", ":")).encode("ascii")
        headers = {"Content-Type":"application/json", "X-Match-Instance":self.instance, "X-Match-Request":str(self.sequence)}
        def request():
            req = urllib.request.Request(ENDPOINT, data=encoded, headers=headers)
            for attempt in range(2):
                try:
                    with urllib.request.urlopen(req, timeout=12) as answer: return json.load(answer)
                except urllib.error.HTTPError as error:
                    return {"error":json.load(error).get("error", str(error.code))}
                except (OSError, TimeoutError):
                    if attempt: raise
        return await asyncio.to_thread(request)

    async def pump(self):
        while self.running:
            now = time.monotonic()
            for link in tuple(self.links.values()):
                if now - link["sent"] > (5 if link["ready"] else .5): self.send(link, "K" if link["ready"] else "H")
                if link["ready"] and link["device"] not in self.sent_greeting and link["device"] not in ('2222222222222222', '3333333333333333', '4444444444444444'):
                    self.sent_greeting.add(link["device"])
                    self.message_id += 1
                    text = f"Hi, I am {self.alias}. Direct MATCH link."
                    self.pending[(link["token"], self.message_id)] = [link, self.message_id, text, 0, now]
            for key, item in tuple(self.pending.items()):
                if now - item[4] > 30:
                    self.pending.pop(key, None)
                    continue
                if now - item[3] > .5:
                    self.send(item[0], "M", item[1], item[2]); item[3] = now
            await asyncio.sleep(.1)

    def live(self, device):
        link = self.links.get(device)
        return link is not None and link["ready"] and time.monotonic() - link["seen"] < 60

    def take(self, response):
        if "peer" in response and "connection" in response:
            peer = response["peer"]
            link = {"device":peer["device"], "token":bytes.fromhex(response["connection"].replace("-", "")),
                    "connection":response["connection"], "address":(peer["address"]["ip"], peer["address"]["port"]),
                    "ready":False, "sent":0, "seen":time.monotonic(), "created":time.monotonic()}
            self.links[peer["device"]] = self.pair = link
            if self.target: self.sent_greeting.discard(peer["device"])  # greet again after a rejection
            print(f"{self.alias}: paired with {peer['device']}", flush=True)
        elif "error" in response:
            print(f"{self.alias}: MATCH {response['error']}", flush=True)
            self.instance, self.sequence = secrets.token_hex(16), 0
        else:
            return False
        return True

    async def run(self):
        pump = asyncio.create_task(self.pump())
        try:
            while True:
                if self.complete:
                    await self.post("connected", connection=self.pair["connection"])
                    self.pair, self.complete = None, False
                    self.instance, self.sequence = secrets.token_hex(16), 0
                if self.pair:
                    if time.monotonic() - self.pair["created"] > 30:  # like the client's 30-s link deadline
                        await self.post("cancel", connection=self.pair["connection"])
                        self.pair = None
                        self.instance, self.sequence = secrets.token_hex(16), 0
                    await asyncio.sleep(.25); continue
                response = await self.post()
                if not self.take(response) and self.target and not self.live(self.target) and any(
                        peer.get("device") == self.target for peer in response.get("peers", ())):
                    self.take(await self.post(connect_to=self.target))
                await asyncio.sleep(2)
        finally:
            self.running = False; pump.cancel()
            try: await self.post("leave")
            except Exception: pass
            self.transport.close()

async def run(args):
    loop = asyncio.get_running_loop()
    peers = [Peer("Ada_lab", "2222222222222222", args), Peer("Bruno_lab", "3333333333333333", args)]
    if args.initiate: peers.append(Peer("Carla_lab", "4444444444444444", args, args.initiate))
    for peer in peers: await loop.create_datagram_endpoint(lambda p=peer:p, local_addr=("127.0.0.1", 0))
    await asyncio.gather(*(peer.run() for peer in peers))

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--service", required=True)
    p.add_argument("--stun-port", type=int, default=19302)
    p.add_argument("--initiate", metavar="DEVICE", help="Carla_lab opens a pairing to this device")
    try: asyncio.run(run(p.parse_args()))
    except KeyboardInterrupt: pass
