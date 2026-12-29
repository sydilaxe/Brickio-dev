# brickio: USB audio, MIDI and sync for the sydilaxe TrimUI apps
#   make test     the host tests (ASan / UBSan)
#   make check    every module compiled for the host and, with zig, for the Brick (aarch64, glibc 2.28)
#   make tools    the device tools for the Brick (build/aarch64): blink-test, probe-iso, brickio-probe
#   make probe    BrickIO Probe for the host (build/brickio-probe), a smoke run on ALSA's null device
#   make app      BrickIO Probe as a MustardOS app (build/BrickIO-Probe.muxapp)
#   make probe-guide  the Probe's guide for players as a PDF (docs/probe.md -> build/BrickIO-Probe-guide.pdf)
#   make probe-shots  the pictures in that guide, taken again
#   make app-nextui  BrickIO Probe as a NextUI pak (build/BrickIO-Probe-nextui.zip: unzip at the card's root)
#   make version
# zig: ZIG=/path/to/zig, or `pip install ziglang==0.14.1` (used as `python3 -m ziglang`)

ZIG      ?= $(shell command -v zig 2>/dev/null || echo python3 -m ziglang)
HOST_CC  ?= cc
SDL_INC  := third_party/SDL2-2.30.9-headers
SRC      := $(wildcard src/*.c)
HDR      := $(wildcard src/*.h)
WARN     := -Wall -Wextra -Wno-missing-field-initializers
TFLAGS   := -std=gnu11 -O1 -g $(WARN) -fsanitize=address,undefined
TESTS    := test_aclock test_aring test_blink test_blinkauto test_blocktime test_duplex test_dxride test_dxlog test_dxconv test_bkride test_kdrv test_link test_linkpos test_mcbeat test_mclock test_mclockio test_midi test_perflog test_rtsys test_sync test_tune test_uapanel test_uaroute test_namepop test_samplefs test_probe test_uadev test_uaclock test_padnav test_plat test_uaipad test_ipadlink test_uabrick test_input test_out2 test_safefile test_wavrec test_undo test_gfx test_tone test_boundcall test_stepedit

PROBE_SRC := probe/probe.c probe/pr_engine.c probe/pr_analyze.c probe/pr_tools.c probe/pr_tone.c src/duplex.c src/kdrv.c src/tune.c src/midi.c src/linkpos.c src/aring.c
PROBE_DEF := -DPR_VERSION='"$(shell cat VERSION)"' -I$(SDL_INC)

.PHONY: test check cross tools version probe probe-guide probe-shots app app-nextui ipad-sd
test: $(addprefix build/,$(TESTS)) build/test_appupdate build/brickio-probe build/fake/libasound.so.2
	@for t in $(TESTS); do echo "== $$t"; build/$$t || exit 1; done
	@echo "== test_tools"; sh tests/test_tools.sh build/brickio-probe build/fake
	@echo "== test_appupdate"; sh tests/test_appupdate.sh

include tools/app/mbedtls.mk
build/host/libmbedtls.a: $(MBED_SRC)
	$(MAKE) -f $(MBED_MK) MBED_OUT=build/host CC="$(HOST_CC)" AR=ar
build/test_appupdate: tests/test_appupdate.c src/appupdate.c src/https.c $(HDR) build/host/libmbedtls.a
	$(HOST_CC) $(TFLAGS) $(MBED_INC) -o $@ tests/test_appupdate.c src/appupdate.c src/https.c build/host/libmbedtls.a -lpthread
build/test_wavrec: tests/test_wavrec.c src/wavrec.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_wavrec.c src/wavrec.c -lpthread -lm

build/test_undo: tests/test_undo.c src/undo.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_undo.c src/undo.c

build/test_gfx: tests/test_gfx.c src/gfx.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_gfx.c src/gfx.c -lm

build/test_aclock: tests/test_aclock.c src/aclock.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_aclock.c src/aclock.c -lm
build/test_aring: tests/test_aring.c src/aring.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_aring.c src/aring.c -lm
build/test_uaipad: tests/test_uaipad.c src/aring.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_uaipad.c src/aring.c -ldl -lpthread -lm
build/test_ipadlink: tests/test_ipadlink.c $(SRC) $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -Wno-format-truncation -I$(SDL_INC) -o $@ tests/test_ipadlink.c src/duplex.c src/aring.c src/kdrv.c src/tune.c -ldl -lpthread -lm
build/test_uabrick: tests/test_uabrick.c $(SRC) $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -Wno-format-truncation -I$(SDL_INC) -o $@ tests/test_uabrick.c src/duplex.c src/aring.c src/kdrv.c src/tune.c -ldl -lpthread -lm
build/test_input: tests/test_input.c $(SRC) $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -Wno-format-truncation -I$(SDL_INC) -o $@ tests/test_input.c src/duplex.c src/aring.c src/kdrv.c src/tune.c -ldl -lpthread -lm
build/test_out2: tests/test_out2.c build/fake/libasound.so.2 $(SRC) $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -Wno-format-truncation -I$(SDL_INC) -o $@ tests/test_out2.c src/duplex.c src/aring.c src/kdrv.c src/tune.c -ldl -lpthread -lm
build/test_blink: tests/test_blink.c src/blink.c src/blinkio.c src/aring.c src/link.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_blink.c src/blink.c src/blinkio.c src/aring.c src/link.c -lpthread -lm
build/test_blinkauto: tests/test_blinkauto.c src/blinkauto.c src/blink.c src/blinkio.c src/aring.c src/link.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_blinkauto.c src/blinkauto.c src/blink.c src/blinkio.c src/aring.c src/link.c -lpthread -lm
build/test_blocktime: tests/test_blocktime.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_blocktime.c -lm
build/test_duplex: tests/test_duplex.c src/duplex.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_duplex.c src/duplex.c -ldl -lpthread -lm
build/fake/libasound.so.2: tests/fake_asound.c
	@mkdir -p build/fake
	$(HOST_CC) -std=gnu11 -O1 -g $(WARN) -shared -fPIC -o $@ tests/fake_asound.c -lpthread -lm
build/test_dxride: tests/test_dxride.c build/fake/libasound.so.2 src/duplex.c $(HDR)
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_dxride.c src/duplex.c -ldl -lpthread -lm
build/test_dxlog: tests/test_dxlog.c build/fake/libasound.so.2 src/duplex.c $(HDR)
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_dxlog.c -ldl -lpthread -lm
build/test_bkride: tests/test_bkride.c kmod/snd-usb-audio-bk/src/bkride.h
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_bkride.c
build/test_dxconv: tests/test_dxconv.c src/duplex.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_dxconv.c -ldl -lpthread -lm
build/test_link: tests/test_link.c tests/golden_link.h src/link.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_link.c src/link.c -lpthread
build/test_linkpos: tests/test_linkpos.c tests/golden_linkpos.h src/linkpos.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_linkpos.c src/linkpos.c -lm
build/test_mcbeat: tests/test_mcbeat.c src/mcbeat.c src/mclock.c src/aclock.c src/linkpos.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_mcbeat.c src/mcbeat.c src/mclock.c src/aclock.c src/linkpos.c -lm
build/test_mclock: tests/test_mclock.c src/mclock.c src/aclock.c src/linkpos.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_mclock.c src/mclock.c src/aclock.c src/linkpos.c -lm
build/test_mclockio: tests/test_mclockio.c src/mclockio.c src/mclock.c src/midi.c src/link.c src/aclock.c src/linkpos.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_mclockio.c src/mclockio.c src/mclock.c src/midi.c src/link.c src/aclock.c src/linkpos.c -lpthread -lm
build/test_midi: tests/test_midi.c src/midi.c src/linkpos.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_midi.c src/midi.c src/linkpos.c -lpthread -lm
build/test_perflog: tests/test_perflog.c tests/fake_clock.h src/perflog.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -include tests/fake_clock.h -o $@ tests/test_perflog.c src/perflog.c -lm
build/test_rtsys: tests/test_rtsys.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_rtsys.c
build/test_sync: tests/test_sync.c src/sync.c src/aclock.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_sync.c src/sync.c src/aclock.c -lm
build/test_uadev: tests/test_uadev.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_uadev.c -lm
build/test_boundcall: tests/test_boundcall.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_boundcall.c -lpthread
build/test_uaclock: tests/test_uaclock.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_uaclock.c -ldl
build/test_kdrv: tests/test_kdrv.c src/kdrv.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_kdrv.c src/kdrv.c
build/test_stepedit: tests/test_stepedit.c src/stepedit.c src/stepseq.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_stepedit.c src/stepedit.c src/stepseq.c -lm
build/test_padnav: tests/test_padnav.c src/padnav.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_padnav.c src/padnav.c -lm
build/test_uapanel: tests/test_uapanel.c src/uapanel.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -I$(SDL_INC) -o $@ tests/test_uapanel.c src/uapanel.c
build/test_uaroute: tests/test_uaroute.c src/uaroute.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_uaroute.c src/uaroute.c -lm
build/test_namepop: tests/test_namepop.c src/namepop.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_namepop.c src/namepop.c
build/test_samplefs: tests/test_samplefs.c src/samplefs.c src/namepop.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_samplefs.c src/samplefs.c src/namepop.c
build/test_probe: tests/test_probe.c probe/pr_analyze.c probe/pr_analyze.h src/uadev.h src/safefile.h
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_probe.c probe/pr_analyze.c -lm
build/test_tone: tests/test_tone.c probe/pr_tone.c probe/pr_tone.h
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_tone.c probe/pr_tone.c -lm
build/test_plat: tests/test_plat.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_plat.c
build/test_safefile: tests/test_safefile.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_safefile.c
build/test_tune: tests/test_tune.c src/tune.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_tune.c src/tune.c

# every module on its own, as an app compiles it
check: $(MBED_SRC)
	@for f in $(SRC); do $(HOST_CC) -std=gnu11 $(WARN) -Werror -I$(SDL_INC) $(MBED_INC) -fsyntax-only $$f || exit 1; done; echo "host: ok"
	@$(MAKE) -s cross
	@$(MAKE) -s tools
	@python3 tools/probe_guide.py --check
cross: $(MBED_SRC)
	@mkdir -p build/aarch64
	@for f in $(SRC); do $(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -Werror -I$(SDL_INC) $(MBED_INC) \
		-c -o build/aarch64/$$(basename $$f .c).o $$f || exit 1; done; echo "aarch64 (glibc 2.28): ok"

tools: build/aarch64/blink-test build/aarch64/probe-iso build/aarch64/brickio-probe
build/aarch64/brickio-probe: $(PROBE_SRC) probe/*.h $(HDR) VERSION
	@mkdir -p build/aarch64
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -Werror $(PROBE_DEF) -o $@ $(PROBE_SRC) -ldl -lpthread -lm -s
build/brickio-probe: $(PROBE_SRC) $(wildcard probe/*.h) $(HDR) VERSION
	@mkdir -p build
	$(HOST_CC) -std=gnu11 -O1 -g $(WARN) -Werror $(PROBE_DEF) -o $@ $(PROBE_SRC) -ldl -lpthread -lm
probe: build/brickio-probe
	@rm -rf build/probe-smoke && mkdir -p build/probe-smoke
	build/brickio-probe --cli --card pcm:null --secs 1 --no-drivers --dir build/probe-smoke > build/probe-smoke/out.txt
	@grep -q "the report:" build/probe-smoke/out.txt || grep -qi "report" build/probe-smoke/out.txt
	@ls build/probe-smoke/reports/*.txt >/dev/null && echo "probe smoke run: ok"
	@echo test > build/probe-smoke/firmware.txt
	build/brickio-probe --cli --card pcm:null --secs 1 --no-drivers --firmware --dir build/probe-smoke > build/probe-smoke/fw.txt
	@ls build/probe-smoke/reports/*-fwsum-*.csv >/dev/null && grep -q 'The firmware test of "test"' build/probe-smoke/fw.txt && echo "probe firmware test: ok"
	build/brickio-probe --cli --card pcm:null --secs 1 --no-drivers --bluebox-tune --dir build/probe-smoke > build/probe-smoke/tune.txt
	@grep -q 'The bluebox tuning test of "test"' build/probe-smoke/tune.txt && ls build/probe-smoke/reports/*-tune-*.txt >/dev/null && echo "probe bluebox tuning test: ok"
# its pictures, taken again (needs Xvfb, SDL2, ImageMagick): the Probe without its version, so they don't age with it
build/shots/brickio-probe: $(PROBE_SRC) $(wildcard probe/*.h) $(HDR)
	@mkdir -p build/shots
	$(HOST_CC) -std=gnu11 -O1 $(WARN) -Werror -DPR_VERSION='""' -I$(SDL_INC) -o $@ $(PROBE_SRC) -ldl -lpthread -lm
probe-shots: build/shots/brickio-probe build/fake/libasound.so.2
	python3 tools/probe_shots.py build/shots/brickio-probe build/fake
probe-guide:
	python3 tools/probe_guide.py --out build/BrickIO-Probe-guide.pdf
app: build/aarch64/brickio-probe
	@rm -rf "build/app" && mkdir -p "build/app/BrickIO-Probe"
	cp build/aarch64/brickio-probe probe/app/mux_launch.sh probe/app/README.txt "build/app/BrickIO-Probe/"
	chmod +x "build/app/BrickIO-Probe/mux_launch.sh" "build/app/BrickIO-Probe/brickio-probe"
	cp kmod/snd-usb-audio-bk/prebuilt/snd-usb-audio-bk.ko "build/app/BrickIO-Probe/" 2>/dev/null || true
	cp kmod/usb-gadget-bk/prebuilt/*.ko kmod/usb-gadget-bk/brick-usb-device.sh "build/app/BrickIO-Probe/" 2>/dev/null || true
	cd build/app && rm -f ../BrickIO-Probe.muxapp && python3 -m zipfile -c ../BrickIO-Probe.muxapp BrickIO-Probe
	@echo "build/BrickIO-Probe.muxapp"
# NextUI: a pak is a folder with a launch.sh, in Tools/<platform> on the card (tg5040: the Brick, Brick Pro, Smart Pro)
NEXTUI_PAK := build/nextui/Tools/tg5040/BrickIO Probe.pak
app-nextui: build/aarch64/brickio-probe
	@rm -rf build/nextui && mkdir -p "$(NEXTUI_PAK)"
	cp build/aarch64/brickio-probe probe/app/launch.sh probe/app/README.txt "$(NEXTUI_PAK)/"
	chmod +x "$(NEXTUI_PAK)/launch.sh" "$(NEXTUI_PAK)/brickio-probe"
	cp kmod/snd-usb-audio-bk/prebuilt/snd-usb-audio-bk.ko "$(NEXTUI_PAK)/" 2>/dev/null || true
	cp kmod/usb-gadget-bk/prebuilt/*.ko kmod/usb-gadget-bk/brick-usb-device.sh "$(NEXTUI_PAK)/" 2>/dev/null || true
	cd build/nextui && rm -f ../BrickIO-Probe-nextui.zip && python3 -m zipfile -c ../BrickIO-Probe-nextui.zip Tools
	@echo "build/BrickIO-Probe-nextui.zip"
build/aarch64/ipad-test: tools/ipad-test.c
	@mkdir -p build/aarch64
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -Werror -o $@ $< -ldl -lpthread -lm -s
# the iPad USB test launchers (docs/ipad.md): unzip build/BrickIO-iPad-USB.zip at the SD card's root
ipad-sd: build/aarch64/ipad-test
	rm -rf build/ipad-sd
	sh tools/ipad-sd.sh
	cd build/ipad-sd && rm -f ../BrickIO-iPad-USB.zip && python3 -m zipfile -c ../BrickIO-iPad-USB.zip MUOS Tools
	@echo "build/BrickIO-iPad-USB.zip"
build/aarch64/blink-test: tools/blink-test.c src/blink.c src/blinkio.c src/aring.c src/link.c $(HDR)
	@mkdir -p build/aarch64
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -Werror -o $@ \
		tools/blink-test.c src/blink.c src/blinkio.c src/aring.c src/link.c -lpthread -lm -s
build/aarch64/probe-iso: tools/probe-iso.c
	@mkdir -p build/aarch64
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -o $@ $< -s

version:
	@cat VERSION
