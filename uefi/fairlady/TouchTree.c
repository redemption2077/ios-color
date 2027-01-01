// SPDX-License-Identifier: MIT
// Datasheet-independent binding checks against the original PLZ110 FDT.
// This file takes a DTB as its only input. Never dereference a device address.
#ifdef FAIRLADY_C25
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>
extern int fdt_check_full(const void *, UINTN);
typedef UINT32 uint32_t;
typedef UINT32 fdt32_t;
#define size_t UINTN
#define strlen AsciiStrLen
#define memcmp CompareMem
#define fdt_totalsize FdtTotalSize
#define fdt32_to_cpu Fdt32ToCpu
#define fdt_getprop FdtGetProp
#define fdt_path_offset FdtPathOffset
#define fdt_get_phandle FdtGetPhandle
#define fdt_node_offset_by_phandle FdtNodeOffsetByPhandle
#define fdt_stringlist_count FdtStringListCount
#define fdt_stringlist_search FdtStringListSearch
#define fdt_for_each_subnode FdtForEachSubnode
#define fdt_subnode_offset FdtSubnodeOffset
#else
#include <libfdt.h>
#include <stdint.h>
#include <string.h>
#endif

#define CHIP "/soc/synaptics@0"
#define RSC "/soc/rsc@18900000"
#define DRV RSC "/drv@2"
#define VRM DRV "/rpmh-regulator-l4b-e0"
#define RAIL VRM "/regulator-pmh0101-l4"
#define SID3 "/soc/arbiter@c400000/spmi@c426000/pmh0110@3"
#define PMIC SID3 "/pinctrl@8800"
#define SPI "/soc/qcom,qupv3_4_geni_se@1ac0000/spi@1a80000"
#define TLMM "/soc/pinctrl@f000000"

static int same(const void *tree, int n, const char *name, const char *want)
{
    int len;
    const char *p=fdt_getprop(tree,n,name,&len);
    return p && len>0 && (size_t)len==strlen(want)+1 && !memcmp(p,want,(size_t)len);
}

static int active(const void *tree, int n)
{
    int len;
    if (n<0) return 0;
    if (!fdt_getprop(tree,n,"status",&len)) return len==-FDT_ERR_NOTFOUND;
    return same(tree,n,"status","ok") || same(tree,n,"status","okay");
}

static int match(const void *tree, int n, const char *name, const uint32_t *values, unsigned words)
{
    int len;
    const fdt32_t *v=fdt_getprop(tree,n,name,&len);
    if (!v || len!=(int)(4*words)) return 0;
    for (unsigned i=0;i<words;i++) if (fdt32_to_cpu(v[i])!=values[i]) return 0;
    return 1;
}

static int flag(const void *tree, int n, const char *name, int set)
{
    int len;
    const void *p=fdt_getprop(tree,n,name,&len);
    return set ? p && len==0 : !p && len==-FDT_ERR_NOTFOUND;
}

#define CHECK(n,k,...) do { const uint32_t data[]={__VA_ARGS__}; \
    if (!match(tree,n,k,data,sizeof(data)/sizeof(*data))) return 0; } while (0)

static int pad(const void *tree, int n, const char *pin, const char *fn, unsigned strength)
{
    int mux=fdt_subnode_offset(tree,n,"mux");
    int config=fdt_subnode_offset(tree,n,"config");
    if (!active(tree,n) || !active(tree,mux) || !active(tree,config) ||
        !same(tree,mux,"pins",pin) || !same(tree,config,"pins",pin) ||
        !same(tree,mux,"function",fn)) return 0;
    CHECK(config,"drive-strength",strength);
    if (strength==4 && (!flag(tree,config,"bias-disable",1) ||
        !flag(tree,config,"bias-pull-up",0) || !flag(tree,config,"bias-pull-down",0))) return 0;
    return 1;
}

