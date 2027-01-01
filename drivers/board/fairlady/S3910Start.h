// SPDX-License-Identifier: MIT
// contact4g only. PLZ110 C.25, AA616 / S3910. The CPU0 HID kernel has no
// other RPMh client. No GPI, SE DMA, SMMU programming or PMIC NVM access.
#include <pexpert/device_tree.h>

static const unsigned plz_engine_config[] = {
	SE_IRQ_EN, SE_GENI_CGC_CTRL, SE_DMA_GENERAL_CFG, GENI_OUTPUT_CTRL,
	SE_GENI_RX_WATERMARK_REG, SE_GENI_RX_RFR_WATERMARK_REG, SE_GENI_TX_WATERMARK_REG,
	SE_GENI_M_IRQ_EN, SE_GENI_S_IRQ_EN, SE_SPI_LOOPBACK, SE_SPI_DEMUX_SEL, SE_SPI_CPHA,
	SE_SPI_CPOL, SE_SPI_DEMUX_OUTPUT_INV, SE_SPI_TRANS_CFG, SE_GENI_CLK_SEL,
	GENI_SER_M_CLK_CFG, 0x278, SE_GENI_TX_PACKING_CFG0, SE_GENI_TX_PACKING_CFG1,
	SE_GENI_RX_PACKING_CFG0, SE_GENI_RX_PACKING_CFG1, SE_GENI_BYTE_GRAN, SE_SPI_WORD_LEN,
	SE_SPI_TX_TRANS_LEN, SE_SPI_RX_TRANS_LEN,
};
#define PLZ_ENGINE_WORDS (sizeof(plz_engine_config) / sizeof(plz_engine_config[0]))
static struct {
	struct plz_rail rails;
	struct window writer;
	unsigned step, tcs, triggered, completed, restored, avdd, touched, pads;
	unsigned attn_reset, attn_response, attn_scan;
	unsigned attn_low_ms, pin_sense, wake_rx, pmic_status;
	unsigned transfer_before, transfer_after, egpio_capable, egpio_enabled, egpio_selected;
	uint32_t initial[6], config[PLZ_ENGINE_WORDS];
	bool request, clock, captured;
} contact;

static bool plz_contact_enabled(void)
{
	uint32_t id = 0;
	DTEntry node;
	const void *raw;
	unsigned size;
	if (SecureDTLookupEntry(NULL, "/chosen", &node) != kSuccess ||
	    SecureDTGetProperty(node, "fairlady-s3910-power", &raw, &size) != kSuccess ||
	    size != sizeof(id)) return false;
	memcpy(&id, raw, size);
	return id == 0x390;
}

static bool plz_tcs_set(struct window *w, unsigned off, unsigned value)
{
	write_reg(w, off, value);
	for (int i = 0; i < 500; ++i) {
		if (read_reg(w, off) == value) return true;
		pause_us(NULL, 1);
	}
	return false;
}

static bool plz_tcs_free(struct window *rsc, unsigned i)
{
	unsigned t = 0xd00 + i * 0x2a0;
	unsigned status = read_reg(rsc, t + 0x28);
	return status && status != UINT32_MAX && !(read_reg(rsc, 0xd04) & (1u << i)) &&
	    !read_reg(rsc, t + 0x20) && !read_reg(rsc, t + 0x24) && !read_reg(rsc, t + 0x2c);
}

/* One active-only request. The PMIC7 LDO mode AUTO maps to OPM (5).
 * Never program a sleep/wake slot or send a disable request to L4B:
 * the initial AP vote is not readable from the aggregated rail state. */
