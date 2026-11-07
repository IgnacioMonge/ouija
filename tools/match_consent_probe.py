"""MATCH contract probe (T-24): what happens when the selected peer never completes a pairing.

Synthetic identities in an exclusive test service; loopback STUN fixture; every client leaves at the end.
"""

import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import match_live_probe as P  # noqa: E402

log = []


def post(api, client, action=None, **fields):
    client.sequence += 1
    body = {"service": api.service, "device": client.device, **fields}
    if action not in ("leave", "cancel"):
        body["address"] = api.harness.discover(client)
    if action:
        body[action] = True
    elif not fields:
        body.update(name="Ouija probe " + client.name, transport="udp")
    status, response = api.request(
        P.ENDPOINT,
        body,
        {
            "Content-Type": "application/json",
            "X-Match-Instance": client.instance,
            "X-Match-Request": str(client.sequence),
            "User-Agent": "OuijaZX-contract-probe/1",
        },
    )
    client.used = True
    entry = {
        "t": round(time.monotonic() - T0, 1),
        "client": client.name,
        "instance": client.instance[:6],
        "action": action
        or (
            "connect_to " + fields["connect_to"][-4:]
            if "connect_to" in fields
            else "advertise"
        ),
        "status": status,
        "response": response,
    }
    log.append(entry)
    print(json.dumps(entry)[:300])
    return status, response


T0 = time.monotonic()
harness = P.DatagramHarness()
api = P.PublicApi(harness, {"requests": []})
a, b, c = harness.clients
try:
    for cl in (a, b, c):
        post(api, cl)
    # B selects A; A never completes.
    post(api, b, connect_to=a.device)
    post(api, a)  # A sees incoming PAIR?
    post(api, a)  # same instance again: PAIR repeated?
    post(api, c, connect_to=a.device)  # third party while A holds an uncompleted pair
    a.new_instance()
    post(api, a)  # fresh instance: PAIR again or plain list?
    post(api, c, connect_to=a.device)  # third party after A re-registered
    post(api, a)
    post(api, b)  # what does the initiator see meanwhile?
    time.sleep(35)
    post(api, a)  # after the initiator's 30 s window
    post(api, b)
finally:
    for cl in harness.clients:
        if cl.used:
            try:
                post(api, cl, "leave")
            except Exception as error:  # noqa: BLE001
                print("leave failed", cl.name, error)
    harness.close()
out = Path(__file__).resolve().parents[1] / "work" / "t24" / "match-consent.json"
out.parent.mkdir(parents=True, exist_ok=True)
out.write_text(
    json.dumps(
        {
            "service": api.service,
            "devices": {x.name: x.device for x in (a, b, c)},
            "log": log,
        },
        indent=2,
    ),
    encoding="utf-8",
    newline="\n",
)
print("saved", out)
