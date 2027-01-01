// SPDX-License-Identifier: BSD-2-Clause-Patent
// The same range selection runs against the handoff DT in PEI and against
// actual exported blobs in the host tool. Never use a size from the SKU.
#include "Handoff.h"
#include "Gen8Profile.h"
#ifdef PLZ_HOST
#include <stdint.h>
#include <stddef.h>
#include <libfdt.h>
typedef uint64_t UINT64;
typedef uint32_t UINT32;
typedef unsigned char UINT8;
typedef int INT32;
#define FdtGetProp fdt_getprop
#define FdtPathOffset fdt_path_offset
#define FdtFirstSubnode fdt_first_subnode
#define FdtNextSubnode fdt_next_subnode
#define FdtStringListSearch fdt_stringlist_search
#define FdtGetNumberOfReserveMapEntries fdt_num_mem_rsv
#define FdtGetReserveMapEntry fdt_get_mem_rsv
#else
#include <Uefi.h>
#include <Library/FdtLib.h>
// Present in the same BaseFdtLib as the EDK II wrappers but not wrapped.
extern int fdt_check_full(const void *, UINTN);
#endif

struct extent {
    UINT64 lo, hi;
};
struct list {
    struct extent *v;
    unsigned cap, count;
};

static UINT64 be(const UINT8 *p, unsigned n) {
    UINT64 value = 0;
    while (n--)
        value = (value << 8) | *p++;
    return value;
}

static int push(struct list *l, UINT64 lo, UINT64 n) {
    if (!n) return 1;
    if (n > ~(UINT64)0 - lo || l->count == l->cap) return 0;
    unsigned i = l->count++;
    while (i && lo < l->v[i - 1].lo) {
        l->v[i] = l->v[i - 1];
        --i;
    }
    l->v[i] = (struct extent){lo, lo + n};
    return 1;
}

static int cells(const void *fdt, INT32 node, const char *name) {
    INT32 n;
    const UINT8 *p = FdtGetProp(fdt, node, name, &n);
    return p && n == 4 && be(p, 4) == 2;
}

static int matches(const void *fdt, INT32 node, const char *name, const UINT32 *values, unsigned count) {
    INT32 n;
    const UINT8 *p = FdtGetProp(fdt, node, name, &n);
    if (!p || n != (INT32)count * 4) return 0;
    for (unsigned i = 0; i < count; i++)
        if (be(p + 4 * i, 4) != values[i]) return 0;
    return 1;
}

/* Advisory only for CPU bring-up. For a later gen8 kernel, accept only
 * the v2 layout and the common C.25 votes. No access to fuses or MMIO. */
static void kgsl(const void *fdt, struct plz_report *r) {
    static const UINT32 levels[][3] = {PLZ_G8_OPPS};
    static const UINT32 bus[] = {PLZ_G8_DDR};
    static const UINT32 gmu[] = {475000000, 56, 575000000, 64, 700000000, 128, 750000000, 256};
    static const UINT32 gpu_reg[] = {0, 0x3d00000, 0, 0x40000,   0, 0x3d50000, 0, 0x10000,    0, 0x3d61000,
                                     0, 0x3000,    0, 0x3d9e000, 0, 0x2000,    0, 0x11100000, 0, 0x80000};
    static const UINT32 iommu[] = {0, 0x3da0000, 0, 0x40000};
    static const UINT32 fw[] = {0, 0x9959a000, 0, 0x2000};
    INT32 p = FdtPathOffset(fdt, "/soc/qcom,kgsl-3d0@3d00000"), n;
    r->kgsl_chip = r->kgsl_profile = 0;
    if (p < 0) return;
    const UINT8 *chip = FdtGetProp(fdt, p, "qcom,chipid", &n);
    if (!chip || n != 4) return;
    r->kgsl_chip = (UINT32)be(chip, 4);
    if (r->kgsl_chip != PLZ_G8_V2 || FdtStringListSearch(fdt, p, "qcom,gpu-model", "Adreno840v2") < 0 ||
        (FdtStringListSearch(fdt, p, "status", "okay") < 0 &&
         FdtStringListSearch(fdt, p, "status", "ok") < 0) ||
        !matches(fdt, p, "reg", gpu_reg, sizeof(gpu_reg) / 4) ||
        !matches(fdt, p, "qcom,bus-table-ddr", bus, sizeof(bus) / 4))
        return;
    INT32 a = FdtPathOffset(fdt, "/soc/qcom,gmu@3d37000");
    INT32 b = FdtPathOffset(fdt, "/soc/kgsl-smmu@3da0000");
    INT32 c = FdtPathOffset(fdt, "/reserved-memory/gpu_microcode_region@9959a000");
    if (a < 0 || b < 0 || c < 0 || !matches(fdt, a, "qcom,gmu-freq-table", gmu, sizeof(gmu) / 4) ||
        !matches(fdt, b, "reg", iommu, 4) || !matches(fdt, c, "reg", fw, 4))
        return;
    INT32 bins = FdtPathOffset(fdt, "/soc/qcom,kgsl-3d0@3d00000/qcom,gpu-pwrlevel-bins");
    if (bins < 0) return;
    unsigned count = 0;
    INT32 bin;
    for (bin = FdtFirstSubnode(fdt, bins); bin >= 0; bin = FdtNextSubnode(fdt, bin)) {
        unsigned seen = 0;
        INT32 node;
        if (++count > 4) return;
        for (node = FdtFirstSubnode(fdt, bin); node >= 0; node = FdtNextSubnode(fdt, node)) {
            for (unsigned i = 0; i < sizeof(levels) / sizeof(levels[0]); i++) {
                if (!matches(fdt, node, "qcom,gpu-freq", &levels[i][0], 1)) continue;
                if ((seen & (1u << i)) || !matches(fdt, node, "qcom,level", &levels[i][1], 1) ||
                    !matches(fdt, node, "qcom,bus-freq", &levels[i][2], 1))
                    return;
                seen |= 1u << i;
            }
        }
        if (node != -FDT_ERR_NOTFOUND || seen != (1u << (sizeof(levels) / sizeof(levels[0]))) - 1u) return;
    }
    if (bin == -FDT_ERR_NOTFOUND && count == 4) r->kgsl_profile = 1;
}

