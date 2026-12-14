"""How heavy ceremony is, on the SmplTrek emulator: the audio interrupt's cycles a block in several scenarios, from
stopped to the heaviest project with USB Multitrack streaming and a take recording; where the time goes, by
function (Enaga's PC sampler through the debug port); and the data cache misses an audio frame (the emulator's
cache model).

    ENAGA_EMULATOR=~/workspace/smpltrek-re/emulator python3 -B tools/profile.py [--quick]

Needs build/host-test/STRESS.CMY (tests/test_stress_project.cpp writes it: host_test.py . test_stress_project): BENCH's
STRES project, inserts included, but not its held PERFORM effects (a project doesn't keep them).
The emulator charges nothing for cache misses: on a unit, Enaga's sampler-sized benchmark took 1.33 x the
emulator's cycles, and a data load from DDR costs about 150 cycles (Enaga docs/benchmark-plan.md).
"""
import pathlib
import statistics
import sys

APP = pathlib.Path(__file__).resolve().parent.parent
ENAGA = APP.parent / "enaga"
sys.path.insert(0, str(ENAGA / "tools"))
sys.path.insert(0, str(APP / "tools"))

import emulate      # noqa: E402
import usb_debug    # noqa: E402
import shots        # noqa: E402  (keys, the sample)

MS = emulate.MS
BUDGET = 496_000                     # cycles in a 64-frame block at 372 MHz
BLOCK = BUDGET                       # and so the cycles a block lasts
STRESS = APP / "build" / "host-test" / "STRESS.CMY"
MULTITRACK_INTERFACE, MULTITRACK_ENDPOINT = 5, 0x84
QUICK = "--quick" in sys.argv


def boot(stress):
    files = {"/SAMPLES/MELODY.WAV": shots.SAMPLE}
    if stress:
        files["/ENAGA/DATA/CEREMONY/AUTOSAVE.CMY"] = STRESS   # restored at start
    emu = emulate.Emulation(APP, card_files=files, card_mib=32)
    run(emu, 2500)
    if not stress:
        for k in ("F3", "OK", "OK", "OK"):
            key(emu, k)
            run(emu, 150)
    run(emu, 2500)                   # the sample loads; the transport starts
    emu.cpu.usb_attach()
    emu.cpu.usb_enumerate()
    return emu


def run(emu, ms):
    assert emu.run(int(ms * MS))["error"] is None


def key(emu, k, func=False):
    if func:
        emu.key(shots.KEY["F1"], True)
        run(emu, 40)
    emu.key(shots.KEY[k], True)
    run(emu, 40)
    emu.key(shots.KEY[k], False)
    run(emu, 40)
    if func:
        emu.key(shots.KEY["F1"], False)
        run(emu, 40)


def measure(emu, seconds):
    """The audio interrupt's cycles, read after every block: (mean, 99th percentile, peak, overruns)."""
    emu.cpu.write(emu.names["audio_cycles_peak"], (0).to_bytes(4, "little"))
    overruns = emu.word("audio_overruns")
    samples = []
    for _ in range(int(seconds * 750)):
        assert emu.run(BLOCK)["error"] is None
        samples.append(emu.word("audio_cycles_last"))
    samples.sort()
    return (statistics.mean(samples), samples[int(len(samples) * 0.99)], emu.word("audio_cycles_peak"),
            emu.word("audio_overruns") - overruns)


def row(name, m):
    mean, p99, peak, overruns = m
    pct = lambda c: 100.0 * c / BUDGET
    print(f"{name:34} {mean:9,.0f} {pct(mean):5.1f} %  {pct(p99):5.1f} %  {pct(peak):5.1f} %"
          f"  unit ~{pct(mean) * 1.33:4.1f} %  overruns {overruns}")


def main():
    if not STRESS.exists():
        sys.exit(f"{STRESS} missing: run  python3 -B ../enaga/tools/host_test.py . test_stress_project")
    seconds = 1 if QUICK else 3
    print(f"{'':34} {'cycles':>9} {'mean':>7}  {'p99':>6}  {'peak':>6}   (of {BUDGET:,} a block)")

    with boot(stress=False) as emu:
        row("default project, playing", measure(emu, seconds))
        key(emu, "F5")
        run(emu, 100)
        row("default project, stopped", measure(emu, seconds))

    with boot(stress=True) as emu:
        key(emu, "F2")
        row("stress project", measure(emu, seconds))
        transport = emulate.EmulatorTransport(emu)
        port = usb_debug.Client(transport, clock=transport.clock)
        def mute(pads):              # F1 + a lower pad mutes its track; a muted track is skipped entirely
            emu.key(shots.KEY["F1"], True)
            run(emu, 40)
            for pad in pads:
                port.pad(pad)
                run(emu, 60)
                port.pad(pad, 0)
                run(emu, 60)
            emu.key(shots.KEY["F1"], False)
            run(emu, 40)
        mute([8, 10, 12, 14])
        row("  4 tracks muted", measure(emu, seconds))
        mute([0, 2, 4, 6])
        row("  8 tracks muted (effects, Enaga)", measure(emu, seconds))
        mute(range(0, 16, 2))        # all back
        cpu = emu.cpu
        assert cpu.usb_set_interface(MULTITRACK_INTERFACE, 1)["status"] == "ok"
        cpu.usb_iso_stream_in(MULTITRACK_ENDPOINT, 100_000 * 8, wait=False)
        run(emu, 200)
        row("  + USB Multitrack (8 stems)", measure(emu, seconds))
        key(emu, "F4", func=True)    # a take: from the next bar
        run(emu, 2100)
        row("  + recording a take", measure(emu, seconds))

        # Where the time goes, everything running.
        samples = port.profile_samples(2 if QUICK else 5)
        elves = [APP / "build" / "app.elf"]
        firmware = getattr(emu, "firmware", {}).get("elf")
        if firmware:
            elves.append(pathlib.Path(firmware))
        print(f"\nwhere the time goes (stress + USB + take, OVERVIEW on screen): {len(samples)} samples")
        for count, share, name in usb_debug.profile_table(samples, elves, top=22):
            print(f"  {share * 100 if share <= 1 else share:5.1f} %  {count:6}  {name[:90]}")

        # Data cache misses an audio frame.
        emu.cache_start()
        run(emu, 300 if QUICK else 800)
        print("\n" + emu.cache_text(top=14))


if __name__ == "__main__":
    main()
