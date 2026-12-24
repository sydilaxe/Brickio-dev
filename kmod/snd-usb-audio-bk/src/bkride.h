/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * bk: the arithmetic of a playback that runs on past what's written, on its
 * own so that tests/test_bkride.c can run it on a PC
 */
#ifndef __USBAUDIO_BKRIDE_H
#define __USBAUDIO_BKRIDE_H

/*
 * frames written and not gone out yet, below zero once the stream is past
 * them. appl, hw: the core's pointers (0 to boundary, a multiple of size);
 * done: the driver's own place in the ring, at hw or ahead of it by less than
 * the ring
 */
static inline long bk_ring_left(unsigned long appl, unsigned long hw,
				unsigned long done, unsigned long size,
				unsigned long boundary)
{
	unsigned long ahead = (done + size - hw % size) % size;
	long left = (long)(appl - hw);

	if (left < -(long)(boundary / 2))
		left += boundary;
	else if (left > (long)(boundary / 2))
		left -= boundary;
	return left - (long)ahead;
}

#endif
