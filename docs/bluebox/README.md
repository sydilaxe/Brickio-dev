# 1010music bluebox on the TrimUI Brick: USB audio findings

Context for work on the bluebox firmware. Everything here was measured by BrickIO Probe 0.7.0
(`probe/` in this repo) on 2026-12-08, firmware 1.5.2 and a patched 1.5.3. The full reports are in
[`data/`](data/): each run as a readable report (`.txt`) and a table (`.csv`).

## The host

- TrimUI Brick (Allwinner A133, `sun50iw10`, 4 × Cortex-A53), MustardOS, Linux **4.9.191**.
- Two USB host controllers on its one port: **EHCI** (USB 2, `usb1`) and its companion **OHCI**
  (USB 1.1, `usb2`). A full-speed device plugged in directly lands on OHCI. Behind a USB 2 hub it
  stays on EHCI, through the hub's transaction translator (TT).
- Two ALSA USB audio drivers were compared: the kernel's own `snd-usb-audio` (4.9, "built-in") and
  `snd-usb-audio-bk` (Linux 5.15's driver backported, "newer"), whose low-latency playback mode is
  on only when the card is written with `writei` (RW access, `hw:` with no plug layer).
- The app runs duplex: one capture and one playback stream, "linked" (`snd_pcm_link`, started
  together) or not, opened as `hw:` (S24_3LE, no conversion) or `plughw:` (float, converted by ALSA).
- Round trip is measured with a cable from output 1 to input 1: Hann-windowed 1 kHz clicks every
  0.5 s, found in the input. A run is clean with no xruns and no missed periods.

## The device, as it describes itself

From the decoded descriptors (identical on 1.5.2 and 1.5.3, and on both connections):

```
device: USB 2.00, class 239/2 (IAD), ep0 64, id 368e:0018, release 1.13
  — runs at FULL speed (12 Mbit/s) though it declares bcdUSB 2.00
configuration 1: 5 interfaces, self-powered
  function: interfaces 0-2 (audio)
  interface 0: audio control, UAC 1 (1.00)
    input terminal 3: USB streaming, 2 ch -> output terminal 5: speaker
    input terminal 4: microphone, 2 ch    -> output terminal 2: USB streaming
  interface 1 alt 1: playback, terminal 3, bDelay 1 frame, PCM, 2 ch, 3 bytes (24 bit), 48000 Hz only
    endpoint 0x01 OUT isochronous, wMaxPacketSize 320, interval 1, ASYNC, sync endpoint 0x81
    endpoint 0x81 IN  isochronous, 3 bytes, interval 1, explicit FEEDBACK, bRefresh 4
  interface 2 alt 1: capture, terminal 2, bDelay 1 frame, PCM, 2 ch, 3 bytes, 48000 Hz only
    endpoint 0x82 IN isochronous, wMaxPacketSize 320, interval 1, ASYNC
  function: interfaces 3-4 (MIDI)
  interface 3: audio control (UAC 1)
  interface 4: MIDI streaming, jacks 1-4, bulk 0x03 OUT / 0x83 IN, 64 bytes
mixer: none but the channel maps (no feature unit: no volume or mute controls)
```

At 48 kHz, 2 × 3 bytes a frame, a 1 ms packet is 288 bytes nominal and 294 at most (49 frames).
Both data endpoints reserve **320**.

## The results, in short

Best setting found: **hub, built-in driver, `hw:` linked, 64 frames × 3 periods: 18.6 ms round trip,
clean over 90 s** (1.5.3; 19.3 ms on 1.5.2). Nothing else beat it reliably.

| Connection, firmware | Driver, way | Best clean | Round trip |
|---|---|---|---|
| hub (EHCI), 1.5.2 | built-in, `hw:` linked | 64 × 3, 90 s | 19.3 ms |
| hub (EHCI), 1.5.3 | built-in, `hw:` linked | 64 × 3, 90 s | 18.6–19.2 ms |
| hub (EHCI), 1.5.3 | newer, `hw:` unlinked (low-latency) | 128 × 2, 15 s only; 90 s: 2 xruns | 13–17 ms, drifting |
| direct (OHCI), 1.5.3 | built-in, `hw:` linked | 256 × 3, 90 s | 30.7 ms |
| direct (OHCI), 1.5.3 | newer, `hw:` linked | 128 × 3, 15 s only | 20.2 ms |

## What each finding suggests for the firmware

1. **"not enough bandwidth" on EHCI behind a hub.** With the newer driver, `hw:` linked (all three
   isochronous endpoints started in the same frame) fails every time behind the hub:
   `usb 1-1.2: cannot submit urb 0, error -28: not enough bandwidth`. Started one stream at a time it
   works, and on OHCI (no TT) linked starts fine. The host's TT scheduler budgets full-speed periodic
   time by **wMaxPacketSize**: 320 + 320 + 3 bytes a frame, split into 188-byte microframe pieces.
   **Lever: declare wMaxPacketSize 294 (or 300) on 0x01 and 0x82**: the most the stream ever needs,
   about 8 % less reserved time, which may let all three fit.
2. **Full speed is the root limit.** One packet a millisecond means 48 frames is the smallest step
   the host can move: 32-frame buffers froze the Brick (the newer driver got stuck in the kernel at
   32 × 2), 64 × 2 drops out, 64 × 3 is the floor. The OHCI path can't even hold 64 or 128.
   The device declares bcdUSB 2.00 already. **If its controller and PHY can do high speed, that is the
   biggest win by far**: 8 packets a millisecond (125 µs), no TT, no OHCI, and, with UAC 2, smaller
   buffers. Worth checking what the MCU supports.
3. **Fixed latency beyond the host's buffers.** Round trip minus what the host holds (both ALSA
   buffers, from the reports' "holds N out + M in") leaves:
   - built-in driver: about **12–19 ms** (more at bigger buffers: it queues more URBs);
   - newer driver: about **8–11 ms**, lowest 7.8 ms (`hw:` 128 × 2).
   That remainder is the drivers' URB queues both ways, the device's internal buffering (FIFOs on
   playback and capture), the converters, and `bDelay` (1 frame each way). So **the device's own
   share is at most ~8 ms round trip**, probably less. **Lever: the firmware's internal FIFO depth**:
   a loopback measured inside the device (USB in -> USB out, or analog) would split it out.
4. **The newer driver's low-latency playback stalls: a 60 ms gap, repeatedly.** On EHCI, `hw:`
   unlinked with low-latency playback ran clean for 15 s at 128 × 2, then had 2 xruns in 90 s, each
   with a gap of exactly ~60 ms (60.03, 59.99, 60.0 across runs and firmware), and its round trip
   wandered 8–17 ms. At 64 frames it barely ran. A periodic stall of a fixed length, with a drifting
   latency, points at **rate feedback**: worth checking that 0x81 sends 10.14 fixed point in 3 bytes
   (48 kHz = `0x0C0000`), updated every 2^bRefresh = 16 ms, steady, and never zero or out of range at
   start. The newer driver's low-latency path follows the feedback more tightly than the built-in one.
5. **1.5.2 vs 1.5.3.** Same descriptors, same `bcdDevice` 1.13. Built-in `hw:` linked: the same at
   64 × 3 (19.3 vs 18.6–19.2 ms), 2–4 ms lower at 256 and 512. Newer `hw:` unlinked 128 × 2 went from
   2 xruns (1.5.2) to clean for 15 s (1.5.3), though not over 90 s. **Lever: bump bcdDevice each
   release**, so the host (and these reports) can tell versions apart.
6. **48 kHz only.** 44.1 kHz won't start on `hw:` (ALSA converts it on `plughw:`). Fine for the Brick.
7. **No feature unit.** No hardware volume or mute: the host has nothing to show in a mixer.

## The data

The finding is at the top of each report, then every run in a line, then each run in full
(periods done, xruns, late callbacks, the longest gap, frames held each way, the kernel's
messages), then the Brick, the USB tree and the decoded descriptors.

| Run | Firmware | Connection | What | Report | Table |
|---|---|---|---|---|---|
| 20:29 | 1.5.2 | hub | full matrix, both drivers | [txt](data/desktop-20261208-202931.txt) | [csv](data/desktop-20261208-202931.csv) |
| 20:37 | 1.5.2 or 1.5.3 | hub | stopped early (no loop cable) | [txt](data/desktop-20261208-203746.txt) | [csv](data/desktop-20261208-203746.csv) |
| 20:47 | 1.5.3 | hub | full matrix, both drivers | [txt](data/desktop-20261208-204750.txt) | [csv](data/desktop-20261208-204750.csv) |
| 21:06 | 1.5.3 | hub | full, + newer `hw:` sizes and its long run | [txt](data/desktop-20261208-210659.txt) | [csv](data/desktop-20261208-210659.csv) |
| 21:11 | 1.5.3 | direct | stopped early (no loop cable) | [txt](data/desktop-20261208-211100.txt) | [csv](data/desktop-20261208-211100.csv) |
| 21:19 | 1.5.3 | direct | full matrix, both drivers | [txt](data/desktop-20261208-211928.txt) | [csv](data/desktop-20261208-211928.csv) |
| 21:23 | 1.5.3 | direct | quick matrix | [txt](data/desktop-20261208-212332.txt) | [csv](data/desktop-20261208-212332.csv) |

A quick run with risky settings (not saved: the Brick froze before the report) showed: built-in
`hw:` linked 32 × 2 ran, 32 × 3 wouldn't start, and the newer driver's `plughw` linked 32 × 2 got
stuck in the kernel.

The CSV columns: `held_out` / `held_in` are frames in the ALSA buffers when the click went out;
`est_ms` is that as time; `sent` / `found` are clicks; `lat_*` the measured round trip in ms;
`lowlat` is the newer driver's low-latency playback; `late` counts callbacks more than a period late
(the device is "batch": the position moves a packet at a time, so 64-frame periods are often late by
design).

## Testing a new firmware

Install `BrickIO-Probe.muxapp` (built by `make app`, or from a release), plug the bluebox in through
a USB 2 hub, loop output 1 to input 1, and run full mode with risky settings off. Send the report.
Compare against the 20:47 and 21:06 runs above.
