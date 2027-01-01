// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef HAKIOS_PLZ_GEN8_PROFILE
#define HAKIOS_PLZ_GEN8_PROFILE
/* Conservative subset of triples present in *every* 25821 v2 power bin
 * in PLZ110 C.25. Keep indexes 2 and 5 at 222 and 422 MHz for gen8's
 * governor. A zero vote is added by the driver, not taken from the DT. */
#define PLZ_G8_V2 0x44050a01u
#define PLZ_G8_LIMIT_INDEX 5u
#define PLZ_G8_OPPS                                                                                                              \
	{160000000, 0x32, 1}, {222000000, 0x34, 1}, {342000000, 0x38, 2}, {382000000, 0x3c, 2}, {422000000, 0x40, 3},            \
	    {500000000, 0x50, 3}, {578000000, 0x80, 3}, {646000000, 0x90, 5}, {726000000, 0xc0, 5}, {826000000, 0xe0, 7},        \
	    {902000000, 0x100, 7}, {1000000000, 0x180, 9}
#define PLZ_G8_DDR 0, 2136718, 5285156, 6074218, 6671875, 8171875, 10687500, 12449218, 14398437, 16500000, 18671875, 20832031
#endif
