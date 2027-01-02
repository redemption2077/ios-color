// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef HAKIOS_PLZ_GEN8_PROFILE
#define HAKIOS_PLZ_GEN8_PROFILE
/* Conservative subset of triples present in *every* 25821 v2 power bin
 * in PLZ110 C.25. Keep indexes 2 and 5 at 222 and 422 MHz for gen8's
 * governor. A zero vote is added by the driver, not taken from the DT. */
#define PLZ_G8_V2 0x44050a01u
#define PLZ_G8_START_INDEX 5u  /* 422 MHz until the governor takes over */
#define PLZ_G8_LIMIT_INDEX 9u  /* 726 MHz on PLZ110 (index 10 on popsicle) */
#define PLZ_G8_OPPS                                                                                                              \
	{160000000, 0x32, 1}, {222000000, 0x34, 1}, {342000000, 0x38, 2}, {382000000, 0x3c, 2}, {422000000, 0x40, 3},            \
	    {500000000, 0x50, 3}, {578000000, 0x80, 3}, {646000000, 0x90, 5}, {726000000, 0xc0, 5}, {826000000, 0xe0, 7},        \
	    {902000000, 0x100, 7}, {1000000000, 0x180, 9}
#define PLZ_G8_DDR 0, 2136718, 5285156, 6074218, 6671875, 8171875, 10687500, 12449218, 14398437, 16500000, 18671875, 20832031

/* Hottest TSENS reading in tenths of a degree. Reduce the active ceiling
 * to 646, 578 and finally 422 MHz before the independent 65 C stop.
 * Hysteresis avoids switching at a boundary on every sample. */
static inline unsigned
plz_g8_guard(unsigned previous, unsigned tenths)
{
	if (!tenths || tenths >= 600 || (previous >= 4 && tenths >= 580)) return 4;
	if (tenths >= 580 || (previous >= 2 && tenths >= 560)) return 2;
	if (tenths >= 550 || (previous >= 1 && tenths >= 530)) return 1;
	return 0;
}
#endif