int PlzTouchTree(const void *tree, unsigned size)
{
    if (!tree || size<40 || size>0x1000000 ||
        fdt_check_full(tree,size) || fdt_totalsize(tree)!=size) return 0;
    int chip=fdt_path_offset(tree,CHIP), spi=fdt_path_offset(tree,SPI);
    int wrap=fdt_path_offset(tree,"/soc/qcom,qupv3_4_geni_se@1ac0000");
    int dma=fdt_path_offset(tree,"/soc/qcom,gpi-dma@1a00000");
    int smmu=fdt_path_offset(tree,"/soc/apps-smmu@15000000");
    int hbp=fdt_path_offset(tree,"/soc/hbp@0"), sid3=fdt_path_offset(tree,SID3);
    int rsc=fdt_path_offset(tree,RSC), drv=fdt_path_offset(tree,DRV);
    int vrm=fdt_path_offset(tree,VRM), rail=fdt_path_offset(tree,RAIL);
    int db=fdt_path_offset(tree,"/reserved-memory/aop_cmd_db_region@81c60000");
    int pmic=fdt_path_offset(tree,PMIC), channel=fdt_path_offset(tree,DRV "/channel@0");
    int tlmm=fdt_path_offset(tree,TLMM), pins=fdt_path_offset(tree,TLMM "/qupv3_se19_spi_pins");
    int irq=fdt_path_offset(tree,TLMM "/pmx_ts_int_active/ts_int_active");
    const int nodes[]={chip,spi,rsc,drv,vrm,rail,db,pmic,channel,tlmm,pins,irq,hbp,sid3};
    for (unsigned i=0;i<sizeof(nodes)/sizeof(*nodes);i++) if (!active(tree,nodes[i])) return 0;
    if (!same(tree,hbp,"hbp,project","fairlady") || !same(tree,hbp,"compatible","oplus,hbp_core") ||
        !same(tree,chip,"compatible","synaptics-tcm") || !fdt_get_phandle(tree,chip) ||
        !same(tree,pmic,"compatible","qcom,pmh0110-gpio") || !same(tree,sid3,"compatible","qcom,spmi-pmic") ||
        !same(tree,vrm,"compatible","qcom,rpmh-vrm-regulator") ||
        !same(tree,chip,"device,chip_name","synaptics-s3910") || !same(tree,vrm,"qcom,resource-name","L4B_E0") ||
        !same(tree,rail,"regulator-name","pmh0101_l4") || !same(tree,db,"compatible","qcom,cmd-db") ||
        !same(tree,rsc,"compatible","qcom,rpmh-rsc") || !same(tree,rsc,"label","apps_rsc") ||
        fdt_stringlist_search(tree,rsc,"reg-names","drv-2")!=2 || !fdt_get_phandle(tree,rail)) return 0;
    CHECK(hbp,"hbp,devices",fdt_get_phandle(tree,chip));
    CHECK(sid3,"reg",3,0);
    if (!active(tree,wrap) || !active(tree,smmu) || !active(tree,dma) ||
        !fdt_get_phandle(tree,dma) || !fdt_get_phandle(tree,smmu) ||
        !same(tree,wrap,"compatible","qcom,geni-se-qup") ||
        !same(tree,dma,"compatible","qcom,gpi-dma")) return 0;
    CHECK(wrap,"iommus",fdt_get_phandle(tree,smmu),0x523,0);
    CHECK(dma,"iommus",fdt_get_phandle(tree,smmu),0x536,0);
    uint32_t d=fdt_get_phandle(tree,dma);
    CHECK(spi,"dmas",d,0,0,1,64,2,d,1,0,1,64,2);
    CHECK(db,"reg",0,0x81c60000,0,0x20000);
    CHECK(rsc,"reg",0,0x18900000,0,65536,0,0x18910000,0,65536,0,0x18920000,0,65536);
    CHECK(drv,"qcom,drv-id",2);
    CHECK(drv,"qcom,tcs-offset",0xd00);
    CHECK(drv,"qcom,tcs-distance",0x2a0);
    CHECK(channel,"qcom,tcs-config",2,3,0,2,1,2,3,0,4,1);
    CHECK(chip,"power,vddi-supply",fdt_get_phandle(tree,rail));
    CHECK(chip,"power,vddi_volt",1800000,1800000);
    CHECK(chip,"device,resolution",19456,42240);
    CHECK(rail,"regulator-min-microvolt",1800000);
    CHECK(rail,"regulator-max-microvolt",1800000);
    CHECK(rail,"qcom,init-voltage",1800000);
    CHECK(pmic,"reg",0x8800);
    CHECK(chip,"spi,cs_active",0);
    if (!pad(tree,irq,"gpio158","gpio",8) || !fdt_get_phandle(tree,irq)) return 0;
    int padcfg=fdt_subnode_offset(tree,irq,"config");
    if (!flag(tree,padcfg,"bias-pull-up",1) || !flag(tree,padcfg,"input-enable",1)) return 0;

    static const char *const pin[]={"gpio48","gpio49","gpio50","gpio51"};
    static const char *const line[]={"qup4_se0_l0","qup4_se0_l1","qup4_se0_l2","qup4_se0_l3"};
    static const char *const state[]={"qupv3_se19_spi_miso_active","qupv3_se19_spi_mosi_active",
                                     "qupv3_se19_spi_clk_active","qupv3_se19_spi_cs_active"};
    uint32_t refs[4];
    for (unsigned i=0;i<4;i++) {
        int n=fdt_subnode_offset(tree,pins,state[i]);
        if (!pad(tree,n,pin[i],line[i],4) || !(refs[i]=fdt_get_phandle(tree,n))) return 0;
    }
    CHECK(spi,"pinctrl-0",refs[1],refs[0],refs[2],refs[3]);
    for (unsigned i=0;i<2;i++) {
        int avdd=fdt_subnode_offset(tree,pmic,i?"ts_gpio_avdd_off-state":"ts_gpio_avdd_on-state");
        int rst=fdt_path_offset(tree,i?TLMM "/pmx_ts_reset_idle/ts_reset_idle":
                                        TLMM "/pmx_ts_reset_active/ts_reset_active");
        if (!active(tree,avdd) || !same(tree,avdd,"pins","gpio9") || !same(tree,avdd,"function","normal") ||
            !pad(tree,rst,"gpio159","gpio",8) || !fdt_get_phandle(tree,rst) || !fdt_get_phandle(tree,avdd)) return 0;
        int cfg=fdt_subnode_offset(tree,rst,"config");
        if (!flag(tree,cfg,"bias-disable",1) || !flag(tree,cfg,"output-high",!i) || !flag(tree,cfg,"output-low",i) ||
            !flag(tree,avdd,"input-disable",1) || !flag(tree,avdd,"input-enable",0) ||
            !flag(tree,avdd,"output-enable",1) ||
            !flag(tree,avdd,"output-high",!i) || !flag(tree,avdd,"output-low",i)) return 0;
        CHECK(avdd,"power-source",1);
        CHECK(avdd,"qcom,drive-strength",2);
        CHECK(chip,i?"pinctrl-4":"pinctrl-3",fdt_get_phandle(tree,avdd));
        CHECK(chip,i?"pinctrl-2":"pinctrl-1",fdt_get_phandle(tree,rst));
        if (!i) CHECK(chip,"pinctrl-0",fdt_get_phandle(tree,irq),fdt_get_phandle(tree,rst));
    }
    return 1;
}

