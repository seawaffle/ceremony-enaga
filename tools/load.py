"""Everything at once, on the SmplTrek emulator: does the audio keep up, and does anything starve? Builds up, one layer
at a time, measuring each: BENCH's MAX project (HALO on all eight tracks, every modulator moving), USB Multitrack
streaming its 8 stems, a take recording, the visualizer at LATHE 100 with its folded effects, and all seven PERFORM
effects held. Then all of it for longer, for the peak. Afterwards: the take's own report (SAVED, or SAVED, LOST n
frames the card couldn't take in time), and USB's empty packets (the device had nothing ready).

    ENAGA_EMULATOR=~/workspace/smpltrek-re/emulator python3 -B tools/load.py [--quick]

Needs build/host-test/STRESS.CMY (host_test.py . test_stress_project). The emulator charges nothing for cache misses:
on a unit the audio costs about 1.33 x the emulator's cycles (PLAN.md, "Cache"); the "unit ~" column applies that.
Saves PERFORM while held to build/load/perform.png, and the screen as the take ends to build/load/take-*.png.
"""
import pathlib
import statistics
import sys

APP = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(APP.parent / "enaga" / "tools"))
sys.path.insert(0, str(APP / "tools"))

import emulate      # noqa: E402
import usb_debug    # noqa: E402
import shots        # noqa: E402  (keys, the sample, screenshots)

MS = emulate.MS
BUDGET = 496_000                     # cycles in a 64-frame block at 372 MHz
STRESS = APP / "build" / "host-test" / "STRESS.CMY"
MULTITRACK_INTERFACE, MULTITRACK_ENDPOINT = 5, 0x84
PERFORM_PADS = [1, 3, 5, 7, 9, 11, 13]   # the upper row: the seven effects
QUICK = "--quick" in sys.argv
OUT = APP / "build" / "load"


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
        assert emu.run(BUDGET)["error"] is None
        samples.append(emu.word("audio_cycles_last"))
    samples.sort()
    return (statistics.mean(samples), samples[int(len(samples) * 0.99)], emu.word("audio_cycles_peak"),
            emu.word("audio_overruns") - overruns)


def row(name, m):
    mean, p99, peak, overruns = m
    pct = lambda c: 100.0 * c / BUDGET
    print(f"{name:40} {pct(mean):5.1f} %  {pct(p99):5.1f} %  {pct(peak):5.1f} %  unit ~{pct(mean) * 1.33:5.1f} %"
          f"  overruns {overruns}", flush=True)
    return m


def main():
    if not STRESS.exists():
        sys.exit(f"{STRESS} missing: run  python3 -B ../enaga/tools/host_test.py . test_stress_project")
    OUT.mkdir(parents=True, exist_ok=True)
    seconds, long_seconds = (1, 3) if QUICK else (3, 12)
    files = {"/SAMPLES/MELODY.WAV": shots.SAMPLE, "/ENAGA/DATA/CEREMONY/AUTOSAVE.CMY": STRESS}
    print(f"{'':40} {'mean':>7}  {'p99':>6}  {'peak':>6}   (of the audio block's time)")
    with emulate.Emulation(APP, card_files=files, card_mib=64) as emu:
        run(emu, 5000)                               # the stress project and its sample load; the transport starts
        emu.cpu.usb_attach()
        emu.cpu.usb_enumerate()
        transport = emulate.EmulatorTransport(emu)
        port = usb_debug.Client(transport, clock=transport.clock)
        key(emu, "F2")                               # OVERVIEW
        row("stress project (HALO x 8, modulators)", measure(emu, seconds))

        cpu = emu.cpu
        assert cpu.usb_set_interface(MULTITRACK_INTERFACE, 1)["status"] == "ok"
        cpu.usb_iso_stream_in(MULTITRACK_ENDPOINT, 1_000_000, wait=False)   # more frames than the run lasts
        run(emu, 200)
        row("  + USB Multitrack (8 stems)", measure(emu, seconds))

        key(emu, "F4", func=True)                    # a take: from the next bar
        run(emu, 2100)
        row("  + recording a take", measure(emu, seconds))

        key(emu, "F2", func=True)                    # the visualizer
        emulate.turn(emu, 4, 100)                    # LATHE all the way
        run(emu, 300)
        row("  + visualizer, LATHE 100", measure(emu, seconds))

        key(emu, "F6", func=True)                    # PERFORM: all seven held, leaning in
        for pad in PERFORM_PADS:
            port.pad(pad)
            run(emu, 30)
            port.pressure(pad, 90)
            run(emu, 30)
        run(emu, 300)
        shots.save(emu, OUT / "perform.png")         # NOW: where each held effect has got to
        key(emu, "F2", func=True)                    # back to the visualizer, still held (it shows them)
        run(emu, 300)
        row("  + PERFORM, all seven held", measure(emu, seconds))

        total = row(f"everything, {long_seconds} s", measure(emu, long_seconds))

        port.release()                               # let go of the pads
        run(emu, 200)
        key(emu, "F2")                               # OVERVIEW: the take's notice shows over it
        key(emu, "F4", func=True)                    # the take ends at the bar, its tail, then it is closed
        for i in range(24):                          # a picture every quarter second, to catch the notice
            run(emu, 250)
            shots.save(emu, OUT / f"take-{i:02}.png")
        state = cpu.usb_iso_state(MULTITRACK_ENDPOINT)
        cpu.usb_iso_stop(MULTITRACK_ENDPOINT)
        print(f"\nUSB Multitrack: {state['packets']} packets with audio, {state['missed']} empty, "
              f"{state['errors']} errors")
        print(f"the take's report: {OUT}/take-*.png (SAVED TAKEnnn.WAV, or SAVED, LOST n)")
        print(f"everything at once: {'no overruns' if total[3] == 0 else f'{total[3]} OVERRUNS'}, "
              f"peak {100.0 * total[2] / BUDGET:.1f} % of the block")


if __name__ == "__main__":
    main()
