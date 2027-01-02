/* SPDX-License-Identifier: MIT */
/*
 * Host-side check of the USB mux sequence state machine. The daemon's main is
 * renamed so this can include its real send/handshake code without opening
 * /dev/hakios-usbmux. It covers the first v2 frame after the short version
 * handshake, consecutive frames, and a reconnect that repeats the handshake.
 *
 *   cc -std=gnu11 -pthread workbench/usbmux_seq_test.c -o /tmp/usbmux_seq_test && /tmp/usbmux_seq_test
 */
#define main hakios_usbmuxd_main
#include "../components/usb/hakios_usbmuxd.c"
#undef main

static int
read_all(int fd, uint8_t *buf, size_t len)
{
	size_t off = 0;

	while (off < len) {
		ssize_t n = read(fd, buf + off, len - off);
		if (n <= 0) {
			return -1;
		}
		off += (size_t)n;
	}
	return 0;
}

static int
handshake(int rx_fd, int tx_fd)
{
	uint8_t frame[20] = { 0 };
	uint8_t reply[20];

	wr32be(frame + 0, MUX_PROTO_VERSION);
	wr32be(frame + 4, sizeof(frame));
	wr32be(frame + 8, 2u);           /* major */
	wr32be(frame + 12, 0u);          /* minor */
	wr32be(frame + 16, 0u);          /* padding */
	handle_mux_frame(tx_fd, frame, sizeof(frame));
	if (read_all(rx_fd, reply, sizeof(reply)) != 0) {
		fprintf(stderr, "version reply was short\n");
		return -1;
	}
	if (rd32be(reply + 0) != MUX_PROTO_VERSION || rd32be(reply + 4) != sizeof(reply) ||
	    rd32be(reply + 8) != 2u || rd32be(reply + 12) != 0u || rd32be(reply + 16) != 0u) {
		fprintf(stderr, "bad version reply: proto=%u len=%u body=%u,%u,%u protover=%u\n",
		        rd32be(reply + 0), rd32be(reply + 4), rd32be(reply + 8),
		        rd32be(reply + 12), rd32be(reply + 16), mux_proto_ver);
		return -1;
	}
	return 0;
}

static int
unknown_v2(int fd, uint16_t host_seq)
{
	uint8_t frame[MUX_HDR_LEN] = { 0 };

	wr32be(frame + 0, 0x99u);        /* no handler: updates the v2 header state only */
	wr32be(frame + 4, sizeof(frame));
	wr32be(frame + 8, MUX_MAGIC);
	wr16be(frame + 12, host_seq);
	handle_mux_frame(fd, frame, sizeof(frame));
	return 0;
}

static int
outgoing(int rx_fd, int tx_fd, uint16_t want_tx, uint16_t want_rx)
{
	uint8_t frame[MUX_HDR_LEN];

	send_mux_frame(tx_fd, MUX_PROTO_TCP, NULL, 0);
	if (read_all(rx_fd, frame, sizeof(frame)) != 0 ||
	    rd32be(frame + 0) != MUX_PROTO_TCP || rd32be(frame + 4) != sizeof(frame) ||
	    rd32be(frame + 8) != MUX_MAGIC ||
	    rd16be(frame + 12) != want_tx || rd16be(frame + 14) != want_rx) {
		return -1;
	}
	return 0;
}

int
main(void)
{
	int p[2];

	if (pipe(p) != 0) {
		return 1;
	}
	mux_proto_ver = 2;
	usb_tx_seq = 0;
	usb_rx_seq = 0;
	if (handshake(p[0], p[1]) != 0) {
		fprintf(stderr, "short version handshake failed\n");
		return 2;
	}
	unknown_v2(p[1], 0x4242u);
	if (outgoing(p[0], p[1], 0u, 0x4242u) != 0) {
		fprintf(stderr, "first v2 frame did not have sequence 0 and rx 0x4242\n");
		return 2;
	}
	if (outgoing(p[0], p[1], 1u, 0x4242u) != 0) {
		fprintf(stderr, "second v2 frame did not have sequence 1\n");
		return 2;
	}
	/* Reconnecting starts the version handshake again, then v2 at zero. */
	if (handshake(p[0], p[1]) != 0) {
		fprintf(stderr, "reconnect version handshake failed\n");
		return 3;
	}
	unknown_v2(p[1], 0x1357u);
	if (outgoing(p[0], p[1], 0u, 0x1357u) != 0) {
		fprintf(stderr, "reconnected first v2 frame did not have sequence 0 and rx 0x1357\n");
		return 3;
	}
	if (outgoing(p[0], p[1], 1u, 0x1357u) != 0) {
		fprintf(stderr, "reconnected second v2 frame did not have sequence 1\n");
		return 3;
	}
	close(p[0]);
	close(p[1]);
	return 0;
}
