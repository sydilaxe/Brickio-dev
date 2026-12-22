/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * brickio: a record of the driver's USB transfers (audio and MIDI), for the Probe: when each was sent and when it
 * came back, so a gap in the audio can be told apart (the outgoing audio, the feedback, the capture, or MIDI first).
 * The Brick's kernel has no usbmon (CONFIG_USB_MON off: its hooks aren't in usbcore), so the driver keeps its own.
 *
 * Off unless /sys/module/snd_usb_audio_bk/parameters/trace is 1. Read from debugfs, snd_usb_audio_bk_trace: a read
 * at offset k * sizeof(struct bk_trace_ev) gives the events from the k-th on (those still kept: the oldest kept if
 * k is older), each carrying its number (seq).
 */
#ifndef __BK_TRACE_H
#define __BK_TRACE_H

#include <linux/types.h>

struct urb;

struct bk_trace_ev {
	u64 t_ns;	/* CLOCK_MONOTONIC */
	u32 seq;	/* its number (written last: a reader stops at one not yet written) */
	u8 ep;		/* the endpoint's address (0x80: IN) */
	u8 kind;	/* 'S' sent (submitted), 'F' submit failed, 'C' came back (completed) */
	u8 dev;		/* the device's number on its bus */
	u8 errs;	/* isochronous: packets with an error (completed) */
	s16 status;	/* the submit's error, or the completion's status */
	u16 len;	/* bytes: asked (sent), done (completed) */
	u16 frame;	/* isochronous: its start frame */
	u16 npk;	/* isochronous: its packets */
};

#define BK_TRACE_N 65536	/* ~8 s of a 2 in / 2 out interface with MIDI */

extern bool bk_trace_on;
void bk_trace_urb(const struct urb *urb, char kind, int status);
int bk_trace_init(void);
void bk_trace_exit(void);

static inline void bk_trace_submit(const struct urb *urb, int err)
{
	if (unlikely(bk_trace_on))
		bk_trace_urb(urb, err ? 'F' : 'S', err);
}

static inline void bk_trace_complete(const struct urb *urb)
{
	if (unlikely(bk_trace_on))
		bk_trace_urb(urb, 'C', urb->status);
}

#endif
