// SPDX-License-Identifier: BSD-2-Clause-Patent
// PLZ110, SPI19. Wiring from the 25821 overlays and UniXNU-fairlady Run160.
// Inherited FIFO setup, or the qualified C.25 cold start on AA616.
// No DMA, storage or cross-device rail takeover.
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/vm_param.h>
#include <mach/mach_time.h>
#include <pexpert/pexpert.h>
#include <sys/board/input.h>
#include <vm/memory_types.h>
#include "../kernel.h"
#include "../board.h"
#include "../log.h"
#ifndef HAKIOS_KCONFIG_H
#include "../kconfig.h"
#endif

#if CONFIG_FAIRLADY_PHONE
#include "S3910.h"
#include "GeniSpi.h"
extern bool hakios_plz_thermal_ready(void);

void hakios_fairlady_touch_init(void);

struct window {
	uint64_t pa;
	size_t size;
	vm_offset_t va;
};

enum { GCC, PINS, KEYS, SE, WRAPPER, NWINDOWS };
static struct window win[NWINDOWS] = {
	[GCC] = {0x00100000, 0xb0000, 0},
	[PINS] = {0x0f130000, 0x4000, 0},  // GPIO 48..51
	[KEYS] = {0x0f19e000, 0x2000, 0},  // ATTN 158, RESET 159
	[SE] = {0x01a80000, 0x4000, 0},
	[WRAPPER] = {0x01ac0000, 0x2000, 0},
};

/* osfmk/arm/io_map.c maps an aligned allocation and returns its interior
 * pointer. ml_io_unmap() passes its arguments straight to pmap_remove().
 * The 158/159 TLMM aperture starts 8 KiB into a 16 KiB XNU VM page. */
static void release_window(struct window *w)
{
	if (!w->va) return;
	vm_offset_t base = trunc_page(w->va);
	vm_size_t span = round_page(w->size + (w->va - base));
	ml_io_unmap(base, span);
	w->va = 0;
}
static struct geni_spi spi;
static struct s3910 ctrl;
static struct s3910_frame last;
static struct {
	unsigned short pad[6];
	unsigned char clocks, released;
} observed;
static unsigned flags;

static uint32_t read_reg(void *ctx, uint32_t offset)
{
	const struct window *w = ctx;
	uint32_t value = *(volatile uint32_t *)(w->va + offset);
	__asm__ volatile("dmb sy" ::: "memory");
	return value;
}

static void write_reg(void *ctx, uint32_t offset, uint32_t value)
{
	struct window *w = ctx;
	*(volatile uint32_t *)(w->va + offset) = value;
	__asm__ volatile("dsb sy" ::: "memory");
}

static void pause_us(void *ctx __unused, unsigned us) { delay_for_interval(us, NSEC_PER_USEC); }
static void pause_ms(void *ctx __unused, unsigned ms) { delay_for_interval(ms, NSEC_PER_MSEC); }

/* Only an approved AA616 cold start sends the C.25 HBP wake byte. The first receive still
 * goes through the ordinary TouchComm parser, with no second header read. */
static unsigned hbp_detect, hbp_header;

static int read_touch(void *ctx, uint8_t *out, size_t bytes)
{
	uint8_t fill[S3910_PAYLOAD_MAX + 7];
	if (!out || !bytes || bytes > sizeof(fill)) return -22;
	memset(fill, 0xff, bytes);
	int rc = geni_spi_transfer(ctx, fill, out, bytes, 0);
	if (hbp_detect == 2 && !rc) {
		if (bytes != 4) return -71;
		hbp_detect = 3;
		hbp_header = (unsigned)out[0] << 24 | (unsigned)out[1] << 16 |
		    (unsigned)out[2] << 8 | out[3];
		/* Require the stock phone's actual v1 IDENTIFY report. Never
		 * guess a protocol or send a mode change after an unknown reply. */
		if (hbp_header != 0xa5101c00u) return -71;
		hbp_detect = 4;
	}
	return rc;
}

static int write_touch(void *ctx, const uint8_t *data, size_t bytes)
{
	if (!data || !bytes || bytes > S3910_PAYLOAD_MAX + 7) return -22;
	if (hbp_detect) {
		uint8_t discard[S3910_PAYLOAD_MAX + 7];
		if (hbp_detect != 4) return -71;
		return geni_spi_transfer(ctx, data, discard, bytes, 0);
	}
	return geni_spi_transfer(ctx, data, NULL, bytes, 0);
}

static uint32_t scaled(uint16_t v)
{
	// s3910_decode() already used the firmware's APP_INFO max, including
	// when the controller's coordinate space exceeds panel pixels.
	return ((uint32_t)v * 65535u + 16383u) / 32767u;
}