static __attribute__((noinline)) int plz_request_vddi(void)
{
	struct window rsc = {0x18920000, 0x10000, 0};
	const struct plz_rail *s = &contact.rails;
	if (s->resource != 0x40800 || s->rsc_id != 0x40300 || s->layout != 0x800c8104 ||
	    !s->idle || !touch_requested() || !hakios_plz_thermal_ready()) return -19;
	rsc.va = ml_io_map_unmappable(rsc.pa, rsc.size, VM_WIMG_IO);
	if (!rsc.va) return -12;
	int rc = -16;
	unsigned slot = 0;
	if (read_reg(&rsc, 0) != s->rsc_id || read_reg(&rsc, 12) != s->layout) goto done;
	while (slot < 3 && (!(s->idle & (1u << slot)) || !plz_active_available(&rsc, slot))) ++slot;
	if (slot == 3) goto done;
	contact.tcs = slot + 1;
	const unsigned t = 0xd00 + slot * 0x2a0, bit = 1u << slot;
	const unsigned msg[3][3] = {{0x10108, s->resource, 1800},
	    {0x10108, s->resource + 8, 5}, {0x10108, s->resource + 4, 1}};
	unsigned saved[3][3], irq = read_reg(&rsc, 0xd00), stale = 0;
	if (irq == UINT32_MAX) goto done;
	for (unsigned i = 0; i < 3; i++) {
		unsigned state_word = read_reg(&rsc, t + 0x40 + i * 24);
		if (state_word == UINT32_MAX) goto done;
		if ((state_word & 0x10100) == 0x10100) stale |= 1u << i;
		for (unsigned j = 0; j < 3; j++)
			saved[i][j] = read_reg(&rsc, t + 0x34 + i * 24 + j * 4);
	}
	if (!plz_active_available(&rsc, slot) || read_reg(&rsc, 0xd00) != irq) goto done;
	rc = -5;
	if (!plz_tcs_set(&rsc, 0xd00, irq & ~bit)) goto irq_out;
	/* Disarm a finished AMC without replaying any of its commands. Clear
	 * TRIGGER before MODE_ENABLE as required by rpmh-rsc.c. Only this
	 * active slot is ours. Do not change any wake or sleep requests. */
	if (!plz_active_available(&rsc, slot)) { rc = -16; goto irq_out; }
	unsigned old = read_reg(&rsc, t + 0x24);
	if ((old & (1u << 24)) && !plz_tcs_set(&rsc, t + 0x24, old & ~(1u << 24))) goto irq_out;
	if (!plz_tcs_set(&rsc, t + 0x24, 0) || !plz_tcs_set(&rsc, t + 0x2c, 0) ||
	    !plz_tcs_set(&rsc, t + 0x20, 0) || !plz_tcs_free(&rsc, slot)) goto irq_out;
	for (unsigned i = 0; i < 3; i++) {
		for (unsigned j = 0; j < 3; j++) {
			if (!plz_tcs_set(&rsc, t + 0x34 + i * 24 + j * 4, msg[i][j])) goto cleanup;
		}
	}
	if (!plz_tcs_set(&rsc, t + 0x20, 7) || !plz_tcs_set(&rsc, t + 0x2c, 7) ||
	    !plz_tcs_set(&rsc, t + 0x24, 1u << 16)) goto cleanup;
	if (read_reg(&rsc, 0xd04) & bit) { rc = -16; goto cleanup; }
	contact.triggered = 1;
	write_reg(&rsc, t + 0x24, (1u << 24) | (1u << 16));
	rc = -110;
	for (unsigned n = 0; n < 20000; ++n) {
		unsigned mask = 0;
		for (unsigned i = 0; i < 3; i++) {
			unsigned value = read_reg(&rsc, t + 0x40 + 24 * i);
			if (value != UINT32_MAX && (value & 0x10100) == 0x10100) mask |= 1u << i;
		}
		unsigned idle = read_reg(&rsc, t + 0x28);
		unsigned pending = read_reg(&rsc, 0xd04);
		/* Old command status can survive in an unused slot. Count only
		 * fresh completion bits or an observed new transaction. */
		stale &= mask;
		if (!idle || (pending != UINT32_MAX && (pending & bit))) stale = 0;
		contact.completed = mask & ~stale;
		if (idle && idle != UINT32_MAX && contact.completed == 7) { rc = 0; break; }
		pause_us(NULL, 5);
	}
	/* Never reprogram a live command. Leave restoration visibly incomplete
	 * if the hardware has not stopped by the deadline. */
	if (rc) {
		unsigned idle = read_reg(&rsc, t + 0x28);
		if (!idle || idle == UINT32_MAX) goto irq_out;
	}
cleanup:;
	/* Clear TRIGGER before MODE_ENABLE, then remove this payload. */
	bool ok = true;
	if (contact.triggered) ok = plz_tcs_set(&rsc, t + 0x24, 1u << 16);
	if (!ok || !plz_tcs_set(&rsc, t + 0x24, 0) || !plz_tcs_set(&rsc, t + 0x2c, 0) ||
	    !plz_tcs_set(&rsc, t + 0x20, 0)) { rc = -5; goto irq_out; }
	for (unsigned i = 0; i < 3; i++)
		for (unsigned j = 0; j < 3; j++)
			ok &= plz_tcs_set(&rsc, t + 0x34 + i * 24 + j * 4, saved[i][j]);
	if (contact.triggered && (read_reg(&rsc, 0xd04) & bit)) write_reg(&rsc, 0xd08, bit);
	if (ok && plz_tcs_free(&rsc, slot)) contact.restored |= 1;
	else rc = -5;
irq_out:;
	unsigned now = read_reg(&rsc, 0xd00);
	if (now != UINT32_MAX && plz_tcs_set(&rsc, 0xd00, (now & ~bit) | (irq & bit)))
		contact.restored |= 2;
	else rc = -5;
done:
	release_window(&rsc);
	return rc;
}

