# BrickIO Probe: a guide

The Probe tests the USB audio interface plugged into your Brick. It finds the smallest buffer that plays without
dropouts, and can put that setting into your apps for you. A test takes about 5 minutes.

Use it when you get a new interface, when an app crackles, or when you want the least delay between a button and its
sound.

## Installing it

Download it from the latest [BrickIO release](https://github.com/sydilaxe/Brickio-dev/releases/latest).

| Your Brick runs | File | What to do |
|---|---|---|
| MustardOS | `BrickIO-Probe.muxapp` | Copy it into the `ARCHIVE` folder of the first SD card. On the Brick, install it with **Applications → Archive Manager**. It then appears under Applications as **BrickIO-Probe** |
| NextUI | `BrickIO-Probe-nextui.zip` | Unzip it at the root of the SD card. It then appears under Tools |

## Before you start

1. **Turn speakers and headphones down.** The Probe sends test clicks to outputs 1 and 2.
2. **Plug in one interface**, the one you want to test, the way you normally use it: same cable, same port, same hub.
3. **Quit other audio apps.** An interface in use by another program can't be tested.
4. **Charge the Brick**, and leave it alone during the test. Turning it off mid-test looks like a freeze to the Probe.
5. **Open each app once first**, with the interface plugged in, and choose a buffer in its audio pop-up. The Probe only
   updates apps that have already saved audio settings.

**Best with a cable:** connect output 1 of the interface back to input 1. The Probe then measures the real delay.
Without the cable it estimates the delay, which leaves out part of what the interface itself adds.

Wi-Fi may go off during the test, and comes back when it ends.

## Running a test

![The first screen](probe/home.png)

1. Start the Probe. Your interface should be listed under **Interfaces found**.
2. Leave the settings as they are for a first test.
3. Press **A** to start.

| Button | First screen | During the test | When done |
|---|---|---|---|
| **A** | Start | | Put the best setting into your apps |
| **B** | Quit | Stop after the current run; the report is still written | Quit |
| **Up / down** | Choose a setting | | Scroll through the runs |
| **Left / right** | Change it | | |
| **Y** | Forget runs that froze the Brick, so they are tried again | | |

![During a test](probe/run.png)

Each line is one run: a way of playing through the interface, tried for a few seconds. Some runs are meant to be too
hard for the interface, so a few that aren't clean are normal.

## Reading the result

![When it's done, after pressing A](probe/done.png)

*These pictures were taken on a computer with a stand-in for an interface, so their figures mean nothing. Yours will
be different.*

Two lines matter most:

- **BEST** is the setting with the least delay that also stayed clean in a longer run.
- **SAFER** is the next step up. Choose it if the best one ever crackles in a real session.

What a line of the list says, from left to right:

| | Meaning |
|---|---|
| `built-in` or `newer` | The USB audio driver used: the Brick's own, or the newer one that comes with the apps |
| `hw:`, `plughw`, `linked` | How the interface was opened. The apps choose this themselves |
| `48000` | The sample rate |
| `128x2` | The buffer: 128 frames, 2 of them queued. Smaller means less delay and is harder to keep up with |
| `ms measured` | The real delay, in and out again, with the cable |
| `ms held` | The estimated delay, without the cable |
| `xr` | Dropouts |
| `late` | How often the Brick was late but may still have caught up |
| `clean` or `NOT clean` | Whether it played without a fault. Only clean runs can be chosen |

Other things a run can say:

- **wouldn't start**: the interface doesn't accept that setting. Normal for some sizes.
- **skipped**: not tried. Either it may freeze the Brick, or you stopped the test.
- **stopped answering** or **stuck in the kernel**: the interface hung. Restart the Brick before you use it again.
- **froze the Brick last time**: see [If the Brick freezes](#if-the-brick-freezes).

## Using the result

**Let the Probe do it.** Press **A** when the test is done. It says which apps it wrote to. The setting is saved for this
interface alone, so your other interfaces keep theirs. It takes effect the next time you start each app.

**Or do it yourself.** Choose the same buffer in the app's audio pop-up. Do this to use the SAFER setting, since A always
writes the BEST one.

When both drivers were tested, A also sets the better one for this interface.

If several interfaces were plugged in, A only writes the setting for the last one tested. Test them one at a time.

## The settings

You only need the first four. The others are for looking into a problem.

| Setting | Starts as | What it does |
|---|---|---|
| **Mode** | quick | Quick takes about 5 minutes. Full takes about 15, with longer runs and more sizes. Use full before you rely on a setting on stage |
| **Compare drivers** | on | Tests the interface on both USB audio drivers |
| **Risky settings** | off | Also tries 32 frames on an older, full-speed (USB 1.1) interface. **This can freeze the Brick.** It is tried last, after the report is saved |
| **Clicks** | on | The test clicks. Off: nothing is sent out, and the delay is estimated |
| **Firmware test** | off | For people who tune an interface's firmware: the same 8 runs every time, 4 on each driver, so versions can be compared. Write the firmware's name in `firmware.txt` in the Probe's folder first |
| **More channels** | off | Some interfaces, such as the MixPre-6 II, have a second USB mode with more channels. On: test it in that mode. The first screen tells you if yours has one |
| **Bluebox tuning** | off | Only for a 1010music bluebox with the metrics add-on. About 8 minutes, or 20 in full mode |
| **MIDI clock** | off | Reads or sends MIDI clock during the test, to find out whether MIDI makes the sound drop out. Run one test with it off and one with it on, and compare |
| **MIDI in URBs** | as it is | How the newer driver queues incoming MIDI. Change it only when asked to |
| **Low latency** | on | The newer driver's low-latency mode. Off: a little more delay. Try it if only the newer driver drops out |

## If something goes wrong

**"none: plug a USB audio interface in".** Check the cable and that the interface has power, and connect it through a hub in
the top port. Then quit the Probe and start it again.

**"in use by ...: it can't be tested".** Quit that program, or unplug the interface and plug it in again. Then restart
the Probe.

**"No setting ran clean long enough to recommend".** Try another cable, then the interface straight in or on another hub,
then full mode. If that doesn't help, send the report.

**"No app's audio.txt found to write to".** Open an app with the interface plugged in, choose a buffer in its audio
pop-up, quit it, and run the Probe again.

**"NOT SAVED (...), its settings as they were".** The apps named there couldn't be changed and keep the settings they had.
"No space left on device" means the SD card is full: free some space and press **A** again.

**"THE REPORT COULDN'T BE SAVED".** The SD card is full or failing. The result on the screen is still right.

**The apps still crackle on the BEST setting.** An app has more to do than the Probe. Use the SAFER setting.

<a id="if-the-brick-freezes"></a>
### If the Brick freezes

Hold the power button until the Brick turns off, then start it and open the Probe again. It remembers the run that
froze, says so on the first screen, and skips it. If the newer driver was in use, it isn't tried with that interface again.
Press **Y** on the first screen to clear that memory.

If the Brick was only turned off, or its battery ran out, press **Y** too: the Probe can't tell the difference.

## Sending a report

Everything is saved in the Probe's folder on the SD card:

- MustardOS: `MUOS/application/BrickIO-Probe`
- NextUI: `Tools/tg5040/BrickIO Probe.pak`

Send the newest `.txt` file from its `reports` folder. It has every run, the interface's details and the system's own messages.
If the Probe itself didn't open or closed by surprise, send `probe.log` as well.

The Probe also runs over SSH: `./brickio-probe --cli`, or `--help` for every option.
