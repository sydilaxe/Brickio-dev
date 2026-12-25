BrickIO Probe
=============

Tests the USB audio interface plugged into the Brick and finds the settings that run it best with
the BrickIO apps (Conduit, HI5, Columbia Street, RadioScan...): the lowest latency that runs clean.
It also has tools for any interface: input meters, test tones, a loopback check, a clock check, a
long run, a recorder of every input and a MIDI monitor.

A guide with pictures: https://github.com/sydilaxe/Brickio-dev/blob/main/docs/probe.md

Before you start
  - Turn speakers and headphones down: test clicks are sent to outputs 1-2.
  - For measured latency, connect a cable from output 1 back to input 1 (otherwise it's estimated).
  - Quit every other audio app.

The first screen: up / down choose, A open, B quit. What only one interface has (the bluebox's tests,
a clock source, more channels) shows while that interface is plugged in.

The tools (they start quiet; turn speakers down before you raise the level)
  Input meters     every input of every interface; "iPad" on: what an iPad on the bottom port plays
  Test tones       each output's number in beeps (high: units, low: tens), sine, noise, sweep
  Loopback check   which output comes back on which input, swaps, level, polarity, delay
  Clock check      an output cabled to an input: clicks, slips, drift; Long run: 30 or 60 minutes
  Record           every input into one WAV, in recordings/
  MIDI monitor     what every port sends; A sends a test note

Find the best settings, on screen
  up / down     choose a setting        left / right   change it
  A             start                   B              stop (the report is still written) / back
  Y             forget runs that froze the Brick last time (they're skipped otherwise)
  When done, A writes the best setting into every app's audio.txt, under the interface's USB
  identity (auto@<vendor:product>=<frames>, e.g. auto@0926:0206=64), with the better driver
  for it when both ran (driver@0926:0206=builtin) and the USB configuration it ran in.

Settings
  Mode             quick (about 5 minutes) or full (about 15)
  Compare drivers  runs it on the built-in driver and on the newer one (snd-usb-audio-bk)
  Risky settings   off by default: 32 frames on a USB 1.1 (full-speed) interface can freeze the
                   Brick. On: tried last, after the report is written; a freeze is remembered and
                   that setting skipped next time.
  Clicks           off: nothing is sent out (latency estimated only)
  Firmware test    (the first screen, with a bluebox plugged in) for tuning an interface's firmware: a fixed set of runs (30 s each in quick mode,
                   about 5 minutes; 90 s in full), the same every time, so firmware versions compare.
                   Write the firmware's name in firmware.txt in this folder (e.g. "1.5.3") first.
                   Use the same cable and port each time (hub or direct) with the loop cable in.
                   Each run also reports: the interface's feedback (the rate it asks for), its clock
                   against the Brick's (ppm), every stall with its time (and whether they're regular),
                   the USB packets themselves (usbmon) and the controller's schedule, if the kernel has them.
  More channels    an interface with a USB configuration offering more channels (the MixPre-6 II:
                   USB Audio 2.0, 8 in / 4 out, where it starts in 1.0 with 2 / 2) is moved to it
                   for the test, and put back when the probe ends. The home screen says which
                   interfaces have one.
  A bluebox        with the metrics add-on (patch 1.1.2 + metrics 1.0.1, bcdDevice 1.57): every run also reads its
                   own counters every 0.1 s (its buffers, packets it lost, its engine's load), says
                   for each dropout whether the bluebox lost packets just before it or only after, and
                   writes the run's timeline (every read, every dropout) beside the report.

  Bluebox tuning   (the first screen, too) for a bluebox with the metrics add-on: 6 stream starts, a long hold (3 minutes;
                   10 in full mode) and 3 host buffer sizes, about 8 minutes (20 in full). Each run
                   keeps the bluebox's 1.6 s windows: where its loop holds the playback ring, how a
                   start gets there, how low it runs, its integrator and clock, the capture ring and
                   the engine's load. The finding says what the prefill, the loop gain, the ring
                   target and the integrator limit could be. Name the firmware in firmware.txt first.
  MIDI clock       off, READ (count the clock the interface sends), SEND (send clock at 120 BPM)
                   or BOTH, on its MIDI port during every run: to see whether MIDI clock on the same
                   USB device makes the audio drop. Run the same test with it off and on, and compare.
                   With it on, each report also says whether the Brick's cores stalled with the audio,
                   and writes the USB transfers around each stall (<card>-stalls-<date>-<n>.txt).
  MIDI in URBs     the newer driver's MIDI input transfers kept queued (1, 2 or 4; 7 as it is).
  Low latency      OFF runs the newer driver on its usual path (a fuller queue, a little more latency).
                   The driver loads once per start of the Brick: restart it after installing.

What it writes (in this folder)
  reports/<card>-<date>.txt   everything: the finding, every run, the kernel's messages, the
                              interface's USB descriptors decoded, what ALSA accepts, its controls
  reports/<card>-<date>.csv   the runs, one a line
  reports/<card>-fw-<date>.*  the same for a firmware test
  reports/<card>-fwsum-<date>.csv   a firmware test's summary; the next one is compared with it
  reports/<card>-tune-<date>.*  the same for the bluebox tuning test; <card>-tunesum-<date>.csv
                              its runs, one a line, and <card>-windows-<date>-<n>.csv each
                              run's 1.6 s windows
  reports/<card>-loopback-, -clock-, -longrun-<date>.txt   what the tools found
  recordings/<card>-in-<date>.wav   what Record saved
  reports/<card>-timeline-<date>-<n>.csv   a bluebox's counters every 0.1 s through run n, with
                              the dropouts in time order
  probe-journal.txt           which run is going (so a freeze is known next time)
  probe.log                   the screen's output

Over SSH (no screen needed)
  ./brickio-probe --cli               the quick test
  ./brickio-probe --cli --full        the full one
  ./brickio-probe --cli --firmware    the firmware test
  ./brickio-probe --cli --bluebox-tune --full   the bluebox tuning test, 10-minute hold
  ./brickio-probe --inventory         only what's plugged in
  ./brickio-probe --cli --more-channels   tested in its configuration with the most channels
  ./brickio-probe --tool loop         a tool: meters, tone, loop, watch (the clock check), record, midi
  ./brickio-probe --help              every option
