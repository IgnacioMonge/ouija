"""Test crowd for one LAN: tools/devpeer.py contacts, each with its own behaviour.

ECHO      answers STUN (UDP 3478) and every message with "echo: TEXT".
CHARLA    echoes and, once linked, writes a line of its own every 25 s.
LLAMA     echoes and every 60 s asks the selected device for a chat (--call-device).
          Without a serial it calls the first device outside the crowd.
RECHAZA   rejects every link with 'X'.
MUDO      takes the MATCH pairing but never answers on UDP: the client times out.
SINACK    links but never acknowledges a message.
INTERMIT  leaves the lobby for 60 s every 60 s.
ESTADO    echoes and cycles available, away and busy every 15 s.
ADIOS     echoes and hangs up ('Q' twice) 40 s after each link.

The client must be the LAN build (tools/build.py --stun HOST_IP --stun-port 3478
--service ouijazx.dev), as for devpeer. ECHO takes devpeer's ports: run one or the other.
"""

import argparse
import re
import secrets
import socket
import struct
import sys
import threading
import time
from pathlib import Path

import devpeer as D

ROOT = Path(__file__).resolve().parents[1]
KINDS = (
    "ECHO",
    "CHARLA",
    "LLAMA",
    "RECHAZA",
    "MUDO",
    "SINACK",
    "INTERMIT",
    "ESTADO",
    "ADIOS",
)
PHRASES = (
    "Hola! Te escribo desde el banco de pruebas.",
    "Linea corta.",
    "Esta es una linea larga para comprobar el ajuste del texto en el panel de chat del "
    "Spectrum, cerca de 120 car.",
    "Sigues ahi?",
    "1234567890 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~",
    "Ultimo mensaje de la ronda; vuelvo a empezar.",
)
CROWD = set()  # devices of this process: LLAMA calls only the others
PRINT = threading.Lock()


def shown(name):
    """MATCH names carry the presence prefix "N|"."""
    return name.split("|", 1)[-1] if name else name


def call_target(peers, serial):
    for peer in peers:
        device = peer.get("device")
        if (
            device
            and device not in CROWD
            and (serial is None or device.lower() == serial)
        ):
            return peer
    return None


