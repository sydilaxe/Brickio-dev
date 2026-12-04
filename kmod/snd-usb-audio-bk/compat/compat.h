/* SPDX-License-Identifier: GPL-2.0 */
/*
 * What Linux 5.15's USB audio driver needs from the kernel that the Brick's
 * 4.9.191 doesn't have, included ahead of every file of the module. Each is
 * the later kernel's own definition, or the 4.9 call that does the same, with
 * the version that brought it in.
 *
 * And the one rule of the module: it lives beside the driver built into the
 * kernel, which already exports snd_usbmidi_* and the rest, so this module
 * exports nothing. Its functions are its own, called only from inside it.
 */
#ifndef SND_USB_BK_COMPAT_H
#define SND_USB_BK_COMPAT_H

#include <linux/version.h>
#include <linux/export.h>
#include <linux/compiler.h>
#include <linux/errno.h>
#include <linux/poll.h>
#include <linux/timer.h>
#include <linux/usb.h>
#include <sound/core.h>
#include <sound/info.h>
#include <sound/pcm.h>
#include <sound/rawmidi.h>

#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 10, 0)
#error "snd-usb-audio-bk is for the Brick's 4.9 kernel"
#endif

#undef EXPORT_SYMBOL
#undef EXPORT_SYMBOL_GPL
#define EXPORT_SYMBOL(sym)
#define EXPORT_SYMBOL_GPL(sym)

/* 5.4: the fallthrough pseudo-keyword (GCC 7 has the attribute) */
#ifndef fallthrough
#define fallthrough __attribute__((__fallthrough__))
#endif

/* 4.16: poll's return type */
typedef unsigned int __poll_t;
#define EPOLLIN		POLLIN
#define EPOLLRDNORM	POLLRDNORM
#define EPOLLOUT	POLLOUT
#define EPOLLERR	POLLERR

/* 4.15: timers given their own timer_list, and the shutdown of 6.2 (here a
 * plain del_timer_sync: nothing rearms the MIDI driver's timer once it's
 * being freed). The callback takes the timer_list where 4.9's takes an
 * unsigned long; on arm64 both are one register, as backports have it. */
#define timer_setup(timer, callback, flags) \
	setup_timer((timer), (void (*)(unsigned long))(callback), \
		    (unsigned long)(timer))
#define from_timer(var, callback_timer, timer_fieldname) \
	container_of(callback_timer, typeof(*var), timer_fieldname)
#define timer_shutdown_sync(timer) del_timer_sync(timer)

/* 4.14: does the endpoint's type match the pipe's (drivers/usb/core/urb.c) */
static inline int bk_usb_pipe_type_check(struct usb_device *dev,
					 unsigned int pipe)
{
	static const int pipetypes[4] = {
		PIPE_CONTROL, PIPE_ISOCHRONOUS, PIPE_BULK, PIPE_INTERRUPT
	};
	const struct usb_host_endpoint *ep = usb_pipe_endpoint(dev, pipe);

	if (!ep)
		return -EINVAL;
	if (usb_pipetype(pipe) != pipetypes[usb_endpoint_type(&ep->desc)])
		return -EINVAL;
	return 0;
}
#define usb_pipe_type_check(dev, pipe) bk_usb_pipe_type_check(dev, pipe)
#define usb_urb_ep_type_check(urb) \
	bk_usb_pipe_type_check((urb)->dev, (urb)->pipe)

/* 5.19: usb_maxpacket lost its third argument, the direction, which is the
 * pipe's own */
#define usb_maxpacket(udev, pipe) \
	(usb_maxpacket)(udev, pipe, usb_pipeout(pipe))

/* 4.20: a read-only proc file in one call */
static inline int snd_card_ro_proc_new(struct snd_card *card, const char *name,
		void *private_data,
		void (*read)(struct snd_info_entry *, struct snd_info_buffer *))
{
	struct snd_info_entry *entry;
	int err = snd_card_proc_new(card, name, &entry);

	if (!err)
		snd_info_set_text_ops(entry, private_data, read);
	return err;
}

/* 5.6: every PCM format in turn */
#define pcm_for_each_format(f) \
	for ((f) = (__force snd_pcm_format_t)0; \
	     (__force int)(f) <= (__force int)SNDRV_PCM_FORMAT_LAST; \
	     (f) = (__force snd_pcm_format_t)((__force int)(f) + 1))

/* 5.10: drop what's waiting to go out (sound/core/rawmidi.c) */
static inline int snd_rawmidi_proceed(struct snd_rawmidi_substream *substream)
{
	struct snd_rawmidi_runtime *runtime = substream->runtime;
	unsigned long flags;
	int count = 0;

	spin_lock_irqsave(&runtime->lock, flags);
	if (runtime->avail < runtime->buffer_size) {
		count = runtime->buffer_size - runtime->avail;
		__snd_rawmidi_transmit_ack(substream, count);
	}
	spin_unlock_irqrestore(&runtime->lock, flags);
	return count;
}

/*
 * 4.13: the flag that sends every move of the application's pointer through
 * the driver's ack, mmap included. 4.9 has no such flag: its ack is called
 * only from write() (snd_pcm_writei, as brickio uses), so pcm.c keeps the
 * low-latency mode for streams opened for write() and leaves mmap streams
 * on the usual path.
 */
#define SNDRV_PCM_INFO_SYNC_APPLPTR 0

#endif
