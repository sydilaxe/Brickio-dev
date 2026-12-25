#!/usr/bin/env python3
"""BrickIO Probe's guide as a PDF: docs/probe.md with its pictures, printed by headless Chrome / Chromium.

    tools/probe_guide.py --check                                the settings on the Probe's screen are all explained
    tools/probe_guide.py --out build/BrickIO-Probe-guide.pdf    the same, then the PDF (make probe-guide)

The PDF needs markdown-it-py (pip install markdown-it-py) and Chrome or Chromium ($CHROME, else found)."""
import argparse
import glob
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GUIDE = os.path.join(ROOT, "docs", "probe.md")

CSS = """
@page { size: A4; margin: 18mm 17mm 20mm;
        @bottom-center { content: "BrickIO Probe " var(--v) "   ·   " counter(page); font: 8.5pt sans-serif; color: #777; } }
html { font: 10.4pt/1.5 "DejaVu Sans", "Liberation Sans", Arial, sans-serif; color: #1c1c1c; }
body { margin: 0; }
h1 { font-size: 23pt; line-height: 1.2; margin: 0 0 4px; }
h2 { font-size: 15pt; border-bottom: 2px solid #c98a00; padding-bottom: 3px; margin: 24px 0 10px; }
h3 { font-size: 12pt; margin: 16px 0 6px; }
h1, h2, h3 { break-after: avoid; }
p, li { orphans: 3; widows: 3; }
a { color: #8a5a00; text-decoration: none; }
code { font: 9pt "DejaVu Sans Mono", monospace; background: #f1efec; padding: 0 3px; border-radius: 2px; }
table { border-collapse: collapse; width: 100%; margin: 8px 0 12px; font-size: 9.2pt; }
th, td { border: 1px solid #d5d1cc; padding: 4px 7px; vertical-align: top; text-align: left; }
th { background: #10141a; color: #fff; }
td:first-child { white-space: nowrap; }
tr { break-inside: avoid; }
img { display: block; width: 56%; margin: 10px auto; border-radius: 4px; break-inside: avoid; }
.version { color: #666; margin: 0 0 18px; }
"""


def settings():
    """the settings' names, as the Probe puts them on its settings screen"""
    with open(os.path.join(ROOT, "probe", "tools_ui.h"), encoding="utf-8") as f:
        m = re.search(r"\*lab\[(\d+)\] = \{(.*?)\};", f.read(), re.S)
    names = re.findall(r'"([^"]+)"', m.group(2)) if m else []
    if not names or len(names) != int(m.group(1)):
        sys.exit("probe guide: the settings weren't found in probe/tools_ui.h (lab[] in draw_setup)")
    return names


def check(text):
    rows = re.findall(r"(?m)^\| \*\*(.+?)\*\* \|", text.partition("\n## The settings\n")[2].partition("\n## ")[0])
    want = settings()
    if rows != want:
        sys.exit(f"probe guide: docs/probe.md's settings table isn't the Probe's list.\n  the Probe: {want}\n  the guide: {rows}")
    for p in re.findall(r"!\[[^\]]*\]\(([^)]+)\)", text):
        if not os.path.exists(os.path.join(ROOT, "docs", p)):
            sys.exit(f"probe guide: docs/{p} isn't there")
    print(f"probe guide: all {len(want)} settings explained")


def find_chrome():
    cands = [os.environ.get("CHROME")] + [shutil.which(n) for n in
                                          ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser")]
    cands += sorted(glob.glob("/opt/pw-browsers/chromium-*/chrome-linux*/chrome"))
    return next((c for c in cands if c and os.path.exists(c)), None)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true", help="only the check, no PDF")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "BrickIO-Probe-guide.pdf"))
    a = ap.parse_args()
    with open(GUIDE, encoding="utf-8") as f:
        text = f.read()
    check(text)
    if a.check:
        return
    from markdown_it import MarkdownIt
    chrome = find_chrome()
    if not chrome:
        sys.exit("probe guide: no Chrome or Chromium found (set CHROME)")
    with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
        version = html.escape(f.read().strip())
    body = MarkdownIt("commonmark", {"html": True}).enable("table").render(text)
    body = body.replace("</h1>", f'</h1>\n<p class="version">For version {version}</p>', 1)
    page = (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><title>BrickIO Probe {version}: a guide</title>'
            f'<style>:root {{ --v: "{version}"; }}{CSS}</style></head><body>{body}</body></html>')
    out = os.path.abspath(a.out)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if os.path.exists(out):
        os.remove(out)
    with tempfile.TemporaryDirectory() as work:
        shutil.copytree(os.path.join(ROOT, "docs", "probe"), os.path.join(work, "probe"))
        with open(os.path.join(work, "guide.html"), "w", encoding="utf-8") as f:
            f.write(page)
        r = subprocess.run([chrome, "--headless", "--no-sandbox", "--disable-gpu", "--no-pdf-header-footer",
                            f"--print-to-pdf={out}", "file://" + os.path.join(work, "guide.html")],
                           capture_output=True, text=True, timeout=180)
    if r.returncode or not os.path.exists(out) or os.path.getsize(out) < 10000:
        sys.exit(f"probe guide: printing failed ({r.returncode}):\n{r.stderr[-2000:]}")
    print(f"probe guide: {out} ({os.path.getsize(out) // 1024} KB)")


if __name__ == "__main__":
    main()
