#!/bin/sh
# The Probe's tools whole (brickio-probe --tool ...: the Probe, the tool's own process, duplex.c or ALSA), on the
# stand-in for ALSA (fake_asound.c) as an interface of 8 outputs and 6 inputs with cables between them.
#   test_tools.sh <brickio-probe> <the folder with the stand-in libasound.so.2>
P=$1
D=$(mktemp -d) || exit 1
trap 'rm -rf "$D"' EXIT
export LD_LIBRARY_PATH="$2" PROBE_STANDIN=8x6
fails=0
ok() { if [ "$1" -eq 0 ]; then echo "ok: $2"; else echo "FAIL: $2"; fails=$((fails + 1)); [ -n "$3" ] && cat "$3"; fi; }
run() { t=$1; shift; timeout 30 "$P" --card pcm:fake --dir "$D" --tool "$t" "$@" >"$D/$t" 2>&1; }
has() { grep -Eq -- "$2" "$D/$1"; ok $? "$1: $2" "$D/$1"; }

# those that need no order between them, at once
FAKE_WIRES="1>2*1 2>1*1 3>3*-0.5 8>6*0.1" run loop --level 20 & a=$!
FAKE_WIRES="1>4*1" FAKE_SLIP=4 run watch --secs 8 --level 20 & b=$!
FAKE_WIRES="2>5*1" run tone --out 2 --signal sine --level 12 --secs 4 & c=$!
run record --secs 2 & d=$!
wait $a; ok $? "the loopback check ran"
wait $b; ok $? "the clock check ran"
wait $c; ok $? "the tone ran"
wait $d; ok $? "the recording ran"

has loop "out 1 +-> in 2 +[-+]0\.0 dB +26.0 ms"
has loop "out 2 +-> in 1 +[-+]0\.0 dB"
has loop "out 3 +-> in 3 +-6\.0 dB.*UPSIDE DOWN"
has loop "out 4 +-> nothing"
has loop "out 8 +-> in 6 +-20\.0 dB"
has loop "SWAPPED: 1 and 2"
has watch "SLIP on in 4: 1 sample lost"
[ "$(grep -c -E 'SLIP|CLICK' "$D/watch")" = 1 ]; ok $? "watch: that one alone" "$D/watch"
grep -q "in 4 .* 1 slips" "$D"/reports/*-clock-*.txt; ok $? "watch: and in its report"
has tone "out 2 .*5:-12 "
has record "^2\.0 s in "
python3 -I - "$D" <<'PY'
import glob, struct, sys
b = open(glob.glob(sys.argv[1] + "/recordings/*.wav")[0], "rb").read()
ch, rate = struct.unpack("<HI", b[22:28])
assert (ch, rate, struct.unpack("<I", b[64:68])[0], len(b)) == (6, 48000, 96000 * 18, 96000 * 18 + 68), (ch, rate, len(b))
PY
ok $? "record: a WAV of 6 channels, 2 s"
echo "test_tools: $fails failed"
[ "$fails" = 0 ]