class Bot(D.Peer):
    def __init__(self, ip, port, stun_port, service, kind, call_device=None):
        super().__init__(ip, port, stun_port, service, kind)
        self.kind = kind
        self.online, self.release, self.said = True, False, 0
        self.phase_at = time.monotonic()
        self.mute_until = 0.0
        self.linked_at, self.chat_at = {}, {}
        self.call_device = call_device
        CROWD.add(self.device)

    def log(self, text):
        line = f"{time.strftime('%H:%M:%S')} {self.name} {text}\n"
        with PRINT:  # one write per line: nine threads share stdout
            sys.stdout.write(line)
            sys.stdout.flush()

    def address(self):
        return {"ip": self.ip, "port": self.port}

    def match_loop(self):
        lobby, target, next_call = None, None, time.monotonic() + 30
        while True:
            try:
                now = time.monotonic()
                if self.kind == "INTERMIT" and now - self.phase_at >= 60:
                    self.phase_at, self.online = now, not self.online
                    if self.online:
                        self.log("back in the lobby")
                    else:
                        self.post(
                            {
                                "service": self.service,
                                "device": self.device,
                                "leave": True,
                            }
                        )
                        self.new_instance()
                        self.log("leaves the lobby for 60 s")
                if self.kind == "ESTADO" and now - self.phase_at >= 15:
                    self.phase_at, self.state = now, (self.state + 1) % 3
                    self.log("presence " + ("available", "away", "busy")[self.state])
                if self.kind == "MUDO" and self.mute_until and now >= self.mute_until:
                    self.mute_until, self.release = 0.0, True
                if self.release:  # a new instance releases the pairing at MATCH
                    self.release = False
                    with self.lock:
                        self.pairs.clear()
                    self.new_instance()
                if not self.online:
                    time.sleep(self.interval)
                    continue
                with self.lock:
                    done = [c for c, token in self.pairs.items() if token in self.links]
                for connection in done:
                    self.post(
                        {
                            "service": self.service,
                            "device": self.device,
                            "connection": connection,
                            "connected": True,
                            "address": self.address(),
                        }
                    )
                    with self.lock:
                        del self.pairs[connection]
                    self.new_instance()
                    self.log("MATCH pairing completed")
                body = {
                    "service": self.service,
                    "device": self.device,
                    "name": f"{self.state}|{self.name}",
                    "transport": "udp",
                    "address": self.address(),
                }
                with self.lock:
                    idle = not self.links and not self.pairs
                if self.kind == "LLAMA" and target and idle and now >= next_call:
                    body = {
                        "service": self.service,
                        "device": self.device,
                        "connect_to": target["device"],
                        "address": self.address(),
                    }
                    next_call = now + 60
                    self.log(f"asks {shown(target.get('name'))} for a chat")
                status, reply = self.post(body)
                if "connection" in reply:
                    peer = reply.get("peer", {})
                    token = bytes.fromhex(reply["connection"].replace("-", ""))
                    with self.lock:
                        fresh = reply["connection"] not in self.pairs
                        self.pairs[reply["connection"]] = token
                    if fresh:
                        self.log(
                            f"MATCH PAIR with {shown(peer.get('name'))} at {peer.get('address')}"
                        )
                    if self.kind == "MUDO" and not self.mute_until:
                        self.mute_until = (
                            now + 35
                        )  # past the client's 30 s link deadline
                elif "peers" in reply:
                    if self.kind == "LLAMA":
                        target = call_target(reply["peers"], self.call_device)
                    names = sorted(shown(p.get("name", "?")) for p in reply["peers"])
                    if names != lobby:
                        lobby = names
                        self.log(f"lobby: {names or 'empty'}")
                elif status != 200:
                    # 409 peer_cancelled also follows a pairing the other side completed first.
                    self.log(f"MATCH HTTP {status} {reply}")
                    if status == 409:
                        with self.lock:
                            self.pairs.clear()
                        self.new_instance()
            except (OSError, ValueError) as error:
                self.log(f"MATCH error: {error}")
            time.sleep(self.interval)

    def receive(self, packet, source):
        if len(packet) < D.HEADER or packet[:3] != b"OZ1" or self.kind == "MUDO":
            return
        kind, token = packet[3:4], packet[4:20]
        ident = struct.unpack("<H", packet[20:22])[0]
        with self.lock:
            link = self.links.get(token)
        if self.kind == "RECHAZA":
            if link is None and kind == b"H":
                for _ in range(3):
                    self.udp.sendto(D.oz1(b"X", token), source)
                self.log(f"rejects {source[0]}:{source[1]}")
                self.release = True
            return
        if self.kind == "SINACK" and kind == b"M":
            if link is not None and source == link.endpoint:
                link.seen = time.monotonic()
                key = (packet[D.HEADER : D.HEADER + 4], ident)
                if key not in link.echoed:
                    link.echoed.add(key)
                    self.log(
                        f"< {packet[D.HEADER + 4 :].decode('ascii', 'replace')}  (no ACK)"
                    )
            return
        if link is None and kind == b"H":
            self.session = secrets.token_bytes(
                4
            )  # a relink must not repeat (session, id)
        super().receive(packet, source)

    def tick(self):
        super().tick()
        now = time.monotonic()
        with self.lock:
            for token, link in list(self.links.items()):
                since = self.linked_at.setdefault(token, now)
                if self.kind == "CHARLA" and now >= self.chat_at.setdefault(
                    token, now + 8
                ):
                    self.chat_at[token] = now + 25
                    text = PHRASES[self.said % len(PHRASES)]
                    self.said += 1
                    link.outbox[link.next_id] = (
                        self.session + text.encode("ascii"),
                        now,
                        now - D.RETRY,
                    )
                    link.next_id += 1
                    self.log("> " + text)
                if self.kind == "ADIOS" and now - since >= 40:
                    for _ in range(2):
                        self.send(link, b"Q")
                    del self.links[token]
                    self.log("hangs up (Q) and drops the link")
            for token in [t for t in self.linked_at if t not in self.links]:
                del self.linked_at[token]
                self.chat_at.pop(token, None)


