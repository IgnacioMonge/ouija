"""Differentials for the leaves that have a C twin for the host and an ASM twin for the cartridge.

record <dir>: write every differential's output as its reference; run it in a checkout of the
build to compare with (main, or the C twin forced). check <dir>: run them here and compare.
mutate <dir> <label>...: invert the first conditional jump after each label of the linked client
(--overlay match|panels|saved: of that overlay) and report which differential notices; with --all,
every byte up to the next symbol that reads as a conditional jump, which also flips some operands. entry <dir> <function>...:
the same with a RET at the entry of each function, for the ones that have no conditional jump.
The references are not versioned: record them in a checkout of 54f81e3, the last commit before the ASM leaves, built the same way.
Run from the repository root, after the LAN build that tools/test_ui.py needs."""
import pathlib, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = pathlib.Path(__file__).resolve().parent
RUNS = (("diff_lobby", "400"), ("diff_chat", "600"), ("diff_boot", ""), ("diff_cursor", "150"), ("diff_scroll", "300"),
        ("diff_ring", "700"), ("diff_direct", "4000"), ("diff_contacts", "6000"), ("diff_match", "20000"),
        ("diff_panels", "3000"), ("diff_window", "400"), ("diff_saved", "6000"), ("diff_net", "3000"))
OVERLAY = {"match": "diff_match", "panels": "diff_panels", "saved": "diff_saved"}  # the differential that loads each overlay
JUMPS = {0x28, 0x20, 0x38, 0x30, 0xCA, 0xC2, 0xDA, 0xD2}


def output(name, steps, *specs):
    got = subprocess.run([sys.executable, str(HERE / f"{name}.py"), *(steps.split() or ["0"]), *specs],
                         capture_output=True, text=True)
    return got.stdout + got.stderr


def mutate(out, labels, overlay, entry=False, every=False):
    sys.path.insert(0, "tools")
    from test_ui import TABLE, stubbed_client
    memory, table = stubbed_client().memory, TABLE
    if overlay:  # its labels are in its own map and its code is linked at the slot
        table = {n: int(v, 16) for n, v in re.findall(r"^(\w+)\s*=\s*\$([0-9A-Fa-f]+)",
                                                     pathlib.Path(f"build/ovl_{overlay}.map").read_text(), re.M)}
        code = pathlib.Path(f"build/ovl_{overlay}.bin").read_bytes()
        memory = bytes(TABLE["_overlay_slot"]) + code + bytes(24)
    specs = []
    for label in labels:
        if entry:
            specs.append(f"_{label},0,201")
            continue
        at = table[label]
        span = min((v for v in table.values() if v > at), default=at + 24) - at if every else 24
        offsets = [o for o in range(span) if memory[at + o] in JUMPS][:None if every else 1]
        if not offsets: print(label, "no jump")
        specs += [f"{label},{o},{memory[at + o] ^ 8}" for o in offsets]
    runs = [r for r in RUNS if (r[0] == OVERLAY[overlay] if overlay else r[0] not in ("diff_match", "diff_panels"))]

    def one(spec):
        return spec, [name for name, steps in runs if output(name, steps, spec) != (out / f"ref-{name}.txt").read_text()]

    with ThreadPoolExecutor(8) as pool:
        for spec, seen in pool.map(one, specs):
            print(spec, "DETECTED " + ",".join(seen) if seen else "MISSED", flush=True)


mode, out = sys.argv[1], pathlib.Path(sys.argv[2])
if mode in ("mutate", "entry"):
    args = sys.argv[3:]
    overlay = args.pop(args.index("--overlay") + 1) if "--overlay" in args else ""
    mutate(out, [a for a in args if a[:2] != "--"], overlay, mode == "entry", "--all" in args)
    sys.exit(0)
out.mkdir(parents=True, exist_ok=True)
bad = 0
for name, steps in RUNS:
    text, ref = output(name, steps), out / f"ref-{name}.txt"
    if mode == "record":
        ref.write_text(text)
        print(name, len(text.splitlines()), "lines", flush=True)
    else:
        same = text == ref.read_text()
        bad += not same
        print(name, "IDENTICAL" if same else "DIFFERENT", flush=True)
sys.exit(bad)
