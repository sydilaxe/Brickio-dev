# The 1010music bluebox on the Brick

What the bluebox desktop (firmware 1.5.2) does as a USB audio interface, read from its firmware, and
what that means for brickio. The firmware patch that takes 4 ms off its round trip (unofficial: not
made, endorsed or supported by 1010music) lives in its own repository,
[sydilaxe/1010Bluebox-patching-dev](https://github.com/sydilaxe/1010Bluebox-patching-dev), with the
full notes and addresses.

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

[sydilaxe/1010Bluebox-patching-dev](https://github.com/sydilaxe/1010Bluebox-patching-dev) has the
patchers (command line and browser), the details of each change, and how to test it on a bluebox.
In short: both rings are pre-filled and held at 96 frames instead of 192, and the patched bluebox
shows **1.5.3u**. It patches only the official 1.5.2 file and restores it byte for byte. Not yet run
on a bluebox.

On the Brick, compare the two with brickio: `ua_latency_test` at 64 frames, then 10 minutes of DUPLEX,
the round trip and SUMMARY's missed periods. The patched round trip should be about 4 ms shorter, with
no more missed periods.

## For brickio

- The bluebox's own share of the round trip is ~9.5 ms stock, ~5.5 ms patched, whatever buffer the
  Brick runs. Below 64 frames on the Brick, most of the latency is the bluebox's.
- **Capture alone** (no playback stream beside it) has nothing that keeps the capture ring at its
  level: the IN packets stay at 48 frames while the bluebox's clock and USB's drift apart, so the ring
  slowly fills or empties, then clicks. That is inferred from the firmware and has not been seen yet.
  brickio's DUPLEX always runs both directions, so it doesn't have this problem.
- `S24_3LE` only: `hw:` takes it natively. Through `plughw`, ALSA converts and writes by mmap, which turns
  off 5.15's low-latency playback (0.6.1).
