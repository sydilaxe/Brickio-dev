// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * brickio: the driver's own record of its USB transfers (bktrace.h)
 */
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/usb.h>
#include <linux/vmalloc.h>
#include <linux/debugfs.h>
#include <linux/uaccess.h>
#include <linux/atomic.h>
#include <linux/timekeeping.h>
#include "bktrace.h"

bool bk_trace_on;
module_param_named(trace, bk_trace_on, bool, 0644);
MODULE_PARM_DESC(trace, "Keep a record of the USB transfers, read from debugfs snd_usb_audio_bk_trace (brickio).");

static struct bk_trace_ev *ring;
static atomic_t wr = ATOMIC_INIT(0);
static struct dentry *file;

void bk_trace_urb(const struct urb *urb, char kind, int status)
{
	struct bk_trace_ev *e;
	u32 n;

	if (!ring || !urb)
		return;
	n = (u32)atomic_inc_return(&wr) - 1;
	e = &ring[n % BK_TRACE_N];
	e->seq = ~0u; /* (being written) */
	smp_wmb();
	e->t_ns = ktime_get_ns();
	e->ep = usb_pipeendpoint(urb->pipe) | (usb_pipein(urb->pipe) ? 0x80 : 0);
	e->kind = kind;
	e->dev = urb->dev ? urb->dev->devnum : 0;
	e->status = (s16)status;
	e->len = (u16)min_t(u32, kind == 'C' ? urb->actual_length : urb->transfer_buffer_length, 0xffff);
	if (usb_pipeisoc(urb->pipe)) {
		e->frame = (u16)urb->start_frame;
		e->npk = (u16)urb->number_of_packets;
		e->errs = (u8)min_t(int, kind == 'C' ? urb->error_count : 0, 255);
	} else {
		e->frame = 0, e->npk = 0, e->errs = 0;
	}
	smp_wmb();
	e->seq = n;
}

/* the events from the one numbered *pos / sizeof(ev) on (the oldest kept, if that's gone) */
static ssize_t bk_trace_read(struct file *f, char __user *buf, size_t count, loff_t *pos)
{
	const size_t sz = sizeof(struct bk_trace_ev);
	u32 w = (u32)atomic_read(&wr), k, done = 0;
	u64 want = (u64)*pos / sz;

	if (!ring || count < sz)
		return 0;
	if (want >= w)
		return 0;
	k = (u32)want;
	if (w - k > BK_TRACE_N - 64) /* (gone, or about to be written over) */
		k = w - (BK_TRACE_N - 64);
	while (k < w && (done + 1) * sz <= count) {
		struct bk_trace_ev e = ring[k % BK_TRACE_N];

		smp_rmb();
		if (e.seq != k)
			break; /* (still being written) */
		if (copy_to_user(buf + done * sz, &e, sz))
			return done ? (ssize_t)(done * sz) : -EFAULT;
		done++, k++;
	}
	*pos = (loff_t)k * sz;
	return (ssize_t)(done * sz);
}

static const struct file_operations bk_trace_fops = {
	.owner = THIS_MODULE,
	.open = simple_open,
	.read = bk_trace_read,
	.llseek = default_llseek,
};

int bk_trace_init(void)
{
	ring = vzalloc(sizeof(*ring) * BK_TRACE_N);
	if (!ring)
		return 0; /* (no record: the driver still works) */
	file = debugfs_create_file("snd_usb_audio_bk_trace", 0400, NULL, NULL, &bk_trace_fops);
	return 0;
}

void bk_trace_exit(void)
{
	bk_trace_on = false;
	debugfs_remove(file);
	file = NULL;
	synchronize_rcu(); /* (a completion that saw it on: done before the ring goes) */
	vfree(ring);
	ring = NULL;
}