static void report(const struct s3910_frame *frame)
{
	for (unsigned i = 0; i < S3910_CONTACTS; i++) {
		const struct s3910_contact *old = &last.contact[i], *cur = &frame->contact[i];
		if (cur->active) {
			hakios_touch_post(old->active ? HAKIOS_TOUCH_MOVE : HAKIOS_TOUCH_DOWN, i,
			    scaled(cur->x), scaled(cur->y));
		} else if (old->active) {
			hakios_touch_post(HAKIOS_TOUCH_UP, i, scaled(old->x), scaled(old->y));
		}
	}
	last = *frame;
}

static unsigned running_branches(void)
{
	static const uint32_t branches[] = {0x23548, 0x2354c, 0x23550, 0x23564, 0xa9004};
	unsigned mask = 0;
	for (unsigned i = 0; i < sizeof(branches) / sizeof(*branches); i++) {
		if (!(read_reg(&win[GCC], branches[i]) & 0x80000000u)) mask |= 1u << i;
	}
	return mask;
}

static int inherited_clock(unsigned branches)
{
	if (branches != 0x1f) return -1;
	// Only use an existing undivided 19.2 MHz XO setting. Never retune GCC.
	if (read_reg(&win[GCC], 0xa9028) & 1u) {
		for (int i = 0; i < 8; i++) {
			if ((read_reg(&win[GCC], 0xa9030 + 4u * (unsigned)i) & 0x371f) == 1) return i;
		}
		return -1;
	}
	return (read_reg(&win[GCC], 0xa9018) & 0x371f) == 1 ? 0 : -1;
}

static bool pins_ready(void)
{
	bool good = true;
	for (unsigned i = 0; i < 4; i++) {
		observed.pad[i] = (unsigned short)(read_reg(&win[PINS], i * 4096) & 0x3ffu);
		if (observed.pad[i] != 0x44u) good = false;
	}
	observed.pad[4] = (unsigned short)(read_reg(&win[KEYS], 0) & 0x3ffu);
	observed.pad[5] = (unsigned short)(read_reg(&win[KEYS], 0x1000) & 0x3ffu);
	observed.released = !!(read_reg(&win[KEYS], 0x1004) & 2u);
	return good && observed.pad[4] == 0xc3u && observed.pad[5] == 0x2c0u && observed.released;
}

static bool touch_requested(void)
{
	return hakios_plz_thermal_ready();
}
#include "S3910Power.h"

/* Keep non-touch v1 reports visible without interpreting their contents
 * as a C struct. The vendor supplies a name, not a verified wire layout.
 * This single worker never retains touch payloads or logs coordinates. */
static struct {
	uint64_t scan, pending;
	unsigned count, first, shortest, longest, same, empty;
	unsigned before, held, after, gap, repeat, down;
	unsigned next_active, next_empty, within_50ms;
	uint8_t reference[S3910_PAYLOAD_MAX];
} auxiliary;

static void plz_auxiliary_report(void)
{
	uint64_t now = mach_absolute_time(), ns = 0;
	if (auxiliary.scan) absolutetime_to_nanoseconds(now - auxiliary.scan, &ns);
	if (auxiliary.pending) ++auxiliary.repeat;
	else if (!auxiliary.scan) ++auxiliary.before;
	else if (auxiliary.down) ++auxiliary.held;
	else if (ns <= 50 * NSEC_PER_MSEC) ++auxiliary.after;
	else ++auxiliary.gap;
	if (!auxiliary.count) {
		auxiliary.first = auxiliary.shortest = auxiliary.longest = ctrl.length;
		memcpy(auxiliary.reference, ctrl.payload, ctrl.length);
	}
	if (auxiliary.first == ctrl.length && !memcmp(auxiliary.reference, ctrl.payload, ctrl.length))
		++auxiliary.same;
	if (ctrl.length < auxiliary.shortest) auxiliary.shortest = ctrl.length;
	if (ctrl.length > auxiliary.longest) auxiliary.longest = ctrl.length;
	if (!ctrl.length) ++auxiliary.empty;
	++auxiliary.count;
	auxiliary.pending = now;
}

static void plz_valid_scan(bool active)
{
	auxiliary.scan = mach_absolute_time();
	auxiliary.down = active;
	if (!auxiliary.pending) return;
	uint64_t ns;
	absolutetime_to_nanoseconds(auxiliary.scan - auxiliary.pending, &ns);
	if (ns <= 50 * NSEC_PER_MSEC) ++auxiliary.within_50ms;
	if (active) ++auxiliary.next_active;
	else ++auxiliary.next_empty;
	auxiliary.pending = 0;
}

