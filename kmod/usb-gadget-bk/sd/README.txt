The Brick on an iPad over USB (test launchers)
==============================================

Four launchers, each a MustardOS app (Applications) and a NextUI tool (Tools):

  iPad USB Record   the iPad records the Brick: the Brick plays a 440 Hz tone with a click each
                    second for 60 s; MIDI both ways
  iPad USB Sample   the Brick samples the iPad: it records 30 s of what the iPad plays into
                    ipad-sample.wav in this folder; MIDI both ways
  iPad USB MIDI     MIDI only, 30 s
  iPad USB Off      the port back to normal (an app's clock link can have it again)

While a test runs the screen stays dark, up to 45 s waiting for the iPad plus the test itself
(Record 60 s, Sample 30 s, MIDI 30 s); the menu comes back when it ends. During every test the
Brick sends the notes C, E, G to the iPad every 2 seconds on its "Brick" MIDI port, and logs every
MIDI byte the iPad sends.

Each launch adds to ipad-test.log in its own folder: read it on the iPad (Files app, the SD card)
and send it. The port stays set up after a test, so a brickio app can use it (its SETUP shows the
USBHost device) until iPad USB Off.

Plug the iPad into the Brick's bottom USB-C port before launching (Brick Pro: if the log says the
iPad never took the port, try the other port). Lightning iPads need Apple's USB 3 Camera Adapter,
with its charger in if iOS says the accessory needs too much power.