static int regs(struct list *l, const void *fdt, INT32 node) {
    INT32 n;
    const UINT8 *p = FdtGetProp(fdt, node, "reg", &n);
    if (!p) return n == -FDT_ERR_NOTFOUND;
    if (n <= 0 || n % 16) return 0;
    for (INT32 i = 0; i < n; i += 16)
        if (!push(l, be(p + i, 8), be(p + i + 8, 8))) return 0;
    return 1;
}

// Constrain this profile to verified contiguous RAM. The upper GiB stays
// outside the claim. Keep 128 MiB of allocator headroom above the claim.
static void consider(struct plz_report *r, UINT64 lo, UINT64 hi, UINT64 ceiling, UINT64 needed) {
    if (lo < 4 * PLZ_GIB) lo = 4 * PLZ_GIB;
    if (hi > ceiling) hi = ceiling;
    if (hi > PLZ_XNU_LIMIT) hi = PLZ_XNU_LIMIT;
    if (hi <= lo) return;
    lo = (lo + PLZ_GIB - 1) & ~(PLZ_GIB - 1);
    if (hi <= lo) return;
    UINT64 free_bytes = hi - lo;
    if (free_bytes >= needed && !r->bank_bytes) {
        r->bank_start = lo;
        r->bank_bytes = needed;
    }
}