static void plz_auxiliary_summary(unsigned bytes)
{
	hakios_say("\nplz-timing %x %x %x %x %x %x\n", bytes, auxiliary.before,
	    auxiliary.held, auxiliary.after, auxiliary.gap, auxiliary.repeat);
	hakios_say("\nplz-aux %x %x %x %x %x %x %x %x %x\n", auxiliary.count,
	    auxiliary.shortest, auxiliary.longest, auxiliary.same, auxiliary.empty,
	    auxiliary.next_active, auxiliary.next_empty, auxiliary.within_50ms, auxiliary.pending ? 1u : 0u);
	memset(auxiliary.reference, 0, sizeof(auxiliary.reference));
}

static void worker(void *context, wait_result_t result __unused)
{
	const bool active = (uintptr_t)context == 2;
	const struct s3910_frame empty = {0};
	bool configured = false;
	bool cold = false;
	int rc = -19;
	for (unsigned i = 0; i < SE; i++) {
		win[i].va = ml_io_map_unmappable(win[i].pa, win[i].size, VM_WIMG_IO);
		if (!win[i].va) goto out;
	}
	observed.clocks = (unsigned char)running_branches();
	int select = inherited_clock(observed.clocks);
	if (select >= 0) flags |= 1u;
	if (pins_ready()) flags |= 2u;
	contact.request = plz_contact_enabled();
	if (contact.request && flags) goto out;
	if (flags != 3) {
		plz_supply_snapshot();
		cold = contact.clock;
		if (!cold) {
			hakios_say("PLZ110 SPI19: clocks or pins not ready; no SPI transaction\n");
			goto out;
		}
		observed.clocks = (unsigned char)running_branches();
		select = inherited_clock(observed.clocks);
		if (select != 0) goto out;
		flags = 1;
	}
	for (unsigned i = SE; i < NWINDOWS; i++) {
		if (win[i].va) continue;
		win[i].va = ml_io_map_unmappable(win[i].pa, win[i].size, VM_WIMG_IO);
		if (!win[i].va) goto out;
	}
	spi.se = (struct geni_io){&win[SE], read_reg, write_reg, pause_us};
	spi.wrapper = (struct geni_io){&win[WRAPPER], read_reg, NULL, pause_us};
	rc = geni_spi_read_info(&spi);
	if (!rc) {
		if (spi.info.protocol == GENI_PROTO_SPI) flags |= 4u;
		if (!spi.info.fifo_disabled) flags |= 8u;
		if (!(spi.info.geni_status & (GENI_STATUS_M_ACTIVE | (1u << 12)))) flags |= 16u;
		if (!(read_reg(&win[SE], SE_GENI_DMA_MODE_EN) & GENI_DMA_MODE_EN)) flags |= 32u;
		if (!read_reg(&win[SE], SE_GSI_EVENT_EN)) flags |= 64u;
		if (!cold && !(read_reg(&win[KEYS], 4) & 1)) flags |= 128u;
	}
	hakios_say("PLZ110 SPI19: fw=%x fifo_disabled=%d status=%x rc=%d\n",
	    spi.info.fw_revision, spi.info.fifo_disabled, spi.info.geni_status, rc);
	if (rc || !active) goto out;
	/* Only the inherited path requires ATTN before the first transaction.
	 * The separately qualified HBP path starts with a polled exchange. */
	if ((!cold && flags != 255) || (cold && (flags & 0x7du) != 0x7du) ||
	    spi.info.protocol != GENI_PROTO_SPI || spi.info.fifo_disabled ||
	    (spi.info.geni_status & (GENI_STATUS_M_ACTIVE | (1u << 12))) ||
	    (read_reg(&win[SE], SE_GENI_DMA_MODE_EN) & GENI_DMA_MODE_EN) ||
	    read_reg(&win[SE], SE_GSI_EVENT_EN) || (!cold && (read_reg(&win[KEYS], 4) & 1))) {
		rc = -16;
		goto out;
	}
	spi.poll_only = 1;
	if (cold && !plz_save_engine()) { rc = -16; goto out; }
	spi.poll_limit = 20000;
	rc = geni_spi_init(&spi);
	if (rc) goto out;
	configured = true;
	rc = geni_spi_setup(&spi, 0, 0);
	if (rc) goto out;
	rc = geni_spi_set_clock(&spi, 9600000, 19200000, (unsigned)select);
	if (rc) goto out;
	uint32_t delay = (read_reg(&win[SE], 0x278) & ~0xfffffu) | (50u << 10);
	write_reg(&win[SE], 0x278, delay);
	if (read_reg(&win[SE], 0x278) != delay) { rc = -5; goto out; }
	if (cold) {
		rc = plz_start_touch();
		if (rc) goto out;
		if (pins_ready()) flags |= 2u;
		if (flags != 127 || !plz_start_ready() || read_reg(&win[SE], SE_IRQ_EN) ||
		    read_reg(&win[SE], SE_GENI_STATUS) || read_reg(&win[SE], SE_GSI_EVENT_EN) ||
		    read_reg(&win[SE], SE_GENI_DMA_MODE_EN)) { rc = -16; goto out; }
		contact.step = 8;
		/* oplus_bsp_tp_hbp_syna_s3910.ko, syna_tcm_detect_device:
		 * one-byte duplex wake transfer, then one four-byte read. */
		const uint8_t wake = 7;
		uint8_t discarded;
		hbp_detect = 1;
		rc = geni_spi_transfer(&spi, &wake, &discarded, 1, 0);
		if (rc) goto out;
		contact.wake_rx = discarded;
		hbp_detect = 2;
		contact.attn_response = !(read_reg(&win[KEYS], 4) & 1u);
	}
	ctrl.bus = (struct s3910_bus){&spi, read_touch, write_touch, pause_ms};
	rc = s3910_start(&ctrl);
	if (rc) goto out;
	if (cold) contact.step = 9;
	hakios_say("PLZ110 S3910: TouchComm v%u max %u,%u\n", ctrl.version, ctrl.max_x, ctrl.max_y);
	if (cold) {
		if (ctrl.version != 1 || ctrl.crc || ctrl.extra_rc ||
		    S3910_LBP_BYTES(ctrl.slots) > spi.info.tx_fifo_depth * 4u) { rc = -71; goto out; }
		ctrl.single_read = 1;
	}
	uint64_t last_frame = 0;
	for (;;) {
		if (!touch_requested()) { rc = 0; break; }
		if (!hakios_plz_thermal_ready()) { rc = -16; break; }
		if (!(read_reg(&win[KEYS], 4) & 1)) {
			if (cold) {
				contact.attn_scan = 1;
				flags |= 128u;
			}
			struct s3910_frame frame = {0};
			rc = s3910_poll(&ctrl, &frame);
			if (rc == S3910_TOUCH) {
				bool active_scan = false;
				for (unsigned k = 0; k < S3910_CONTACTS; k++) {
					if (!frame.contact[k].active) continue;
					active_scan = true;
					break;
				}
				plz_valid_scan(active_scan);
				report(&frame);
				last_frame = active_scan ? mach_absolute_time() : 0;
			} else if (rc == S3910_V1_AUX) {
				plz_auxiliary_report();
			} else if (rc < 0) {
				break;
			}
		}
		if (last_frame) {
			uint64_t ns;
			absolutetime_to_nanoseconds(mach_absolute_time() - last_frame, &ns);
			if (ns > 500 * NSEC_PER_MSEC) {
				report(&empty);
				last_frame = 0;
			}
		}
		pause_ms(NULL, 4);
	}
	if (cold) plz_auxiliary_summary(ctrl.single_read ? S3910_LBP_BYTES(ctrl.slots) : 0u);
out:
	report(&empty);
	if (configured) write_reg(&win[SE], SE_IRQ_EN, 0);
	plz_finish_touch();
	for (unsigned i = NWINDOWS; i > 0; i--) release_window(&win[i-1]);
	hakios_say("PLZ110 S3910: stopped rc=%d stage=%s detail=%x\n", rc, ctrl.stage ? ctrl.stage : "bus", ctrl.detail);
	thread_terminate(current_thread());
}

