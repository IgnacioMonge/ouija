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
    transport = {"net.h", "communication.h", "connection.h", "match_api.h"}
    forbidden = {
        "ui.c": transport | {"app.h", "saved.h", "history.h", "contacts.h", "conversation.h"},
        "contacts.c": ui | transport | {"conversation.h"},
        "conversation.c": ui | {"connection.h", "match_api.h", "communication.h", "saved.h"},
        "communication.c": ui | storage | {"contacts.h", "conversation.h", "match_api.h"},
        "net.c": ui | storage | {"conversation.h"},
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
