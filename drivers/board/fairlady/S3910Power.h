// SPDX-License-Identifier: MIT
// Cold-state observations for the C.25 AA616 diagnostic. Included only
// by touch_plz110.c in the HID kernel. No rail, TCS or pad writes.
#include "../mmio.h"
#include "../spmi.h"

struct plz_rail {
	struct hakios_spmi arb;
	uint32_t resource, rsc_id, layout, idle;
	uint32_t matches, own, channel, identity, pin0, pin1;
	unsigned valid;
};

/* The AOP publishes a 144-byte header, eight 16-byte slave descriptors
 * starting at byte 8 and 24-byte resource records. Header-relative offsets
 * are little endian. Only accept one VRM entry for this regulator. */
static uint32_t plz_vddi_resource(void)
{
	struct window db = {0x81c60000, 0x20000, 0};
	db.va = ml_io_map_unmappable(db.pa, db.size, VM_WIMG_WCOMB);
	if (!db.va) return 0;
	unsigned hits = 0;
	uint32_t rail = 0;
	if (read_reg(&db, 4) != 0x0c0330dbu) goto out;
	for (unsigned n = 0; n < 8; ++n) {
		unsigned off = 8 + 16 * n;
		uint32_t head = read_reg(&db, off);
		if (!(head & 65535)) continue;
		unsigned begin = 144 + (head >> 16);
		unsigned count = read_reg(&db, off + 4) >> 16;
		if ((begin & 3) || begin > db.size || count > (db.size - begin) / 24) {
			rail = 0;
			goto out;
		}
		for (unsigned i = 0; i < count; ++i) {
			unsigned at = begin + 24 * i;
			/* L4B_E0 followed by two NUL bytes */
			if (read_reg(&db, at) != 0x5f42344c || read_reg(&db, at + 4) != 0x3045) continue;
			++hits;
			if ((head & 65535) == 4) rail = read_reg(&db, at + 16);
		}
	}
out:
	release_window(&db);
	return hits == 1 && (rail & 0xffff000f) == 0x40000 ? rail : 0;
}

/* DRV2, channel 0, active-only. Mu uses RPMh before the kernel starts.
 * An idle TCS can still have its previous command mask and mode set.
 * Follow C.25 rpmh-rsc.c find_free_tcs(), never take a pending IRQ. */
static bool plz_active_available(struct window *rsc, unsigned i)
{
	if (i >= 3) return false;
	unsigned t = 0xd00 + i * 0x2a0;
	uint32_t status = read_reg(rsc, t + 0x28);
	if (!status || status == UINT32_MAX || (read_reg(rsc, 0xd04) & (1u << i))) return false;
	uint32_t control = read_reg(rsc, t + 0x24);
	uint32_t masks = read_reg(rsc, t + 0x20) | read_reg(rsc, t + 0x2c);
	if (!control && !masks) return true;
	if (control & ~((1u << 16) | (1u << 24)) || masks & ~0xffffu) return false;
	pause_us(NULL, 10);
	return read_reg(rsc, t + 0x28) == status && !(read_reg(rsc, 0xd04) & (1u << i)) &&
	    read_reg(rsc, t + 0x24) == control &&
	    (read_reg(rsc, t + 0x20) | read_reg(rsc, t + 0x2c)) == masks;
}

/* DRV2, channel 0. Snapshot the three active TCS slots only when the
 * hardware revision and counts match the layout we can decode. */
static void plz_rsc_status(struct plz_rail *s)
{
	struct window rsc = {0x18920000, 0x10000, 0};
	rsc.va = ml_io_map_unmappable(rsc.pa, rsc.size, VM_WIMG_IO);
	if (!rsc.va) return;
	s->rsc_id = read_reg(&rsc, 0);
	s->layout = read_reg(&rsc, 12);
	unsigned rev = (s->rsc_id >> 16) & 255;
	unsigned slots = (s->layout >> 12) & 63;
	unsigned cmds = s->layout >> 27;
	if (rev >= 2 && rev <= 4 && slots >= 3 && slots <= 16 && cmds >= 3 && cmds <= 16) {
		for (unsigned i = 0; i < 3; ++i) {
			if (s->rsc_id != 0x40300 || s->layout != 0x800c8104) break;
			for (unsigned attempt = 0; attempt < 100; ++attempt) {
				if (plz_active_available(&rsc, i)) {
					s->idle |= 1u << i;
					break;
				}
				pause_us(NULL, 1);
			}
			if (!s->idle) {
				unsigned t = 0xd00 + i * 0x2a0;
				hakios_say("PLZ110: active TCS %u status=%x irq=%x mode=%x wait=%x enabled=%x\n",
				    i, read_reg(&rsc, t + 0x28), read_reg(&rsc, 0xd04), read_reg(&rsc, t + 0x24),
				    read_reg(&rsc, t + 0x20), read_reg(&rsc, t + 0x2c));
			}
		}
		s->valid |= 2u;
	}
	release_window(&rsc);
}

