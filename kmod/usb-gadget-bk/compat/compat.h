/* SPDX-License-Identifier: GPL-2.0 */
/*
 * usb-gadget-bk: what Linux 5.15's USB audio and MIDI gadget functions call
 * and the Brick's 4.9 kernel hasn't, each as the later kernel has it (without
 * its overflow checks) or the 4.9 call that does the same. Included ahead of
 * every file.
 */
#ifndef USB_GADGET_BK_COMPAT_H
#define USB_GADGET_BK_COMPAT_H

#include <linux/version.h>
#include <linux/kernel.h>
#include <linux/string.h>

/* 5.0 */
#ifndef struct_size
#define struct_size(p, member, n) \
	(sizeof(*(p)) + (size_t)(n) * sizeof(*(p)->member))
#endif

#endif