unsigned PlzPlan(const void *fdt, unsigned bytes, unsigned gib, struct plz_report *r) {
    struct extent banks[48], avoid[192];
    struct list ram = {banks, 48, 0}, reserved = {avoid, 192, 0};
    INT32 node, n;
    unsigned memory_nodes = 0;
    int fixed_memory = 1;
    r->bank_start = r->bank_bytes = 0;
    r->memory_count = r->reserved_count = r->dynamic_count = 0;
    r->kgsl_chip = r->kgsl_profile = r->inputs = r->io_valid = 0;
    r->initrd_start = r->initrd_end = 0;
    if (!fdt || bytes < 40 || bytes > 0x1000000 || fdt_check_full(fdt, bytes) ||
        be((const UINT8 *)fdt + 4, 4) != bytes || gib < 4 || gib > 12)
        return PLZ_FDT_HEADER;
    INT32 soc = FdtPathOffset(fdt, "/soc/hbp@0");
    if (soc < 0 || FdtStringListSearch(fdt, soc, "hbp,project", "fairlady") < 0 ||
        FdtStringListSearch(fdt, 0, "compatible", "qcom,canoe") < 0)
        return PLZ_FDT_BOARD;
    int splash = FdtPathOffset(fdt, "/reserved-memory/splash_region");
    if (splash < 0) return PLZ_FDT_BOARD;
    const UINT8 *p = FdtGetProp(fdt, splash, "reg", &n);
    if (!p || n != 16 || be(p, 8) != 0xfc800000ULL || be(p + 8, 8) != 0x02b00000ULL) return PLZ_FDT_BOARD;
    kgsl(fdt, r);
    r->inputs = PlzInputTree(fdt);
    r->io_valid = PlzIoTree(fdt, bytes);
    INT32 res = FdtPathOffset(fdt, "/reserved-memory"), chosen = FdtPathOffset(fdt, "/chosen");
    if (res < 0 || chosen < 0 || !cells(fdt, 0, "#address-cells") || !cells(fdt, 0, "#size-cells") ||
        !cells(fdt, res, "#address-cells") || !cells(fdt, res, "#size-cells") ||
        FdtGetProp(fdt, chosen, "linux,usable-memory-range", &n))
        return PLZ_FDT_LAYOUT;
    for (node = FdtFirstSubnode(fdt, 0); node >= 0; node = FdtNextSubnode(fdt, node)) {
        if (FdtStringListSearch(fdt, node, "device_type", "memory") < 0) continue;
        if (FdtGetProp(fdt, node, "status", &n) && FdtStringListSearch(fdt, node, "status", "okay") < 0 &&
            FdtStringListSearch(fdt, node, "status", "ok") < 0)
            continue;
        if (FdtGetProp(fdt, node, "linux,usable-memory", &n) || !regs(&ram, fdt, node)) return PLZ_FDT_MEMORY;
        ++memory_nodes;
        if (FdtGetProp(fdt, node, "hotpluggable", &n) || FdtGetProp(fdt, node, "numa-node-id", &n))
            fixed_memory = 0;
    }
    if (node != -FDT_ERR_NOTFOUND) return PLZ_FDT_LAYOUT;
    for (node = FdtFirstSubnode(fdt, res); node >= 0; node = FdtNextSubnode(fdt, node)) {
        unsigned before = reserved.count;
        if (!regs(&reserved, fdt, node)) return PLZ_FDT_LAYOUT;
        // size/alloc-ranges describes an OS allocation request, not a
        // physical address. Count these independently of fixed carveouts.
        if (before == reserved.count) r->dynamic_count++;
    }
    if (node != -FDT_ERR_NOTFOUND) return PLZ_FDT_LAYOUT;
    int count = (int)FdtGetNumberOfReserveMapEntries(fdt);
    if (count < 0 || count > 192) return PLZ_FDT_LAYOUT;
    for (int i = 0; i < count; i++) {
        UINT64 addr, size;
        if (FdtGetReserveMapEntry(fdt, i, &addr, &size) || !push(&reserved, addr, size))
            return PLZ_FDT_LAYOUT;
    }
    const UINT8 *start = FdtGetProp(fdt, chosen, "linux,initrd-start", &n);
    INT32 end_n;
    const UINT8 *end = FdtGetProp(fdt, chosen, "linux,initrd-end", &end_n);
    if (start || end) {
        if (!start || !end || (n != 4 && n != 8) || n != end_n || be(end, n) < be(start, n) ||
            !push(&reserved, be(start, n), be(end, n) - be(start, n)))
            return PLZ_FDT_LAYOUT;
        r->initrd_start = be(start, n);
        r->initrd_end = be(end, n);
    }
    r->memory_count = ram.count;
    r->reserved_count = reserved.count;
    if (!ram.count) return PLZ_FDT_MEMORY;
    UINT64 total = 0;
    for (unsigned i = 0; i < ram.count; i++) {
        if (i < PLZ_BANKS) {
            r->ram[i][0] = banks[i].lo;
            r->ram[i][1] = banks[i].hi;
        }
        if ((i && banks[i].lo < banks[i - 1].hi) || banks[i].hi > (1ULL << 40) || (banks[i].lo & 4095) ||
            (banks[i].hi & 4095))
            return PLZ_FDT_MEMORY;
        total += banks[i].hi - banks[i].lo;
    }
    if (total > 16 * PLZ_GIB || total <= PLZ_GIB) return PLZ_FDT_MEMORY;
#ifdef FAIRLADY_C25
    // The gap between two reserved-memory nodes need not be assigned to
    // the OS. Require positive evidence from /memory for the entire XNUP
    // area, including the second, larger read from boot_a via UFS.
    int covered = 0;
    for (unsigned i = 0; i < ram.count; ++i)
        if (banks[i].lo <= PLZ_PHONE_INFO && banks[i].hi >= PLZ_PHONE_LIMIT) covered = 1;
    if (!covered) return PLZ_FDT_MEMORY;
    for (unsigned i = 0; i < reserved.count; ++i)
        if (avoid[i].lo < PLZ_PHONE_LIMIT && avoid[i].hi > PLZ_PHONE_INFO) return PLZ_IMAGE_RANGE;
#endif
    UINT64 ceiling = banks[ram.count - 1].hi - PLZ_GIB;
    UINT64 needed = (UINT64)gib * PLZ_GIB + PLZ_EFI_SPARE;
    for (unsigned i = 0; i < ram.count; i++) {
        UINT64 a = banks[i].lo, b = banks[i].hi;
        // The C.25 PLZ110 /memory reg lists its upper 8 GiB before the
        // preceding 5 GiB. The running kernel reports a single System RAM
        // span across the join. Coalesce exact neighbours after sorting
        // and validation, before subtracting every reservation. Keep the
        // original tuples in the report. Never round across a gap.
        if (memory_nodes == 1 && fixed_memory && a >= 4 * PLZ_GIB) {
            while (i + 1 < ram.count && b == banks[i + 1].lo) b = banks[++i].hi;
        }
        for (unsigned j = 0; j < reserved.count && a < b; j++) {
            if (avoid[j].hi <= a) continue;
            if (avoid[j].lo >= b) break;
            consider(r, a, avoid[j].lo, ceiling, needed);
            a = avoid[j].hi;
        }
        consider(r, a, b, ceiling, needed);
    }
    return r->bank_bytes ? PLZ_OK : PLZ_NO_WINDOW;
}

