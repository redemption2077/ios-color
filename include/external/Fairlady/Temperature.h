/* SPDX-License-Identifier: MIT
 * C.25 SoC sensor coverage only. No cell, case or USB connector estimate.
 * Stop on missing sensors, stale samples or the temperature limit.
 */
#ifndef PLZ_TEMPERATURE_H
#define PLZ_TEMPERATURE_H
#define PLZ_TEMP_LIMIT 650  /* tenths of one degree C */
#define PLZ_TEMP_COUNTS 5, 12, 7, 4, 8, 12, 7
#define PLZ_TEMP_CONTROLLERS 0x7fu
#define PLZ_TEMP_STALE_NS 3000000000ULL

enum plz_temp_fault {
	PLZ_TEMP_OK, PLZ_TEMP_LAYOUT, PLZ_TEMP_COVERAGE, PLZ_TEMP_LOST,
	PLZ_TEMP_HOT, PLZ_TEMP_STALE
};
struct plz_temp_sample {
	unsigned short last, peak;
	unsigned char controllers, valid, fault, samples;
};
_Static_assert(sizeof(struct plz_temp_sample) == 8, "PLZ110 temperature ABI");
#endif
