"""Screenshots of ceremony's screens on the SmplTrek emulator, for reviewing the interface.

    ENAGA_EMULATOR=~/workspace/smpltrek-re/emulator python3 -B tools/shots.py [OUT_DIR] [SAMPLE.WAV]

Boots Enaga with the app, loads the sample (project page, file menu, first file), starts the transport, then
visits each screen in SHOTS and saves OUT_DIR/<name>.png (the OLED as the emulator drew it, scaled 4x). The
"settings" shot turns the project's GLITCH off, so no screen slip lands in those after it. The manual's pictures:
tools/shots.py docs/screens. All of them on one page: build/shots/sheet.png.
"""
import pathlib
import sys

APP = pathlib.Path(__file__).resolve().parent.parent
ENAGA = APP.parent / "enaga"
sys.path.insert(0, str(ENAGA / "tools"))

import emulate      # noqa: E402
import usb_debug    # noqa: E402

MS = 372_000
OUT = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else APP / "build" / "shots"
SAMPLE = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else APP.parent / "ceremony" / "melody.wav"

# Key-matrix positions as the emulator takes them: Enaga's codes, but knob pushes A and B swapped (firmware keys.c).
KEY = dict(F1=19, F2=26, F3=20, F4=27, F5=22, F6=29, F7=21, F8=28, OK=23, CLR=30, SELL=8, SELR=9,
           PUSHA=1, PUSHB=0, PUSHC=2, PUSHD=3,
           **{f"STEP{n}": 31 + n for n in range(1, 17)})
TOP_PADS = [1, 3, 5, 7, 9, 11, 13]          # the upper row, left to right
TRACK_PADS = [0, 2, 4, 6, 8, 10, 12, 14]    # the lower row

# (name, [actions]): ("key", name) | ("down", name) | ("up", name) | ("pad", n) | ("turn", (knob, detents))
# | ("ms", n) | ("hold", pad, -1 lets go) | ("lean", (pad, pressure))
SHOTS = [
    ("project", [("key", "F3")]),
    ("settings", [("key", "SELR"), ("turn", (0, -1)), ("ms", 1500)]),
    ("file", [("key", "OK")]),
    ("browser", [("key", "OK")]),
    ("overview", [("key", "F2")]),
    ("play", [("pad", 2), ("pad", 1)]),
    ("slice", [("pad", 3)]),
    ("pattern", [("pad", 5)]),
    ("filter", [("pad", 7), ("turn", (1, -6)), ("turn", (2, 10))]),
    ("colour", [("pad", 9), ("turn", (1, -8)), ("turn", (2, 12))]),
    ("insert", [("key", "SELR"), ("turn", (0, 1)), ("turn", (3, 20)), ("ms", 1500)]),
    ("mix", [("pad", 11), ("turn", (1, 6)), ("turn", (2, 8)), ("turn", (3, 5))]),
    ("mod", [("pad", 13), ("key", "SELR"), ("key", "SELR"), ("turn", (1, 10)), ("turn", (2, -6)), ("ms", 1500)]),
    ("sample", [("key", "F4")]),
    ("fx-delay", [("key", "F6"), ("turn", (1, 16)), ("turn", (3, 1))]),
    ("fx-wear", [("key", "SELR"), ("turn", (0, 40)), ("turn", (1, 35)), ("turn", (2, 30)), ("turn", (3, 45))]),
    ("fx-reverb", [("key", "SELR"), ("turn", (1, 20)), ("turn", (3, -30))]),
    ("fx-grain", [("key", "SELR"), ("turn", (0, 45)), ("turn", (1, 70))]),
    ("perform", [("down", "F1"), ("key", "F6"), ("up", "F1"), ("pad", 2), ("pad", 8), ("hold", 1), ("lean", (1, 60)),
                 ("ms", 900)]),
    ("mixer", [("hold", -1), ("key", "F7"), ("pad", 4), ("down", "F1"), ("pad", 6), ("up", "F1")]),
    ("scenes", [("pad", 4), ("down", "F1"), ("pad", 6), ("key", "STEP1"), ("key", "STEP3"), ("up", "F1"), ("pad", 0), ("key", "OK"),
                ("down", "F1"), ("key", "STEP6"), ("key", "STEP16"), ("up", "F1"), ("key", "F8"), ("key", "STEP1"),
                ("turn", (0, 95)), ("ms", 6000)]),
]


def save(emu, path, scale=4):
    import struct
    import zlib
    import display                     # the emulator's: the OLED's bytes as 8-bit greys, row-major
    frame, _ = emu.cpu.oled_frame()
    grey = display.pixels(frame)
    rows = b"".join(b"\0" + bytes(grey[y * 128 + x // scale] for x in range(128 * scale))
                    for y in range(128) for _ in range(scale))
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    png = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 128 * scale, 128 * scale, 8, 0, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))
    path.write_bytes(png)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    files = {"/SAMPLES/MELODY.WAV": SAMPLE}
    with emulate.Emulation(APP, card_files=files, card_mib=16) as emu:
        def ms(n):
            assert emu.run(int(n * MS))["error"] is None
        def key(k):
            emu.key(KEY[k], True); ms(40); emu.key(KEY[k], False); ms(40)
        ms(2500)
        for k in ("F3", "OK", "OK", "OK"):
            key(k)
            ms(150)
        ms(2500)                              # the sample loads; playback starts
        emu.cpu.usb_attach()
        emu.cpu.usb_enumerate()
        transport = emulate.EmulatorTransport(emu)
        port = usb_debug.Client(transport, clock=transport.clock)
        for name, actions in SHOTS:
            for kind, arg in actions:
                if kind == "key":
                    key(arg)
                elif kind == "pad":
                    port.pad(arg)
                    ms(60)
                    port.pad(arg, 0)       # pad() only presses: velocity 0 lets go
                    ms(100)
                elif kind == "hold":          # a pad, until ("hold", -1)
                    if arg >= 0:
                        port.pad(arg)
                    else:
                        port.release()
                    ms(200)
                elif kind == "lean":
                    port.pressure(*arg)
                elif kind == "down":
                    emu.key(KEY[arg], True); ms(40)
                elif kind == "up":
                    emu.key(KEY[arg], False); ms(40)
                elif kind == "turn":
                    emu.turn(*arg); ms(80)
                elif kind == "ms":
                    ms(arg)
            ms(300)
            save(emu, OUT / f"{name}.png")
            print("wrote", OUT / f"{name}.png")
    (APP / "build" / "shots").mkdir(parents=True, exist_ok=True)
    sheet([OUT / f"{name}.png" for name, _ in SHOTS], APP / "build" / "shots" / "sheet.png")


def sheet(paths, out, columns=3, gap=24):
    """All the shots on one page, with their names (needs Pillow; skipped without it)."""
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        return
    shots = [Image.open(p) for p in paths]
    w, h = shots[0].size
    rows = (len(shots) + columns - 1) // columns
    page = Image.new("L", (columns * (w + gap) + gap, rows * (h + 2 * gap) + gap), 40)
    draw = ImageDraw.Draw(page)
    for i, (path, shot) in enumerate(zip(paths, shots)):
        x, y = gap + (i % columns) * (w + gap), gap + (i // columns) * (h + 2 * gap)
        page.paste(shot, (x, y + gap))
        draw.text((x, y + 4), path.stem, fill=200)
    page.save(out)
    print("wrote", out)


if __name__ == "__main__":
    main()