static UINT32 handle(const void *fdt, INT32 node) {
    INT32 n;
    const UINT8 *p = FdtGetProp(fdt, node, "phandle", &n);
    return p && n == 4 ? (UINT32)be(p, 4) : 0;
}

/* Check ownership references as well as numbers. The memory-region phandle
 * differs across the C.25 steppings. The GCC ID order follows clock-names.
 * C.25 gcc-canoe.ko .data relocations identify the branch registers. */
int PlzIoTree(const void *fdt, unsigned bytes) {
    static const UINT32 main_reg[] = {0, 0xa600000, 0, 0x100000, 0, 0x1fc6000, 0, 4};
    static const UINT32 core_reg[] = {0, 0xa600000, 0, 0xd93c};
    static const UINT32 irq[] = {0, 133, 4};
    static const UINT32 smmu_reg[] = {0, 0x15000000, 0, 0x100000};
    static const UINT32 gcc_reg[] = {0, 0x100000, 0, 0x1f4200};
    if (!fdt || bytes < 40 || bytes > 0x1000000 || fdt_check_full(fdt, bytes) ||
        be((const UINT8 *)fdt + 4, 4) != bytes) return 0;
    // Validate all seven sensor blocks and the C.25 bus and SMMU layout
    // before publishing the board's TSENS handoff. No MMIO in this check.
    static const char *const tm[] = {
        "/soc/tsens0@c229000", "/soc/tsens1@c22a000", "/soc/tsens2@c22b000",
        "/soc/tsens3@c22c000", "/soc/tsens4@c22d000", "/soc/tsens5@c22e000",
        "/soc/tsens6@c22f000"
    };
    static const UINT32 count[] = {5, 12, 7, 4, 8, 12, 7};
    for (unsigned i = 0; i < 7; i++) {
        INT32 node = FdtPathOffset(fdt, tm[i]), size;
        if (node < 0 || FdtStringListSearch(fdt, node, "compatible", "qcom,tsens-v2") < 0 ||
            !matches(fdt, node, "#qcom,sensors", &count[i], 1) ||
            (FdtGetProp(fdt, node, "status", &size) && FdtStringListSearch(fdt,node,"status","okay") < 0))
            return 0;
        const UINT8 *reg = FdtGetProp(fdt, node, "reg", &size);
        if (!reg || size < 16 || (size % 16) || be(reg, 8) != 0xc229000 + i*4096 ||
            be(reg+8, 8) != 0x1ff) return 0;
    }
    INT32 parent = FdtPathOffset(fdt, "/soc/ssusb@a600000");
    INT32 usb = FdtPathOffset(fdt, "/soc/ssusb@a600000/dwc3@a600000");
    INT32 smmu = FdtPathOffset(fdt, "/soc/apps-smmu@15000000");
    INT32 gcc = FdtPathOffset(fdt, "/soc/clock-controller@100000");
    INT32 mem = FdtPathOffset(fdt, "/soc/dwc3_mem_region"), n;
    const INT32 nodes[] = {parent, usb, smmu, gcc, mem};
    for (unsigned i = 0; i < sizeof(nodes)/sizeof(nodes[0]); i++) {
        INT32 node = nodes[i];
        if (node < 0 || (FdtGetProp(fdt, node, "status", &n) &&
            FdtStringListSearch(fdt, node, "status", "okay") < 0 &&
            FdtStringListSearch(fdt, node, "status", "ok") < 0)) return 0;
    }
    UINT32 g = handle(fdt, gcc), s = handle(fdt, smmu), m = handle(fdt, mem);
    const UINT32 clocks[] = {g, 173, g, 11, g, 3, g, 175, g, 178};
    const UINT32 domains[] = {g, 4}, stream[] = {s, 0x40, 0};
    return g && s && m && g != s && g != m && s != m &&
        FdtStringListSearch(fdt, parent, "compatible", "qcom,dwc-usb3-msm") >= 0 &&
        FdtStringListSearch(fdt, usb, "compatible", "snps,dwc3") >= 0 &&
        FdtStringListSearch(fdt, usb, "maximum-speed", "high-speed") == 0 &&
        FdtStringListSearch(fdt, usb, "dr_mode", "otg") == 0 &&
        FdtStringListSearch(fdt, usb, "qcom,iommu-dma", "atomic") == 0 &&
        FdtStringListSearch(fdt, smmu, "compatible", "qcom,qsmmu-v500") >= 0 &&
        FdtStringListSearch(fdt, gcc, "compatible", "qcom,canoe-gcc") >= 0 &&
        FdtGetProp(fdt, usb, "dma-coherent", &n) && n == 0 &&
        FdtGetProp(fdt, smmu, "dma-coherent", &n) && n == 0 &&
        matches(fdt, parent, "reg", main_reg, 8) && matches(fdt, usb, "reg", core_reg, 4) &&
        matches(fdt, smmu, "reg", smmu_reg, 4) && matches(fdt, gcc, "reg", gcc_reg, 4) &&
        matches(fdt, parent, "clocks", clocks, 10) && matches(fdt, parent, "power-domains", domains, 2) &&
        matches(fdt, usb, "iommus", stream, 3) && matches(fdt, usb, "interrupts", irq, 3) &&
        matches(fdt, usb, "memory-region", &m, 1);
}