static bool plz_read_pin(vm_offset_t observer, uint8_t reg, uint8_t *p, unsigned count)
{
	hakios_spmi_lock();
	const char *error = hakios_spmi_read(observer, reg, p, count);
	hakios_spmi_unlock();
	return !error;
}

static void plz_avdd_status(struct plz_rail *s)
{
	/* Bus 0, PMH0110 SID=3, GPIO9 at 0x8800 + 8 * 0x100. Use only the
	 * observer here even when bus 1 clients have a channel base. */
	const struct hakios_board *b = hakios_board();
	struct hakios_spmi arb = {0};
	if (!b || b->spmi.core != 0x0c400000 || b->spmi.channel_map != 0x0c403000 ||
	    b->spmi.cnfg != 0x0c42a000 || b->spmi.observer != 0x0c4c0000 ||
	    b->spmi.bus || b->spmi.ee || (b->spmi.channels && b->spmi.channels != 0x0c900000) ||
	    !hakios_spmi_map(&arb) ||
	    !arb.map || arb.version >> 28 != 8 || arb.first || arb.system) return;
	for (unsigned i = 0; i < arb.channels; ++i) {
		if ((hakios_spmi_channel_map(&arb, i) >> 8) != 0x390) continue;
		++s->matches;
		if (!hakios_spmi_channel_owner(&arb, i)) {
			++s->own;
			s->channel = i;
		}
	}
	s->valid |= 4u;
	if (s->own != 1) return;
	vm_offset_t obs = hakios_spmi_observer(&arb, s->channel);
	uint8_t id[2], again[2], config[7] = {0};
	if (!plz_read_pin(obs, 4, id, 2) || !plz_read_pin(obs, 4, again, 2) ||
	    memcmp(id, again, sizeof(id))) return;
	s->identity = (unsigned)id[0] << 8 | id[1];
	s->valid |= 8u;
	if (id[0] != 0x10 || id[1] < 0x10 || id[1] > 0x15) return;
	for (unsigned i = 0; i < sizeof(config); ++i)
		if (!plz_read_pin(obs, (uint8_t)(0x40 + i), config + i, 1)) return;
	s->pin0 = config[0] | (unsigned)config[1] << 8 | (unsigned)config[2] << 16 | (unsigned)config[3] << 24;
	s->pin1 = config[4] | (unsigned)config[5] << 8 | (unsigned)config[6] << 16;
	s->arb = arb;
	s->valid |= 16u;
}

#define PLZ_QUP_VOTES (31u << 22)
#define PLZ_VOTE_REG 0x52018u

static bool plz_release_clock(unsigned *after)
{
	struct window *gcc = &win[GCC];
	uint32_t current = read_reg(gcc, PLZ_VOTE_REG);
	if (current == UINT32_MAX) return false;
	write_reg(gcc, PLZ_VOTE_REG, current & ~PLZ_QUP_VOTES);
	bool restored = read_reg(gcc, PLZ_VOTE_REG) == (current & ~PLZ_QUP_VOTES);
	for (unsigned n = 0; n < 1000; ++n) {
		*after = running_branches();
		if (*after == 15) break;
		pause_us(NULL, 10);
	}
	return restored;
}

#include "S3910Start.h"

/* A separate cold observation: enable the five QUP4 branch votes, read
 * the serial-engine capabilities, then put the votes back. Do not select
 * a new root clock, touch DMA channels, configure the pads or issue SPI.
 * All five bits were clear on hid4g-01. Reject a different initial state. */
