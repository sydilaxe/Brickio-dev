#!/usr/bin/env python3
"""The pictures in the Probe's guide (docs/probe/*.png), taken from the Probe itself (make probe-shots).

    tools/probe_shots.py <brickio-probe> <the folder with the stand-in libasound.so.2>

It runs on a screen of its own (Xvfb) and presses the Probe's keys. The interface is tests/fake_asound.c for the loopback
check, and ALSA's null device, which is always on time, for the test of the buffers. The Probe is built
without a version number for this, so the pictures stay right from one version to the next; take them again when a screen
changes. Needs Xvfb, libXtst, ImageMagick's import and Pillow."""
import ctypes
import os
import signal
import subprocess
import sys
import tempfile
import time

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WIRES = "1>1*1 2>2*1 3>4*1 4>3*1 5>5*-1 6>6*1 7>7*0.5"


def missing(fake, work):
    """SDL needs ALSA names the stand-in hasn't: a library with those alone (never called: no sound is opened by SDL)"""
    def names(lib, *how):
        out = subprocess.run(["nm", "-D", *how, lib], check=True, capture_output=True, text=True).stdout
        return {ln.split()[-1].split("@")[0] for ln in out.splitlines() if " snd_" in ln}
    sdl = subprocess.run(["ldconfig", "-p"], check=True, capture_output=True, text=True).stdout
    sdl = next(ln.split()[-1] for ln in sdl.splitlines() if "libSDL2-2.0.so.0" in ln)
    src, lib = os.path.join(work, "missing.c"), os.path.join(work, "missing.so")
    with open(src, "w", encoding="utf-8") as f:
        f.writelines(f"int {n}(void) {{ return -1; }}\n" for n in
                     sorted(names(sdl, "--undefined-only") - names(os.path.join(fake, "libasound.so.2"), "--defined-only")))
    subprocess.run(["cc", "-shared", "-fPIC", "-o", lib, src], check=True)
    return lib


class Screen:
    def __init__(self):
        r, w = os.pipe()
        self.x = subprocess.Popen(["Xvfb", "-displayfd", str(w), "-screen", "0", "1024x768x24"], pass_fds=[w],
                                  stderr=subprocess.DEVNULL)
        os.close(w)
        with os.fdopen(r) as f:
            self.name = ":" + f.readline().strip()
        self.lib, self.tst = ctypes.CDLL("libX11.so.6"), ctypes.CDLL("libXtst.so.6")
        self.lib.XOpenDisplay.restype = ctypes.c_void_p
        self.d = ctypes.c_void_p(self.lib.XOpenDisplay(self.name.encode()))

    def press(self, *keys):
        for k in keys:
            code = self.lib.XKeysymToKeycode(self.d, ctypes.c_ulong(self.lib.XStringToKeysym(k.encode())))
            for down in (1, 0):
                self.tst.XTestFakeKeyEvent(self.d, code, down, 0)
                self.lib.XFlush(self.d)
                time.sleep(0.1)

    def shot(self, name, work):
        p = os.path.join(work, name + ".png")
        subprocess.run(["import", "-display", self.name, "-window", "root", p], check=True)
        Image.open(p).convert("RGB").quantize(64).save(os.path.join(ROOT, "docs", "probe", name + ".png"), optimize=True)


def main():
    signal.signal(signal.SIGTERM, lambda *_: sys.exit("probe shots: stopped"))
    probe, fake = (os.path.abspath(p) for p in sys.argv[1:3])
    s = Screen()
    try:
        with tempfile.TemporaryDirectory() as top:
            work = os.path.join(top, "BrickIO-Probe")
            os.mkdir(work)
            extra = missing(fake, top)
            for app in ("HI5", "RadioScan"):  # apps that have saved audio settings, for A to write to
                os.mkdir(os.path.join(top, app))
                with open(os.path.join(top, app, "audio.txt"), "w", encoding="utf-8") as f:
                    f.write("buffer=0\n")

            def start(card, **more):
                env = dict(os.environ, DISPLAY=s.name, SDL_VIDEODRIVER="x11", PROBE_STANDIN="8x8", **more)
                p = subprocess.Popen([probe, "--card", card, "--secs", "1", "--no-drivers", "--dir", "."], cwd=work, env=env,
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                time.sleep(3)
                if p.poll() is not None:
                    sys.exit("probe shots: the Probe didn't stay up")
                return p

            p = start("pcm:fake", LD_LIBRARY_PATH=fake, LD_PRELOAD=extra, FAKE_WIRES=WIRES)
            s.shot("home", work)
            s.press("Down", "Down", "Down", "Down", "a")
            time.sleep(0.5)
            s.press("a")
            time.sleep(14)
            s.shot("loopback", work)
            p.kill(), p.wait()

            p = start("pcm:null")
            s.press("a")
            time.sleep(0.5)
            s.press("a")
            reports = os.path.join(work, "reports")
            time.sleep(9)
            s.shot("run", work)
            end = time.time() + 50
            while time.time() < end and p.poll() is None:  # the report is written last
                if any("BEST" in open(os.path.join(reports, f), errors="replace").read()
                       for f in (os.listdir(reports) if os.path.isdir(reports) else []) if f.endswith(".txt") and "loopback" not in f):
                    break
                time.sleep(1)
            else:
                sys.exit("probe shots: the test didn't finish")
            time.sleep(2)
            s.press("a")
            time.sleep(0.5)
            s.shot("done", work)
            p.kill(), p.wait()
    finally:
        s.x.terminate(), s.x.wait()
    print("probe shots: docs/probe/home, loopback, run and done")


if __name__ == "__main__":
    main()