static int prefix(const UINT8 *s, unsigned n, const char *word) {
    unsigned i = 0;
    while (word[i]) {
        if (i == n || s[i] != (UINT8)word[i]) return 0;
        ++i;
    }
    return 1;
}

/* Both static panel entries have qcom,dsi-display-active. Only the explicit
 * primary selection can authorize the AA616/S3910 test. The driver parses
 * the portion before ':' (OnePlus dsi_display.c, lines 2961 and 6602). */
static unsigned selected_panel(const void *fdt) {
    static const char key[] = "msm_drm.dsi_display0=";
    INT32 chosen = FdtPathOffset(fdt, "/chosen"), n;
    if (chosen < 0) return PLZ_WIRED;
    const UINT8 *s = FdtGetProp(fdt, chosen, "bootargs", &n);
    if (!s || n < 1 || n > 65536 || s[n-1]) return PLZ_WIRED;
    unsigned found = PLZ_WIRED;
    for (unsigned i = 0; i < (unsigned)n-1;) {
        if (!s[i]) return PLZ_WIRED;
        if (s[i] == ' ' || s[i] == '\t') { i++; continue; }
        unsigned start = i;
        while (i < (unsigned)n-1 && s[i] && s[i] != ' ' && s[i] != '\t') ++i;
        if (!prefix(s+start,i-start,key)) continue;
        if (found != PLZ_WIRED) return PLZ_WIRED;
        start += sizeof(key)-1;
        if (prefix(s+start,i-start,"qcom,mdss_dsi_panel_AA616_P_7_A0020_dsc_cmd:") ||
            prefix(s+start,i-start,"dsi_panel_AA616_P_7_A0020_dsc_cmd:")) found = PLZ_AA616;
        else if (prefix(s+start,i-start,"qcom,mdss_dsi_panel_AC285_P_7_A0020_dsc_cmd:") ||
                 prefix(s+start,i-start,"dsi_panel_AC285_P_7_A0020_dsc_cmd:")) found = PLZ_AC285;
        else return PLZ_WIRED;
    }
    return found;
}