/* PMH0110 GPIO9 only. The C.25 V8 table and EE0 ownership are rechecked
 * under the shared arbiter lock, including on the way back. */
static bool plz_is_gpio9(void)
{
	const struct plz_rail *s = &contact.rails;
	return s->valid == 31 && s->identity == 0x1015 && s->own == 1 &&
	    s->matches == 1 && s->channel == 522 && s->channel < s->arb.channels &&
	    s->arb.version >> 28 == 8 && s->arb.map && !s->arb.system && !s->arb.first &&
	    (hakios_spmi_channel_map(&s->arb, s->channel) >> 8) == 0x390 &&
	    hakios_spmi_channel_owner(&s->arb, s->channel) == 0;
}

static bool plz_gpio9_set(unsigned reg, unsigned previous, unsigned value)
{
	if (!contact.writer.va || !((reg == 0x41 && ((previous == 2 && value == 1) ||
	    (previous == 1 && value == 2))) || (reg == 0x44 && ((previous == 1 && value == 0x80) ||
	    (previous == 0x80 && value == 1))))) return false;
	const struct plz_rail *s = &contact.rails;
	vm_offset_t obs = hakios_spmi_observer(&s->arb, s->channel);
	uint8_t data = 0;
	hakios_spmi_lock();
	bool ok = plz_is_gpio9() && !hakios_spmi_read(obs, (uint8_t)reg, &data, 1);
	if (ok && data == previous) {
		ok = !hakios_spmi_write(contact.writer.va, (uint8_t)reg, (uint8_t)value) &&
		    !hakios_spmi_read(obs, (uint8_t)reg, &data, 1);
	}
	hakios_spmi_unlock();
	return ok && data == value;
}

static bool plz_gpio9_matches(bool on)
{
	const struct plz_rail *s = &contact.rails;
	if (!plz_is_gpio9()) return false;
	vm_offset_t obs = hakios_spmi_observer(&s->arb, s->channel);
	/* pinconf-groups: normal, VIN1, pull-down, push-pull, medium.
	 * Keep 0x42 unchanged; the active Android configuration uses 4. */
	const uint8_t expected[7] = {1, on ? 1 : 2, 4, 0, on ? 0x80 : 1, 2, 0x80};
	uint8_t id[2], data;
	if (!plz_read_pin(obs, 4, id, 2) || id[0] != 0x10 || id[1] != 0x15) return false;
	for (unsigned i = 0; i < 7; ++i) {
		if (!plz_read_pin(obs, (uint8_t)(0x40 + i), &data, 1) || data != expected[i])
			return false;
	}
	return true;
}

static bool plz_start_ready(void)
{
	return touch_requested() && hakios_plz_thermal_ready() &&
	    running_branches() == 31 && inherited_clock(31) == 0;
}

