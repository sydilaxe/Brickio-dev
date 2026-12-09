# The 1010music bluebox on the Brick

What the bluebox desktop (firmware 1.5.2) does as a USB audio interface, read from its firmware, and
`tools/bluebox/bluebox_usb.py`, a small patch that takes 4 ms off its round trip. The patch is
unofficial: not made, endorsed or supported by 1010music.

## The interface

From the descriptors in the firmware (configuration at `0x08089f90` in flash, `0x240000a8` once copied
to RAM):

| | |
|---|---|
| USB | full speed (12 Mbit/s): one packet a millisecond, 48 frames at 48 kHz |
| Class | USB Audio Class 1, plus USB MIDI on the same device (`368e:0018`) |
| Rate | 48 kHz only |
| Format | 2 channels each way, 24 bits in 3 bytes (`S24_3LE`) only |
| Playback | EP `0x01`, isochronous **asynchronous**, up to 320 bytes (53 frames), explicit feedback on EP `0x81` (10.14, `bRefresh` 4: Linux reads it every 16 ms) |
| Capture | EP `0x82`, isochronous asynchronous, up to 320 bytes |

## Where its latency is

Between USB and the audio engine (on the M7 core) there are two rings of `0x900` bytes, 384 frames
(8 ms) each, one each way.

- **On SET_INTERFACE** (the host starting a stream), the firmware empties that stream's ring and
  fills it with **half of it, 192 frames (4 ms), of silence**.
- **Playback:** every packet from the host goes into the ring; one with no room is dropped (counted at
  `0x240094b8`). The engine takes 32 frames a block. From the start-of-frame interrupt, every 8 ms, the
  firmware measures its own clock against USB's and, over 1.6 s, sets the feedback value with a PI
  loop that **holds the ring at 192 frames**.
- **Capture:** the engine writes its blocks into the ring; each IN packet sends 48 frames, 47 or 49 when
  the host's playback packets were shorter or longer. So the capture ring stays where it started,
  **192 frames**, as long as playback runs beside it.
- **The engine:** blocks of 32 frames (0.67 ms) each way, from the codec DMA (`0x200` words, 8 channels).

| Part | Stock | Patched |
|---|---|---|
| Playback ring | 192 frames, 4 ms | 96 frames, 2 ms |
| Capture ring | 192 frames, 4 ms | 96 frames, 2 ms |
| Engine blocks, in and out | ~1.3 ms | ~1.3 ms |
| **Inside the bluebox, round trip** | **~9.5 ms** | **~5.5 ms** |

The codec's own converters add a little more on each side. brickio measured 19.6 ms round trip at 64
frames, 3 periods (0.6.0), so about half of that was the bluebox.

## The patch

Seven instruction edits and the version the screens show, 12 bytes in all. Their addresses and old and
new bytes are listed in the script. Nothing is added and no code moves:

1. The pre-fill on SET_INTERFACE, both rings: size/2 becomes size/4 (192 to 96 frames).
2. The playback feedback loop's target, which it reads as free space: 192 free becomes 288 free, so the
   ring is held at 96 frames. The 7-frame step below it is kept.
3. The engine's fallback for a host that doesn't read the feedback endpoint: it slips a frame every 4th
   block to stay in a window around the level, 160 to 224 frames. Moved to 64 to 128. Linux reads
   feedback, so the Brick never uses this path; with the old window, such a host would have pulled the
   ring back to the old level.
4. The version on the TOOLS and start-up screens reads **1.5.3**, so a patched bluebox can be told
   apart at a glance. It's display text only (`0x08146bd0`, one byte); nothing compares it or writes it
   into projects. It isn't 1010music's: if they ever release a 1.5.3 of their own, the two are
   different firmware, and this patch only ever takes the official 1.5.2.

96 frames still holds two USB packets, or three engine blocks, above empty, so a packet the host sends
a millisecond late is still in time.

```sh
python3 tools/bluebox/bluebox_usb.py BLUEBOX.BIN --check
python3 tools/bluebox/bluebox_usb.py BLUEBOX.BIN --output patched/BLUEBOX.BIN
python3 tools/bluebox/bluebox_usb.py patched/BLUEBOX.BIN --restore --output original/BLUEBOX.BIN
```

Only the official desktop 1.5.2 file is patched (its SHA-256, `38a7944c…22607126`, is checked), and
only this patch's output is restored. Restoring gives back the official file byte for byte. The
patched file's SHA-256 is `3e41fd0c…cc979cb64b1030437f9d649a949de2c`. It goes on the bluebox the
usual way (on the SD card, as for an official update). Never commit a firmware file: this repository
holds the patch, not the firmware.

## Stability

- **What could go wrong:** with 2 ms in the playback ring instead of 4, a host that stops sending for
  more than about 2 ms gives a click where before it took 4. The Linux driver queues its packets ahead,
  so that would take the Brick missing two milliseconds in a row; brickio's DUPLEX already counts
  missed periods, so a click shows in its log.
- **What doesn't change:** the rings' size, the clock, the feedback loop's own maths, packet handling,
  MIDI, the mixer, recording, the SD card. A stream that stops or starts is handled as before.
- **Not yet run on a bluebox.** Read from the firmware and checked by disassembly only. Test it as
  below before relying on it, and keep the original file.

## Testing on the Brick

1. Stock first: brickio's `ua_latency_test` at 64 frames, then 10 minutes of DUPLEX at 64 frames; note
   the round trip and the missed periods (SUMMARY).
2. The patched firmware, the same: the round trip should be about 4 ms shorter, with the same missed
   periods.
3. Also try 32-frame periods on the Brick's side (brickio holds a full-speed interface at 64 frames
   at least, 0.6.2), and playback alone and capture alone.
4. If it clicks more than stock, go back with `--restore`.

## For brickio

- The bluebox's own share of the round trip is ~9.5 ms stock, ~5.5 ms patched, whatever buffer the
  Brick runs. Below 64 frames on the Brick, most of the latency is the bluebox's.
- **Capture alone** (no playback stream beside it) has nothing that keeps the capture ring at its
  level: the IN packets stay at 48 frames while the bluebox's clock and USB's drift apart, so the ring
  slowly fills or empties, then clicks. That is inferred from the firmware and has not been seen yet.
  brickio's DUPLEX always runs both directions, so it doesn't have this problem.
- `S24_3LE` only: `hw:` takes it natively. Through `plughw`, ALSA converts and writes by mmap, which turns
  off 5.15's low-latency playback (0.6.1).
