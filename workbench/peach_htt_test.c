/*
 * peach_htt_test: messages of the Wi-Fi chip that carry news only must not stop the driver (drivers/board/PeachHtt.c). A router that
 * opens a block-ack session makes the chip send RX_ADDBA; it was taken for a protocol error, and Wi-Fi went down right after the join.
 */
#include <stdio.h>
#include <string.h>
#include "PeachHtt.h"

static int failed;
#define CHECK(x, what) do { if (!(x)) { printf("FAIL %s\n", what); failed = 1; } } while (0)

static uint32_t sent[14];
static unsigned polls;
static uint64_t now_us(void *unused) { (void)unused; return 1; }
static void barrier(void *unused) { (void)unused; }

int
peach_htc_send(PeachHtc *htc, unsigned service, const void *message, size_t size)
{
	(void)htc;
	if (service != 0x300 || size != sizeof(sent)) return PeachCeProtocol;
	memcpy(sent, message, size);
	return 0;
}

int
peach_htc_poll(PeachHtc *htc)
{
	(void)htc;
	polls++;
	return PeachMhiTimeout;
}

static void
management_ring(unsigned minor, unsigned native)
{
	static PeachCe ce;
	static PeachHtc htc;
	static uint32_t dma[288];
	PeachHtt h;
	PeachHttRing ring = {
		{dma, 0x20000000, 1024}, {dma + 256, 0x20000400, 4}, {dma + 272, 0x20000440, 4},
		0, 15, PeachHttSwToSw, 128, 2
	};
	ce.ops.barrier = barrier;
	htc.ce = &ce;
	htc.ops.now_us = now_us;
	peach_htt_init(&h, &htc);
	uint32_t version = 3u << 16 | minor << 8;
	h.requested = 1;
	peach_htt_receive(&h, &version, sizeof(version));
	CHECK(h.confirmed && h.minor == minor, "VERSION_CONF");
	polls = 0;
	int err = peach_htt_setup_ring(&h, &ring);
	CHECK(sent[0] == 0x020f000b, "HOST4 uses wire ring 15");
	CHECK(((sent[12] >> 19) & 1) == !native, "native response_required bit");
	CHECK(polls == !native, "poll only when a reply was requested");
	CHECK(native ? !err && !h.setup_pending && (h.configured[0] & (1u << 15)) :
	    err == PeachMhiTimeout && h.setup_pending && !h.configured[0], "completion or retained DMA");
	/* Recorded PLZ110 reply to the original request, including status. */
	peach_htt_init(&h, &htc);
	h.confirmed = h.setup_pending = h.setup_sent = 1;
	h.major = 3; h.minor = minor; h.setup_id = 15;
	uint32_t completion = 0x1a;
	peach_htt_receive(&h, &completion, sizeof(completion));
	CHECK(native ? h.setup_done && !h.error : h.error == PeachCeProtocol, "ring id translation is version-specific");
	h.error = h.setup_done = 0;
	completion = 0x0100001a;
	peach_htt_receive(&h, &completion, sizeof(completion));
	CHECK(h.error == PeachCeProtocol && !h.setup_done, "never accept a failed completion");
}

static int
after(unsigned confirmed, uint32_t word, size_t bytes)
{
	static PeachHtc htc;
	PeachHtt h;
	uint32_t packet[4] = { word, 0, 0, 0 };

	memset(&htc, 0, sizeof(htc));
	peach_htt_init(&h, &htc);
	h.confirmed = confirmed;
	peach_htt_receive(&h, packet, bytes);
	return h.error;
}

int
main(void)
{
	management_ring(143, 1);
	management_ring(149, 1);
	management_ring(148, 0);
	CHECK(after(1, 0x00400005, 4) == 0, "RX_ADDBA is news");
	CHECK(after(1, 0x00400006, 4) == 0, "RX_DELBA is news");
	CHECK(after(1, 0x00400005, 8) != 0, "RX_ADDBA of another size");
	CHECK(after(0, 0x00400005, 4) != 0, "RX_ADDBA before the version is agreed");
	CHECK(after(1, 0x00000007, 4) != 0, "an unknown message still stops the driver");
	printf("peach_htt_test: %s\n", failed ? "FAILED" : "ok");
	return failed;
}