/* The PLZ110 handoff requires both PlzTouchTree and
 * PlzInputTree. Check the panel's selected regulators, not all the supply
 * references left over in the primary controller by older overlays. */
int PlzContactTree(const void *tree, unsigned size)
{
    if (!PlzTouchTree(tree,size)) return 0;
    int disp=fdt_path_offset(tree,"/soc/qcom,dsi-display-primary");
    int panel=fdt_path_offset(tree,"/soc/qcom,mdss_mdp@9800000/qcom,mdss_dsi_panel_AA616_P_7_A0020_dsc_cmd");
    int group=fdt_path_offset(tree,"/soc/oplus_dsi_panel_custom_pwr_supply");
    int vrm=fdt_path_offset(tree,VRM), rail=fdt_path_offset(tree,RAIL);
    int tlmm=fdt_path_offset(tree,TLMM);
    int arb=fdt_path_offset(tree,"/soc/arbiter@c400000");
    int bus=fdt_path_offset(tree,"/soc/arbiter@c400000/spmi@c426000");
    if (!active(tree,disp) || !active(tree,panel) || !active(tree,group) ||
        !active(tree,arb) || !active(tree,bus) || !fdt_get_phandle(tree,group) ||
        !fdt_get_phandle(tree,tlmm) || !same(tree,vrm,"qcom,regulator-type","pmic7-ldo") ||
        fdt_stringlist_count(tree,arb,"reg-names")!=4 ||
        fdt_stringlist_search(tree,arb,"reg-names","chnls")!=1 ||
        fdt_stringlist_search(tree,bus,"reg-names","chnl_owner")!=2 ||
        fdt_stringlist_count(tree,disp,"pinctrl-names")!=2 ||
        fdt_stringlist_search(tree,disp,"pinctrl-names","panel_active")!=0 ||
        fdt_stringlist_search(tree,disp,"pinctrl-names","panel_suspend")!=1) return 0;
    CHECK(arb,"reg",0,0xc400000,0,0x3000,0,0xc900000,0,0x400000,
          0,0xc4c0000,0,0x400000,0,0xc403000,0,0x8000);
    CHECK(arb,"qcom,ee",0);
    CHECK(vrm,"qcom,supported-modes",2,3);
    CHECK(rail,"qcom,init-mode",3);
    CHECK(rail,"qcom,set",3);
    CHECK(disp,"tvdd-supply",fdt_get_phandle(tree,rail));
    CHECK(panel,"qcom,platform-te-gpio",fdt_get_phandle(tree,tlmm),86,0);
    CHECK(panel,"qcom,platform-reset-gpio",fdt_get_phandle(tree,tlmm),171,0);
    CHECK(panel,"qcom,panel-supply-entries",fdt_get_phandle(tree,group));
    for (int i=0; i<2; ++i) {
        int te=fdt_path_offset(tree,i?TLMM "/pmx_sde_te/sde_te_suspend":TLMM "/pmx_sde_te/sde_te_active");
        int reset=fdt_path_offset(tree,i?TLMM "/pmx_sde/oplus_sde_dsi_suspend":TLMM "/pmx_sde/oplus_sde_dsi_active");
        if (!active(tree,te) || !active(tree,reset) || !fdt_get_phandle(tree,te) || !fdt_get_phandle(tree,reset)) return 0;
        CHECK(disp,i?"pinctrl-1":"pinctrl-0",fdt_get_phandle(tree,te),fdt_get_phandle(tree,reset));
        for (int j=0; j<2; ++j) {
            const char *child=j?"config":"mux";
            if (!same(tree,fdt_subnode_offset(tree,te,child),"pins","gpio86") ||
                !same(tree,fdt_subnode_offset(tree,reset,child),"pins","gpio171")) return 0;
        }
    }
    const char *const supply[]={"vddio","vdd","vci"};
    const char *const prop[]={"vddio-supply","vdd-supply","vci-supply"};
    const char *const ldo[]={"pmh0101_l12","pmh0101_l11","pmh0101_l13"};
    const uint32_t mv[]={1800000,1200000,3000000};
    unsigned seen=0;
    int entry;
    fdt_for_each_subnode(entry,tree,group) {
        unsigned k;
        for (k=0;k<3 && !same(tree,entry,"qcom,supply-name",supply[k]);k++) {}
        if (k==3 || !active(tree,entry) || (seen & (1u << k))) return 0;
        CHECK(entry,"qcom,supply-min-voltage",mv[k]);
        CHECK(entry,"qcom,supply-max-voltage",mv[k]);
        int len;
        const fdt32_t *v=fdt_getprop(tree,disp,prop[k],&len);
        if (!v || len!=4) return 0;
        int ref=fdt_node_offset_by_phandle(tree,fdt32_to_cpu(*v));
        if (!active(tree,ref) || !same(tree,ref,"regulator-name",ldo[k]) || ref==rail) return 0;
        seen |= 1u << k;
    }
    return entry==-FDT_ERR_NOTFOUND && seen==7;
}
