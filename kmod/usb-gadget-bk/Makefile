# Build against the Brick's kernel tree, prepared (make modules_prepare) with
# TrimUI's config. KDIR is that tree's output folder (O=), or the tree itself.
#
#   make KDIR=/path/to/out
#
# The tree: ../snd-usb-audio-bk/setup-kernel.sh (the same one).

KDIR ?= /lib/modules/$(shell uname -r)/build
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

# Kbuild's own clean deletes every .ko under this folder, prebuilt/ included: remove only what a build
# leaves (the .gitignore's list), so the module shipped with brickio stays
clean:
	rm -rf *.o *.ko *.mod.c .*.cmd src/*.o src/.*.cmd .tmp_versions Module.symvers modules.order

.PHONY: all clean
