# brickio: USB audio, MIDI and sync for the sydilaxe TrimUI apps
#   make test     the host tests (ASan / UBSan)
#   make check    every module compiled for the host and, with zig, for the Brick (aarch64, glibc 2.28)
#   make tools    the device tools for the Brick (build/aarch64): blink-test, probe-iso
#   make version
# zig: ZIG=/path/to/zig, or `pip install ziglang==0.14.1` (used as `python3 -m ziglang`)

ZIG      ?= $(shell command -v zig 2>/dev/null || echo python3 -m ziglang)
HOST_CC  ?= cc
SDL_INC  := third_party/SDL2-2.30.9-headers
SRC      := $(wildcard src/*.c)
HDR      := $(wildcard src/*.h)
WARN     := -Wall -Wextra -Wno-missing-field-initializers
TFLAGS   := -std=gnu11 -O1 -g $(WARN) -fsanitize=address,undefined
TESTS    := test_aclock test_aring test_blink test_blinkauto test_blocktime test_duplex test_dxconv test_kdrv test_link test_linkpos test_mclock test_mclockio test_midi test_perflog test_rtsys test_sync test_tune test_uapanel

.PHONY: test check cross tools version
test: $(addprefix build/,$(TESTS))
	@for t in $(TESTS); do echo "== $$t"; build/$$t || exit 1; done

build/test_aclock: tests/test_aclock.c src/aclock.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_aclock.c src/aclock.c -lm
build/test_aring: tests/test_aring.c src/aring.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_aring.c src/aring.c -lm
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
build/test_dxconv: tests/test_dxconv.c src/duplex.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_dxconv.c -ldl -lpthread -lm
build/test_link: tests/test_link.c tests/golden_link.h src/link.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_link.c src/link.c -lpthread
build/test_linkpos: tests/test_linkpos.c tests/golden_linkpos.h src/linkpos.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_linkpos.c src/linkpos.c -lm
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
build/test_kdrv: tests/test_kdrv.c src/kdrv.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_kdrv.c src/kdrv.c
build/test_uapanel: tests/test_uapanel.c src/uapanel.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -I$(SDL_INC) -o $@ tests/test_uapanel.c src/uapanel.c
build/test_tune: tests/test_tune.c src/tune.c $(HDR)
	@mkdir -p build
	$(HOST_CC) $(TFLAGS) -o $@ tests/test_tune.c src/tune.c

# every module on its own, as an app compiles it
check:
	@for f in $(SRC); do $(HOST_CC) -std=gnu11 $(WARN) -Werror -I$(SDL_INC) -fsyntax-only $$f || exit 1; done; echo "host: ok"
	@$(MAKE) -s cross
	@$(MAKE) -s tools
cross:
	@mkdir -p build/aarch64
	@for f in $(SRC); do $(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -Werror -I$(SDL_INC) \
		-c -o build/aarch64/$$(basename $$f .c).o $$f || exit 1; done; echo "aarch64 (glibc 2.28): ok"

tools: build/aarch64/blink-test build/aarch64/probe-iso
build/aarch64/blink-test: tools/blink-test.c src/blink.c src/blinkio.c src/aring.c src/link.c $(HDR)
	@mkdir -p build/aarch64
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -Werror -o $@ \
		tools/blink-test.c src/blink.c src/blinkio.c src/aring.c src/link.c -lpthread -lm -s
build/aarch64/probe-iso: tools/probe-iso.c
	@mkdir -p build/aarch64
	$(ZIG) cc -target aarch64-linux-gnu.2.28 -mcpu=cortex_a53 -std=gnu11 -O2 $(WARN) -o $@ $< -s

version:
	@cat VERSION
