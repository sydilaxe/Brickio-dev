# Build against the Brick's kernel tree, prepared (make modules_prepare) with
# TrimUI's config. KDIR is that tree's output folder (O=), or the tree itself.
#
#   make KDIR=/path/to/out
#
# See README.md for setting up the tree.

KDIR ?= /lib/modules/$(shell uname -r)/build
ARCH ?= arm64
CROSS_COMPILE ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean

.PHONY: all clean