static bool plz_save_engine(void)
{
	if (!plz_start_ready() || !contact.clock || spi.use_dma ||
	    read_reg(&win[SE], SE_GENI_STATUS) || read_reg(&win[SE], SE_GENI_DMA_MODE_EN) ||
	    read_reg(&win[SE], SE_GSI_EVENT_EN) || !plz_gpio9_matches(false)) return false;
	for (unsigned i = 0; i < PLZ_ENGINE_WORDS; ++i) {
		contact.config[i] = read_reg(&win[SE], plz_engine_config[i]);
		if (contact.config[i] == UINT32_MAX && i != 0) return false;
		if (plz_engine_config[i] == SE_SPI_TRANS_CFG) contact.transfer_before = contact.config[i];
	}
	contact.captured = true;
	contact.step = 2;
	return true;
}

static struct window *plz_pad(unsigned pin, unsigned *reg)
{
	*reg = (pin < 4 ? pin : pin - 4) * 4096;
	return pin < 4 ? &win[PINS] : &win[KEYS];
}

/* After GENI setup and before the first command. The C.25 HBP driver
 * polls the first response, and only gates normal scans on ATTN. */
static __attribute__((noinline)) int plz_start_touch(void)
{
	const struct plz_rail *s = &contact.rails;
	if (!plz_start_ready() || !plz_gpio9_matches(false)) return -16;
	contact.transfer_after = read_reg(&win[SE], SE_SPI_TRANS_CFG);
	if (contact.transfer_after != (contact.transfer_before & ~GENI_CS_TOGGLE)) return -5;
	for (unsigned i = 0; i < 6; ++i) {
		unsigned reg;
		struct window *w = plz_pad(i, &reg);
		contact.initial[i] = read_reg(w, reg);
		if ((contact.initial[i] & 0x3ffu) != 1) return -16;
		if (contact.initial[i] & (1u << 11)) contact.egpio_capable |= 1u << i;
		if (contact.initial[i] & (1u << 12)) contact.egpio_enabled |= 1u << i;
	}
	/* C.25 cold TLMM: only the four QUP4 SE0 pins have the eGPIO
	 * selector. Require exactly the observed idle state, not a running
	 * mux. GPIO158/159 have no such selector on the target. */
	if (contact.egpio_capable != 0x0f || contact.egpio_enabled ||
	    read_reg(&win[SE], SE_GENI_STATUS) || read_reg(&win[SE], SE_GENI_DMA_MODE_EN) ||
	    read_reg(&win[SE], SE_GSI_EVENT_EN)) return -16;
	if (read_reg(&win[KEYS], 0x1004) & 2u) return -16;
	/* C.25 chnls = 0x0c900000+4 MiB. Expose one V8 channel to this
	 * routine, not an arbiter-wide writer to the board. */
	uint32_t off = s->channel * ARB_V8_WRITE_CHANNEL;
	if (off > 0x400000 - ARB_V8_WRITE_CHANNEL) return -22;
	contact.writer = (struct window){0x0c900000u + off, ARB_V8_WRITE_CHANNEL, 0};
	contact.writer.va = ml_io_map_unmappable(contact.writer.pa, contact.writer.size, VM_WIMG_IO);
	if (!contact.writer.va) return -12;
	/* The original C.25 syna_dev_probe and syna_hw_power_on both
	 * select BUS, AVDD, VDDI, RESET, with 10/10/10/100 ms delays. */
	contact.step = 3;
	if (!plz_start_ready()) return -16;
	const unsigned config[] = {0x44,0x44,0x44,0x44,0xc3,0x2c0};
	for (unsigned i = 0; i < 6; ++i) {
		unsigned reg;
		struct window *w = plz_pad(i, &reg);
		if (read_reg(w, reg) != contact.initial[i]) return -16;
		/* msm_pinmux_set_mux: when bit 11 is present, a normal local
		 * function (here qup4_se0_l0..l3) selects TLMM via bit 12. */
		uint32_t value = (contact.initial[i] & ~0x3ffu) | config[i];
		if (i < 4) value |= 1u << 12;
		contact.pads++;
		write_reg(w, reg, value);
		uint32_t actual = read_reg(w, reg);
		if (actual != value) return -5;
		if (actual & (1u << 12)) contact.egpio_selected |= 1u << i;
	}
	if (contact.egpio_selected != 15) return -5;
	write_reg(&win[KEYS], 0x1004, 0);
	pause_ms(NULL, 10);
	contact.step = 4;
	if (!plz_start_ready() || !plz_gpio9_matches(false) ||
	    (read_reg(&win[KEYS], 0x1004) & 2u)) return -16;
	contact.touched = 1;
	if (!plz_gpio9_set(0x41, 2, 1)) return -5;
	contact.touched = 2;
	if (!plz_gpio9_set(0x44, 1, 0x80) || !plz_gpio9_matches(true)) return -5;
	contact.avdd = 1;
	pause_ms(NULL, 10);
	contact.step = 5;
	int rc = plz_request_vddi();
	if (rc) return rc;
	pause_ms(NULL, 10);
	contact.step = 6;
	if (!plz_start_ready() || !plz_gpio9_matches(true) ||
	    (read_reg(&win[KEYS], 0x1004) & 2u)) return -16;
	uint8_t rt;
	if (plz_read_pin(hakios_spmi_observer(&s->arb, s->channel), 0x10, &rt, 1))
		contact.pmic_status = 0x100u | rt; /* RT_STS; output-only pad, not a voltmeter */
	write_reg(&win[KEYS], 0x1004, 2);
	for (unsigned i = 0; i < 100; ++i) {
		pause_ms(NULL, 1);
		if (!(read_reg(&win[KEYS], 4) & 1u)) contact.attn_low_ms++;
	}
	for (unsigned i = 0; i < 6; ++i) {
		unsigned reg;
		struct window *w = plz_pad(i, &reg);
		contact.pin_sense |= (read_reg(w, reg + 4) & 3u) << (2*i);
	}
	if (!pins_ready()) return -5;
	contact.step = 7;
	contact.attn_reset = !(read_reg(&win[KEYS], 4) & 1u);
	return plz_start_ready() ? 0 : -16;
}

