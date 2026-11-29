"""Check layer dependencies, including local headers reached indirectly."""

import re
from pathlib import Path


SRC = Path(__file__).resolve().parents[1] / "src"
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


def includes(source):
    pending, seen = [source], set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        path = SRC / name
        if path.is_file():
            pending.extend(INCLUDE.findall(path.read_text(encoding="utf-8")))
    return seen


def check_layers():
    ui = {"ui.h", "view.h", "app.h"}
    storage = {"saved.h", "history.h", "storage_read.h", "spxf.h"}
    transport = {"net.h", "communication.h", "peer_directory.h", "match_api.h"}
    forbidden = {
        "ui.c": transport | storage | {"app.h", "client_types.h", "contacts.h", "conversation.h", "session_events.h"},
        "contacts.c": ui | storage | {"net.h", "communication.h", "match_api.h", "conversation.h", "session_events.h"},
        "conversation.c": ui | transport | {"contacts.h", "client_types.h", "saved.h", "session_events.h"},
        "communication.c": ui | storage | {"contacts.h", "client_types.h", "conversation.h", "net.h", "peer_directory.h", "session_events.h", "match_api.h"},
        "net.c": ui | storage | {"client_types.h", "conversation.h", "contacts.h"},
        "match_api.c": ui | storage | {"contacts.h", "conversation.h", "communication.h"},
        "saved.c": ui | transport | {"contacts.h", "conversation.h"},
        "history.c": ui | transport | {"contacts.h", "conversation.h"},
    }
    for source, denied in forbidden.items():
        deps = includes(source)
        unexpected = deps & denied
        if source in ("ui.c", "contacts.c", "conversation.c", "communication.c"):
            unexpected.update(name for name in deps if name.startswith("spx"))
        if unexpected:
            raise AssertionError(f"{source} reaches forbidden headers: {sorted(unexpected)}")
    renderer = (SRC / "ui_render.asm").read_text(encoding="utf-8")
    externs = re.findall(r"^EXTERN (.*)$", renderer, re.MULTILINE | re.IGNORECASE)
    if re.search(r"\b_(?:net|communication|connection|saved|history)_", " ".join(externs)):
        raise AssertionError("Renderer reaches outside the presentation boundary")
    print("PASS: layer dependency boundaries")


if __name__ == "__main__":
    check_layers()