void hakios_fairlady_touch_init(void)
{
	uint32_t level = 0;
	thread_t thread;
	/* Boot-arg fairlady_s3910=2: use SPI19 for the AA616 touch controller when the panel, rails and sensors match C.25. */
	if (!hakios_board_named("fairlady") || !PE_parse_boot_argn("fairlady_s3910", &level, sizeof(level)) ||
	    level != 2 || !touch_requested() || !hakios_plz_thermal_ready()) return;
	/* The ordinary queue has no scan_open. Check the runtime panel and
	 * rail handoff here, before mapping or driving the SPI pads. */
	DTEntry chosen;
	const void *data;
	unsigned length;
	uint32_t panel;
	if (!plz_contact_enabled() || SecureDTLookupEntry(NULL, "/chosen", &chosen) != kSuccess ||
	    SecureDTGetProperty(chosen, "fairlady-aa616", &data, &length) != kSuccess ||
	    length != sizeof(panel)) return;
	memcpy(&panel, data, sizeof(panel));
	if (panel != 1) return;
	if (kernel_thread_start(worker, (void *)(uintptr_t)level, &thread) == KERN_SUCCESS) {
		thread_deallocate(thread);
	} else {
		hakios_say("PLZ110 S3910: worker unavailable\n");
	}
}

#else
void hakios_fairlady_touch_init(void);
void hakios_fairlady_touch_init(void) {}
#endif
