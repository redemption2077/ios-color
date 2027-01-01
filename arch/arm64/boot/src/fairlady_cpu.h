/* SPDX-License-Identifier: MIT
 * Arm ID registers as reported at the actual EL1 handoff. An Android
 * userspace feature list alone cannot authorize the native entry.
 */
#ifndef PLZ_CPU_H
#define PLZ_CPU_H

static unsigned plz_cpu_features(void)
{
    uint64_t isar0 = READ_SYSREG(ID_AA64ISAR0_EL1);
    uint64_t isar1 = READ_SYSREG(ID_AA64ISAR1_EL1);
    uint64_t isar2 = READ_SYSREG(S3_0_C0_C6_2);  /* ID_AA64ISAR2_EL1 */
    unsigned address = ((isar1 >> 4) & 0xff) || ((isar2 >> 12) & 15);
    unsigned generic = ((isar1 >> 24) & 0xff) || ((isar2 >> 8) & 15);
    return address | (generic << 1) | ((unsigned)((isar0 >> 60) == 1) << 2);
}

static efi_rng *plz_rng_protocol(void)
{
    static const efi_guid guid = EFI_RNG_PROTOCOL_GUID;
    efi_rng *rng = NULL;
    if (!BS || !BS->locate_protocol || EFI_ERROR(BS->locate_protocol(&guid, NULL, (void **)&rng)) ||
        !rng || !rng->get_rng) return NULL;
    return rng;
}

#if defined(FAIRLADY_C25)
/* Use the same success condition as ArmRndr() in MdePkg BaseRngLib.
 * Require successful output for every word. No counter/clock fallback. */
static int plz_random_bytes(void *dest, unsigned bytes)
{
    uint8_t *p = dest;
    if (plz_cpu_features() & 4) {
        while (bytes) {
            uint64_t word = 0, ok = 0;
            for (unsigned n = 0; n < 16 && !ok; n++) {
                __asm__ volatile("mrs %0, S3_3_C2_C4_0\n\tcset %1, ne"
                    : "=&r"(word), "=&r"(ok) : : "cc");
            }
            if (!ok) break;
            unsigned take = bytes < sizeof(word) ? bytes : sizeof(word);
            memcpy(p, &word, take);
            p += take;
            bytes -= take;
        }
        if (!bytes) return 1;
    }
    efi_rng *rng = plz_rng_protocol();
    return rng && !EFI_ERROR(rng->get_rng(rng, NULL, bytes, p));
}
#endif
#endif