def self_test():
    """Names, phrases and the UDP answers of four behaviours, on loopback without MATCH."""
    for kind in KINDS:
        assert len(kind) <= 12 and kind.isascii(), kind
    other = {"device": "0" * 16, "name": "0|same"}
    cart = {"device": "A" * 16, "name": "0|same"}
    assert call_target([other, cart], cart["device"].lower()) is cart
    assert call_target([other], cart["device"].lower()) is None
    assert call_target([other, cart], None) is other
    for text in PHRASES:
        assert len(text) <= 120 and all(32 <= ord(c) <= 126 for c in text), text
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    probe.bind(("127.0.0.1", 0))
    probe.settimeout(0.3)
    token = bytes(range(16))
    hello, message = (
        D.oz1(b"H", token, 0, b"\0"),
        D.oz1(b"M", token, 1, b"\1\2\3\4hola"),
    )

    def answers(kind, *packets):
        bot = Bot("127.0.0.1", 0, 0, "ouijazx.test", kind)
        bot.log = lambda text: None
        for packet in packets:
            bot.receive(packet, probe.getsockname())
        heard = []
        try:
            while True:
                heard.append(probe.recv(64))
        except socket.timeout:
            pass
        bot.udp.close()
        bot.stun.close()
        return heard

    linked = D.oz1(b"R", token, 0, b"\0")
    assert answers("ECHO", hello, message) == [linked, D.oz1(b"A", token, 1)]
    assert answers("SINACK", hello, message) == [linked]
    assert answers("RECHAZA", hello) == [D.oz1(b"X", token)] * 3
    assert answers("MUDO", hello, message) == []
    probe.close()
    print(
        "PASS: crowd names, call target, phrases and ECHO/SINACK/RECHAZA/MUDO answers"
    )


def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("--ip", help="LAN IPv4 of this host (default: detected)")
    ap.add_argument(
        "--port", type=int, default=16400, help="first UDP port; one per contact"
    )
    ap.add_argument("--stun-port", type=int, default=3478, help="ECHO's STUN port")
    ap.add_argument("--service", default="ouijazx.dev")
    ap.add_argument("--only", nargs="+", choices=KINDS, help="run only these contacts")
    ap.add_argument(
        "--call-device",
        type=str.lower,
        help="LLAMA calls only this 16-digit hex MATCH serial",
    )
    ap.add_argument("--spectranext", type=Path, default=ROOT.parent / "SpectraNext")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.call_device is not None and not re.fullmatch(
        r"[0-9a-f]{16}", args.call_device
    ):
        ap.error("--call-device requires a 16-digit hexadecimal MATCH serial")
    if args.self_test:
        return self_test()
    ip = args.ip
    if not ip:
        sys.path.insert(0, str(args.spectranext / "tools"))
        import dev

        ip = dev.lan_ip(None)
    kinds = args.only or KINDS
    # As devpeer --count: the crowd near 1.5 MATCH requests/s, each inside the presence TTL.
    interval = min(25.0, max(2.0, len(kinds) / 1.5))
    for i, kind in enumerate(kinds):
        bot = Bot(
            ip,
            args.port + i,
            args.stun_port if kind == "ECHO" else 0,
            args.service,
            kind,
            args.call_device,
        )
        bot.interval = interval
        threading.Thread(target=bot.run, daemon=True).start()
        time.sleep(interval / len(kinds))  # spread the advertise clocks over MATCH
    threading.Event().wait()


if __name__ == "__main__":
    main()