static __attribute__((noinline)) void plz_engine_probe(const struct plz_rail *s)
{
	struct window *gcc = &win[GCC];
	struct geni_spi engine = {0};
	unsigned stage = 0, after = 0, restored = 0, xo = 255, clocks = 0;
	uint32_t dma = 0, gsi = 0, initial = 0;
	if (s->valid != 31 || s->identity != 0x1015 || s->resource != 0x40800 ||
	    s->matches != 1 || s->own != 1 || s->rsc_id != 0x40300 || s->layout != 0x800c8104 ||
	    observed.released || observed.clocks != 15 || !touch_requested() ||
	    !hakios_plz_thermal_ready()) goto done;
	for (unsigned i = 0; i < 6; ++i) if (observed.pad[i] != 1) goto done;
	initial = read_reg(gcc, PLZ_VOTE_REG);
	if ((initial & PLZ_QUP_VOTES) || read_reg(gcc, 0xa9004) != 0x88004000u ||
	    read_reg(gcc, 0xa9028) != 0x21 || (read_reg(gcc, 0xa9014) & 1u) ||
	    running_branches() != 15 || read_reg(gcc, PLZ_VOTE_REG) != initial) goto done;
	stage = 1;
	write_reg(gcc, PLZ_VOTE_REG, initial | PLZ_QUP_VOTES);
	if (read_reg(gcc, PLZ_VOTE_REG) != (initial | PLZ_QUP_VOTES)) goto release;
	stage = 2;
	for (unsigned n = 0; n < 1000; ++n) {
		clocks = running_branches();
		if (clocks == 31) break;
		pause_us(NULL, 10);
	}
	if (clocks != 31) goto release;
	stage = 3;
	int sel = inherited_clock(clocks);
	if (sel >= 0) xo = (unsigned)sel;
	for (unsigned i = SE; i < NWINDOWS; ++i) {
		win[i].va = ml_io_map_unmappable(win[i].pa, win[i].size, VM_WIMG_IO);
		if (!win[i].va) goto release;
	}
	if (running_branches() != 31) goto release;
	stage = 4;
	engine.se = (struct geni_io){&win[SE], read_reg, NULL, NULL};
	engine.wrapper = (struct geni_io){&win[WRAPPER], read_reg, NULL, NULL};
	if (geni_spi_read_info(&engine)) goto release;
	dma = read_reg(&win[SE], SE_GENI_DMA_MODE_EN);
	gsi = read_reg(&win[SE], SE_GSI_EVENT_EN);
	stage = 5;
	/* Carry the already qualified clock through only in contact4g. */
	if (contact.request && !dma && !gsi && !xo && s->channel == 522 &&
	    s->pin0 == 0x40201 && s->pin1 == 0x800201 && s->idle &&
	    engine.info.qup_hw_version == 0x40030000 && engine.info.fw_revision == 0x102 &&
	    engine.info.hw_param0 == 0x202029e4 && !engine.info.geni_status && !engine.info.if_disable) {
		contact.rails = *s;
		contact.clock = true;
		contact.step = 1;
		restored = 2; /* retained for the bounded active reader */
		after = clocks;
		goto done;
	}
release:
	restored = plz_release_clock(&after);
done:
	hakios_say("\nplz-engine %x %x %x %x %x %x %x %x %x %x %x %x\n",
	    stage, clocks, xo, engine.info.qup_hw_version, engine.info.fw_revision,
	    engine.info.if_disable, engine.info.geni_status, engine.info.hw_param0,
	    dma, gsi, restored, after);
}

static __attribute__((noinline)) void plz_supply_snapshot(void)
{
	struct plz_rail s = {0};
	if (!hakios_plz_thermal_ready() || !touch_requested()) return;
	s.resource = plz_vddi_resource();
	if (s.resource) s.valid |= 1u;
	plz_rsc_status(&s);
	plz_avdd_status(&s);
	hakios_say("\nplz-supply %x %x %x %x %x %x %x %x %x %x %x %x %x %x %x\n",
	    s.valid, s.resource, s.rsc_id, s.layout, s.idle, s.matches, s.own, s.channel,
	    s.identity, s.pin0, s.pin1, (read_reg(&win[GCC], 0x52018) >> 22) & 31,
	    read_reg(&win[GCC], 0xa9004), read_reg(&win[GCC], 0xa9018), read_reg(&win[GCC], 0xa9028));
	plz_engine_probe(&s);
}
