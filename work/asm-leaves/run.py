"""Differentials for the leaves that have a C twin for the host and an ASM twin for the cartridge.

record <dir>: write every differential's output as its reference; run it in a checkout of the
build to compare with (main, or the C twin forced). check <dir>: run them here and compare.
mutate <dir> <label>...: invert the first conditional jump after each label of the linked client
(--overlay match|panels|saved: of that overlay) and report which differential notices; with --all,
every byte up to the next symbol that reads as a conditional jump, which also flips some operands; with --more, also the bytes
that read as a conditional RET or CALL. entry <dir> <function>...: the same with a RET at the entry of each function, for the ones
that have no conditional jump. A mutated run stops at its first line that departs from the reference, or when it stalls.
A stall is marked (stalls) after the differential's name.
The references are not versioned: record them in a checkout of the commit to compare with, built the same way: 54f81e3 for the
first batch of ASM leaves, 0b80456 for the second (the parent of 88c4716, where that batch starts) and fe1bf81 for the third,
with the differentials added after it (diff_app, diff_receive, diff_config, diff_answer, diff_reply and the boot error of
diff_boot) copied into that checkout before record. To regenerate them:
    git archive <commit> | tar -x -C <dir>
    in <dir>: tools/build.py with the LAN profile of the dossier (32.6), then <python> <here>/work/asm-leaves/run.py record <refs>
    here: <python> work/asm-leaves/run.py check <refs>
record runs this checkout's differentials on the build of the directory it is run from. A check is IDENTICAL only against the
commit the references were recorded for: every later change of behaviour departs from them by design.
Run from the repository root, after the LAN build that tools/test_ui.py needs."""
import pathlib, re, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor

HERE = pathlib.Path(__file__).resolve().parent
RUNS = (("diff_lobby", "400"), ("diff_chat", "600"), ("diff_boot", ""), ("diff_cursor", "150"), ("diff_scroll", "300"),
        ("diff_ring", "700"), ("diff_direct", "4000"), ("diff_contacts", "6000"), ("diff_match", "30000"),
        ("diff_panels", "3000"), ("diff_window", "400"), ("diff_saved", "6000"), ("diff_net", "3000"),
        ("diff_menu", "12000"), ("diff_app", "4000"), ("diff_receive", "3000"), ("diff_config", "300"),
        ("diff_answer", "24"), ("diff_reply", "2000"))
OVERLAY = {"match": "diff_match", "panels": "diff_panels", "saved": "diff_saved"}  # the differential that loads each overlay
JUMPS = {0x28, 0x20, 0x38, 0x30, 0xCA, 0xC2, 0xDA, 0xD2}
STALL = 120  # seconds without a line of output
MORE = {0xC0, 0xC8, 0xD0, 0xD8, 0xC4, 0xCC, 0xD4, 0xDC}  # ret and call on z, nz, c, nc: XOR 8 inverts them too


def output(name, steps, *specs):
    got = subprocess.run([sys.executable, str(HERE / f"{name}.py"), *(steps.split() or ["0"]), *specs],
                         capture_output=True, text=True)
    return got.stdout + got.stderr


def departs(name, steps, spec, ref):
    """Run a differential with a mutation; "", or how it departs: "differs", and the run ends, at the first output that is
    not the reference's; "stalls" when it prints nothing for STALL seconds, because the mutation left it in a loop."""
    run = subprocess.Popen([sys.executable, "-u", str(HERE / f"{name}.py"), *(steps.split() or ["0"]), spec],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    seen, stalled = [time.monotonic()], []

    def watch():
        while run.poll() is None:
            if time.monotonic() - seen[0] > STALL:
                stalled.append(1); run.kill()
            time.sleep(2)

    threading.Thread(target=watch, daemon=True).start()
    at = 0
    for line in run.stdout:
        seen[0] = time.monotonic()
        if ref[at:at + len(line)] != line:
            run.kill(); run.wait()
            return "differs"
        at += len(line)
    rest = run.stderr.read()
    run.wait()
    return "stalls" if stalled else "differs" if ref[at:] != rest else ""


def mutate(out, labels, overlay, entry=False, every=False, more=False):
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
        offsets = [o for o in range(span) if memory[at + o] in JUMPS or more and memory[at + o] in MORE][:None if every else 1]
        if not offsets: print(label, "no jump")
        specs += [f"{label},{o},{memory[at + o] ^ 8}" for o in offsets]
    runs = [r for r in RUNS if (r[0] == OVERLAY[overlay] if overlay else r[0] not in ("diff_match", "diff_panels"))]

    refs = {name: (out / f"ref-{name}.txt").read_text() for name, steps in runs}

    def one(spec):
        how = ((name, departs(name, steps, spec, refs[name])) for name, steps in runs)
        return spec, [name + "(stalls)" * (departed == "stalls") for name, departed in how if departed]

    with ThreadPoolExecutor(8) as pool:
        for spec, seen in pool.map(one, specs):
            print(spec, "DETECTED " + ",".join(seen) if seen else "MISSED", flush=True)


mode, out = sys.argv[1], pathlib.Path(sys.argv[2])
if mode in ("mutate", "entry"):
    args = sys.argv[3:]
    overlay = args.pop(args.index("--overlay") + 1) if "--overlay" in args else ""
    mutate(out, [a for a in args if a[:2] != "--"], overlay, mode == "entry", "--all" in args, "--more" in args)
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