unsigned PlzInputTree(const void *fdt) {
    // Caller is PlzPlan, after fdt_check_full and the board test.
#define QUP4 "/soc/qcom,qupv3_4_geni_se@1ac0000"
#define SPI19 QUP4 "/spi@1a80000"
#define SPMI "/soc/arbiter@c400000"
#define BUS SPMI "/spmi@c426000"
#define PON BUS "/pmk8850@0/pon_hlos@1300"
    INT32 engine = FdtPathOffset(fdt, SPI19), wrap = FdtPathOffset(fdt, QUP4);
    INT32 hbp = FdtPathOffset(fdt, SPI19 "/hbp_spi@0"), chip = FdtPathOffset(fdt, "/soc/synaptics@0");
    INT32 arb = FdtPathOffset(fdt, SPMI), bus = FdtPathOffset(fdt, BUS);
    INT32 power = FdtPathOffset(fdt, PON "/pwrkey"), up = FdtPathOffset(fdt, PON "/resin");
    INT32 gpio = FdtPathOffset(fdt, BUS "/pmh0101@1/pinctrl@8800");
    INT32 down = FdtPathOffset(fdt, "/soc/gpio_keys/vol_down"), tlmm = FdtPathOffset(fdt, "/soc/pinctrl@f000000");
    INT32 gcc = FdtPathOffset(fdt, "/soc/clock-controller@100000"), aliases = FdtPathOffset(fdt, "/aliases");
    const INT32 nodes[] = {engine, wrap, hbp, chip, arb, bus, power, up, gpio, down, tlmm, gcc, aliases};
    for (unsigned i=0; i<sizeof(nodes)/sizeof(nodes[0]); ++i) {
        INT32 node=nodes[i], n;
        if (node < 0 || (FdtGetProp(fdt,node,"status",&n) &&
            FdtStringListSearch(fdt,node,"status","ok") < 0 &&
            FdtStringListSearch(fdt,node,"status","okay") < 0)) return 0;
    }
    UINT32 g=handle(fdt,gcc), i=handle(fdt,hbp), pin=handle(fdt,tlmm), bank=handle(fdt,gpio);
    if (!g || !i || !pin || !bank || FdtStringListSearch(fdt,aliases,"spi19",SPI19) != 0 ||
        FdtStringListSearch(fdt,hbp,"compatible","oplus,hbp_spi_bus") < 0 ||
        FdtStringListSearch(fdt,chip,"device,chip_name","synaptics-s3910") < 0 ||
        FdtStringListSearch(fdt,gcc,"compatible","qcom,canoe-gcc") < 0) return 0;
#define CHECK(node,key,...) do { const UINT32 values[] = {__VA_ARGS__}; \
        if (!matches(fdt,node,key,values,sizeof(values)/sizeof(values[0]))) return 0; } while(0)
    CHECK(gcc,"reg",0,0x100000,0,0x1f4200);
    CHECK(tlmm,"reg",0,0xf000000,0,0x202000);
    CHECK(engine,"clocks",g,128);
    CHECK(wrap,"clocks",g,146,g,147);
    CHECK(engine,"reg",0x1a80000,0x4000);
    CHECK(wrap,"reg",0,0x1ac0000,0,0x2000);
    CHECK(hbp,"reg",0);
    CHECK(hbp,"spi-max-frequency",19000000);
    CHECK(chip,"device,attached_bus",i);
    CHECK(chip,"irq-gpio",pin,158,0x2008);
    CHECK(arb,"reg",0,0xc400000,0,0x3000,0,0xc900000,0,0x400000,0,0xc4c0000,0,0x400000,0,0xc403000,0,0x8000);
    CHECK(bus,"reg",0,0xc426000,0,0x4000,0,0xc8c0000,0,0x10000,0,0xc42a000,0,0x8000);
    CHECK(arb,"qcom,ee",0);
    CHECK(power,"interrupts",0,0x13,7,3);
    CHECK(power,"linux,code",116);
    CHECK(up,"interrupts",0,0x13,6,3);
    CHECK(up,"linux,code",115);
    CHECK(down,"linux,code",114);
    CHECK(gpio,"reg",0x8800);
    CHECK(down,"gpios",bank,6,1);
#undef CHECK
#undef QUP4
#undef SPI19
#undef SPMI
#undef BUS
#undef PON
    return selected_panel(fdt);
}
