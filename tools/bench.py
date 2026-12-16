"""BENCH in the emulator: the same cases the unit's BENCH plays (bench.cpp), the emulator's column. With a BENCH.TXT
from the unit, the two divide case by case into the emulator-to-unit ratio: what the caches and DDR cost this app,
which the emulator does not charge (PLAN.md, "Cache").

    ENAGA_EMULATOR=~/workspace/smpltrek-re/emulator python3 -B tools/bench.py [UNIT_BENCH.TXT]

Writes the emulator's file to build/BENCH-EMULATOR.TXT. On the unit: PROJECT (F3), OK, VALUE to BENCH, OK; about a minute and a quarter;
then copy /ENAGA/DATA/CEREMONY/BENCH.TXT off the card.
"""
import pathlib
import sys

APP = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(APP.parent / "enaga" / "tools"))
sys.path.insert(0, str(APP / "tools"))

import emulate      # noqa: E402
import shots        # noqa: E402

MS = emulate.MS
REPORT = "/ENAGA/DATA/CEREMONY/BENCH.TXT"


def run(emu, ms):
    assert emu.run(int(ms * MS))["error"] is None


def key(emu, k):
    emu.key(shots.KEY[k], True)
    run(emu, 40)
    emu.key(shots.KEY[k], False)
    run(emu, 60)


def parse(text):
    """{case: (peak, mean, p99)} in percent."""
    rows = {}
    for line in text.splitlines():
        parts = line.split()
        if len(parts) == 5 and parts[0].isupper() and parts[0] != "CEREMONY":
            try:
                rows[parts[0]] = tuple(float(p) for p in parts[1:4])
            except ValueError:
                pass
    return rows


def main():
    unit = pathlib.Path(sys.argv[1]).read_text() if len(sys.argv) > 1 else None
    with emulate.Emulation(APP, card_mib=32) as emu:
        run(emu, 2500)
        key(emu, "F3")
        key(emu, "OK")                    # the file menu
        emu.turn(4, 4)                    # VALUE, to BENCH: the fifth
        run(emu, 100)
        key(emu, "OK")
        text = None
        for _ in range(40):               # 4 cases of 9 bars at 120 BPM: about 72 s
            run(emu, 5000)
            data = emu.card_file(REPORT)
            if data:
                text = data.decode("ascii", "replace")
                break
        if text is None:
            sys.exit("BENCH.TXT never appeared: " + " / ".join(emu.log()))
    out = APP / "build" / "BENCH-EMULATOR.TXT"
    out.write_text(text)
    print(text.rstrip())
    print(f"(written to {out})")
    if unit:
        emu_rows, unit_rows = parse(text), parse(unit)
        print("\nunit / emulator     peak    mean     p99")
        for case, u in unit_rows.items():
            e = emu_rows.get(case)
            if e and all(e):
                print(f"{case:16} " + "  ".join(f"{a / b:6.2f}" for a, b in zip(u, e)))


if __name__ == "__main__":
    main()
