# The audio pop-up's OUTPUT and INPUT 2 to 4, CLOCK, USB MIDI, IPAD USB and BRICK AUDIO rows, for players

The text between the two marks is in every app's README (and so in the manuals made from them), word for word.
Change it here: `tools/brickio-sync.sh` puts it into an app's README, between the same two marks, along with the
code. How the rows work is in [integrating.md](integrating.md), [ipad.md](ipad.md) and [brick-audio.md](brick-audio.md).

<!-- brickio popup-rows: this text is brickio's (docs/popup-rows.md), the same in every app; change it there -->
**OUTPUT 2 to 4, INPUT 2 to 4, CLOCK, USB MIDI, IPAD USB and BRICK AUDIO** are rows of the audio pop-up that show only when
they apply, all but CLOCK on the page its **MORE** row opens (A; B goes back):

- **OUTPUT 2**, **OUTPUT 3** and **OUTPUT 4**, in the apps with a ROUTING page: up to three more USB interfaces joined to
  the first as one device, like an aggregate device on a Mac. Put them all on a powered USB hub in the top port and
  choose the second here; the row for the next one then shows. The first is outputs 1-2 (or as many as it has), and each
  of the others the ones after: its row says which, such as **OUT 3-4**. Four stereo ones are outputs 1 to 8. ROUTING
  then sends each part to any of them.
  - They are kept in time with each other, which makes the sound a little later (LATENCY on the same page counts it).
  - With one unplugged its parts go into the main mix until it's plugged in again. The others keep their outputs.
  - Several of the same interface work. If two or more are pulled out and put back they may change places: choose them
    again.
  - If the hub has no room for them all, the last ones play in 16 bits, and one that still doesn't fit says **not
    playing**.
  - Not yet tried on a Brick.

- **INPUT 2**, **INPUT 3** and **INPUT 4**, in the apps with a ROUTING page that take an input: the same for inputs. The
  first interface is inputs 1-2 (or as many as it has), and each of the others the ones after, such as **IN 3-4**.
  IN CH and the app's own input settings then have them all.
  - Set the interfaces to the same sample rate. One that can't run at the app's is converted.
  - One unplugged is silent until it's plugged in again. The others keep their inputs.
  - Inputs and outputs are chosen apart, so one interface can be both. Both ways on several at once may be more than one
    hub can carry.
  - Not yet tried on a Brick.

- **CLOCK**, for an interface with more than one clock source, such as the MCHStreamer: INTERNAL (its own) or ADAT
  (the clock on its ADAT input). **CLOCK ... NOT LOCKED** comes up when the chosen one has no signal: with ADAT, the
  device at the other end of the optical cable must be on and sending.
- **USB MIDI**, when the output is an interface with MIDI of its own: OFF leaves that interface's MIDI alone, notes and
  clock both ways. It is for one whose MIDI makes the sound stall, such as the bluebox. Other MIDI devices keep working.
- **IPAD USB** joins an iPad to the Brick's **bottom** USB-C port, with nothing to install on the iPad:
  - **RECORD**: the iPad records the app. Choose the Brick as the input in AUM, GarageBand or another audio app. The
    app plays on through its own output too.
  - **RECORD 4 CH** and **RECORD 8 CH**, in the apps with a ROUTING page: the iPad records outputs 1-4 or 1-8, each on
    its own, as ROUTING sends them, even with a stereo interface. That one plays outputs 1-2 only: a part sent to 3-4
    is heard there only if ROUTING keeps it in the mix.
  - **SAMPLE**: what the iPad plays is the app's input, in place of the interface's. Choose the Brick as the iPad's
    output.
  - **SAMPLE 4 CH** and **SAMPLE 8 CH**, in the apps with a ROUTING page: the iPad's channels are inputs 1-4 or 1-8,
    each one for ROUTING to pick, in place of the interface's inputs of those numbers. In AUM, send tracks to the
    Brick's outputs 1-2, 3-4 and so on.
  - MIDI goes both ways in either. Sound goes one way at a time, which is the port's limit.
  - The row says **plug in the iPad** until the iPad is there, then **iPad connected**. It is OFF each time the app
    starts. The clock link between Bricks uses the same port, so an app that has one stops following over it until
    this is OFF again.
  - Tried on a Brick Pro; not yet on a Brick or Brick Hammer.
- **BRICK AUDIO** plays one Brick into another, over the cable of the clock link: a powered USB hub in the **top** port
  of the Brick that sends, and the **bottom** port of the Brick that listens in that hub.
  - **SEND**: the app's output goes to every Brick listening. The app plays on through its own output too.
  - **LISTEN**: the other Brick's sound is the app's input, in place of the interface's.
  - The row says **link a Brick** until the other one is there, then the name of its app. Both need the same sample
    rate; the row says so when they differ, and nothing is played until they agree.
  - It is OFF each time the app starts. LISTEN and IPAD USB use the same port: turning one on turns the other off.
  - Not yet tried on two Bricks.

OUTPUT 2 to 4 and INPUT 2 to 4 are kept in `audio.txt` (`out2=<vendor:product>`, `in2=` and so on), and CLOCK and USB MIDI there for each interface:
`clock@<vendor:product>=internal` or `=adat`, and `midi@<vendor:product>=off`.
<!-- end brickio popup-rows -->
