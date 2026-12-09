#!/usr/bin/env python3
"""bluebox_usb: lower USB audio latency for the 1010music bluebox desktop, firmware 1.5.2.

Unofficial; not made, endorsed or supported by 1010music. Keep your original BLUEBOX.BIN.

The bluebox keeps two 384-frame rings between USB and its audio engine (M7 core), one each way. When
the host selects a stream (SET_INTERFACE) the firmware fills that stream's ring with half of it,
192 frames (4 ms) of silence, and the playback feedback loop then holds the playback ring at that
level. So 4 ms out and 4 ms in, 8 ms of the round trip, are those cushions alone. This patch halves
both to 96 frames (2 ms): about 4 ms less round trip, nothing else changed. See docs/bluebox.md.

    python3 bluebox_usb.py BLUEBOX.BIN --check
    python3 bluebox_usb.py BLUEBOX.BIN --output patched/BLUEBOX.BIN
    python3 bluebox_usb.py patched/BLUEBOX.BIN --restore --output original/BLUEBOX.BIN

Only the official desktop 1.5.2 file (or this patch's own output, for --restore) is accepted.
"""
import argparse
import hashlib
import sys

VERSION = "1.0.0"
BASE = 0x08040000           # flash address of the file's first byte (M7 vector table)
SIZE = 1102620
STOCK_SHA256 = "38a7944c9eed15dac18e2dac89e7574c9112f60b20324d77a4c26ba522607126"

# (flash address, stock bytes, patched bytes, what)
PATCHES = [
    (0x08065146, "4010", "8010",
     "capture ring pre-fill on SET_INTERFACE: size/2 -> size/4 (192 -> 96 frames)"),
    (0x08065210, "4010", "8010",
     "playback ring pre-fill on SET_INTERFACE: size/2 -> size/4 (192 -> 96 frames)"),
    (0x08065ce0, "a1f1c002", "a1f22012",
     "playback feedback target, as free space: sub.w r2,r1,#0xc0 -> subw r2,r1,#0x120 (fill 192 -> 96)"),
    (0x08065d10, "a1f1b906", "a1f21916",
     "playback feedback target below it: sublt.w r6,r1,#0xb9 -> subw r6,r1,#0x119 (same 7-frame step)"),
    # A host that doesn't read the feedback endpoint: the engine slips a frame every 4th block to keep
    # the playback ring in a window around the level. Linux reads feedback, so the Brick never comes here;
    # moved with the level so such a host isn't pulled back to the old 192.
    (0x0804c788, "9f2b", "3f2b",
     "no-feedback slip window, low edge: cmp r3,#0x9f -> #0x3f (160 -> 64 frames)"),
    (0x0804c936, "e02e", "802e",
     "no-feedback slip window, high edge: cmp r6,#0xe0 -> #0x80 (224 -> 128 frames)"),
    (0x0804c93c, "e021", "8021",
     "no-feedback slip window, high edge: movlt r1,#0xe0 -> #0x80"),
    # The version the screens show (TOOLS, the start-up screen): display text only, nothing reads it.
    (0x08146bd0, "312e352e3200", "312e352e3300",
     "version shown on the bluebox: \"1.5.2\" -> \"1.5.3\""),
]


def sha(b):
    return hashlib.sha256(b).hexdigest()


def apply(data, restore=False):
    out = bytearray(data)
    for addr, old, new, _ in PATCHES:
        src, dst = (bytes.fromhex(new), bytes.fromhex(old)) if restore else (bytes.fromhex(old), bytes.fromhex(new))
        o = addr - BASE
        if out[o:o + len(src)] != src:
            raise ValueError("unexpected bytes at %#x" % addr)
        out[o:o + len(dst)] = dst
    return bytes(out)


def identify(data):
    """'stock', 'patched' or None. Patched means: every site patched and, undone, the stock file."""
    if len(data) != SIZE:
        return None
    if sha(data) == STOCK_SHA256:
        return "stock"
    try:
        if sha(apply(data, restore=True)) == STOCK_SHA256:
            return "patched"
    except ValueError:
        pass
    return None


def main(argv=None):
    p = argparse.ArgumentParser(description="bluebox desktop 1.5.2: lower USB audio latency (unofficial)")
    p.add_argument("firmware", help="BLUEBOX.BIN")
    p.add_argument("--output", "-o", help="where to write the new BLUEBOX.BIN")
    p.add_argument("--restore", action="store_true", help="turn a patched file back into the official one")
    p.add_argument("--check", action="store_true", help="say what the file is and what would change")
    a = p.parse_args(argv)

    data = open(a.firmware, "rb").read()
    kind = identify(data)
    if kind is None:
        print("Not the official bluebox desktop 1.5.2 BLUEBOX.BIN, nor this patch's output. Refused.")
        return 1
    print("%s: %s (sha256 %s)" % (a.firmware, "official desktop 1.5.2" if kind == "stock"
                                  else "1.5.3 (1.5.2 with bluebox_usb " + VERSION + ")", sha(data)))
    for addr, _, _, what in PATCHES:
        print("  %#010x  %s" % (addr, what))
    if a.check:
        return 0

    if a.restore != (kind == "patched"):
        print("Nothing to do: the file is already %s." % ("official" if kind == "stock" else "patched"))
        return 1
    if not a.output:
        print("--output is needed")
        return 1
    out = apply(data, restore=a.restore)
    # every write is checked both ways before it's saved
    if a.restore:
        ok = sha(out) == STOCK_SHA256
    else:
        ok = sha(apply(out, restore=True)) == STOCK_SHA256 and identify(out) == "patched"
    if not ok or len(out) != SIZE:
        print("Output integrity check failed; nothing written.")
        return 1
    with open(a.output, "wb") as f:
        f.write(out)
    print("Wrote %s (sha256 %s)" % (a.output, sha(out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