static __attribute__((noinline)) void plz_finish_touch(void)
{
	if (!contact.request) return;
	bool pads = true, ok = true;
	if (contact.pads == 6) {
		write_reg(&win[KEYS], 0x1004, 0);
		pads = !(read_reg(&win[KEYS], 0x1004) & 2u);
	}
	for (unsigned i = contact.pads; i > 0; --i) {
		unsigned reg;
		struct window *w = plz_pad(i - 1, &reg);
		write_reg(w, reg, contact.initial[i-1]);
		pads &= read_reg(w, reg) == contact.initial[i-1];
	}
	if (contact.pads && pads) contact.restored |= 4;
	if (contact.touched >= 2) ok = plz_gpio9_set(0x44, 0x80, 1);
	if (ok && contact.touched) ok = plz_gpio9_set(0x41, 1, 2);
	if (contact.touched && ok && plz_gpio9_matches(false)) contact.restored |= 8;
	release_window(&contact.writer);
	if (contact.captured && !read_reg(&win[SE], SE_GENI_STATUS)) {
		ok = true;
		for (unsigned i = PLZ_ENGINE_WORDS; i > 0; --i) {
			unsigned reg = plz_engine_config[i-1];
			write_reg(&win[SE], reg, contact.config[i-1]);
			ok &= read_reg(&win[SE], reg) == contact.config[i-1];
		}
		if (ok) contact.restored |= 16;
	}
	if (contact.clock) {
		unsigned after = 0;
		if (plz_release_clock(&after) && after == 15) contact.restored |= 32;
	}
	hakios_say("\nplz-contact %x %x %x %x %x %x %x %x %x %x %x\n",
	    contact.step, contact.tcs, contact.triggered, contact.completed, contact.avdd,
	    contact.pads, contact.restored, ctrl.version, ctrl.mode, ctrl.command, ctrl.code);
	hakios_say("\nplz-hbp %x %x %x %x %x %x %x %x %x\n", hbp_detect, hbp_header,
	    contact.attn_reset, contact.attn_response, contact.attn_scan,
	    spi.snap_valid ? 1u : 0u, spi.snap_irq, spi.snap_status, ctrl.length);
	hakios_say("\nplz-lines %x %x %x %x\n", contact.attn_low_ms, contact.pin_sense,
	    contact.wake_rx, contact.pmic_status);
	hakios_say("\nplz-config %x %x %x %x %x\n", contact.transfer_before, contact.transfer_after,
	    contact.egpio_capable, contact.egpio_enabled, contact.egpio_selected);
}
