/* MT6785 clock/power observation and opt-in guarded CPU/CCI correction.
 * No regulator or GPU register writes.
 * Register locations: pinned Xiaomi MT6785 clk/cpufreq sources (docs/CPU.md).
 * Enable explicitly with begonia_perf_probe=1. This is not a DVFS governor.
 */
#include <kern/clock.h>
#include <mach/mach_types.h>
#include <machine/machine_routines.h>
#include <pexpert/pexpert.h>
#include <sys/systm.h>
#include "begonia_clock_policy.h"
extern vm_offset_t ml_io_map(vm_offset_t, vm_size_t);

static uint32_t
rd(vm_offset_t base, unsigned offset)
{
    return *(volatile uint32_t *)(base + offset);
}

/* AP WACS2 command channel: read and write commands. */
static void pw_wr(vm_offset_t base, unsigned offset, uint32_t value)
{
    *(volatile uint32_t *)(base+offset)=value;
    __asm__ volatile("dsb sy" ::: "memory");
}
static int pmic_write(vm_offset_t base, unsigned address, uint32_t value)
{
    if ((address&1) || address>0xfffe || (value&~0xffff)) return -1;
    uint32_t state=rd(base,0xc24);
    if (!(state&(1u<<22)) || ((state>>16)&7)!=0) return -1;
    pw_wr(base,0xc20,(1u<<31)|((address>>1)<<16)|(value&0xffff));
    for (unsigned i=0;i<1000;i++) {
        state=rd(base,0xc24);
        if (((state>>16)&7)==0) return 0;
        delay(10);
    }
    return -1;
}
static int pmic_read(vm_offset_t base, unsigned address, uint32_t *value)
{
    if ((address&1) || address>0xfffe) return -1;
    uint32_t state=rd(base,0xc24);
    if (!(state&(1u<<22)) || ((state>>16)&7)!=0) return -1;
    pw_wr(base,0xc20,(address>>1)<<16);
    for (unsigned i=0;i<1000;i++) {
        state=rd(base,0xc24);
        if (((state>>16)&7)==6) {
            *value=state&0xffff;
            pw_wr(base,0xc28,1);
            return 0;
        }
        delay(10);
    }
    return -1;
}
static void pmic_probe(void)
{
    vm_offset_t base=ml_io_map(0x1000d000,0x1000);
    uint32_t hw=0,sw=0;
    if (!base || pmic_read(base,8,&hw) || pmic_read(base,10,&sw)) {
        printf("BEGONIA PMIC: read channel unavailable; no regulator changes\n");return;
    }
    printf("BEGONIA PMIC: HWCID=%04x SWCID=%04x\n",hw,sw);
    if ((hw&0xff00)!=0x5900) {
        printf("BEGONIA PMIC: identity differs from MT6359; voltage reads skipped\n");return;
    }
    static const unsigned addresses[]={0x1726,0x1728,0x17a6,0x17a8,0x1e8e,0x1eac,0x15a6,0x15a8};
    for (unsigned i=0;i<sizeof(addresses)/sizeof(addresses[0]);i++) {
        uint32_t value=0;
        if (pmic_read(base,addresses[i],&value)) {
            printf("BEGONIA PMIC: read timeout at %04x; stopped\n",addresses[i]);return;
        }
        printf("BEGONIA PMIC: reg %04x=%04x\n",addresses[i],value);
    }
}

static int
pmic_step_up(vm_offset_t pw, unsigned set_reg, unsigned dbg_reg, unsigned shift, uint32_t want_sel, uint32_t *dbg_out)
{
    uint32_t cur = 0;
    if (pmic_read(pw, dbg_reg, &cur))
        return -1;
    if (((cur >> shift) & 0x7fu) >= want_sel) {
        if (dbg_out) *dbg_out = cur;
        return 0;
    }
    if (pmic_write(pw, set_reg, want_sel))
        return -1;
    for (int retry = 0; retry < 2000; retry++) {
        delay(50);
        if (!pmic_read(pw, dbg_reg, &cur) && ((cur >> shift) & 0x7fu) >= want_sel) {
            if (dbg_out) *dbg_out = cur;
            return 0;
        }
    }
    return -1;
}

static void
switch_cpu_pll(vm_offset_t pll, vm_offset_t div, unsigned pll_off, unsigned div_off, uint32_t cur_div, uint32_t new_pll)
{
    pw_wr(div, div_off, cur_div & ~(3u << 9));
    pw_wr(pll, pll_off, new_pll);
    delay(20);
    pw_wr(div, div_off, cur_div);
}

static void clock_correct(vm_offset_t pll, vm_offset_t div)
{
    uint32_t mode = 0;
    if (!PE_parse_boot_argn("begonia_cpu_boost", &mode, sizeof(mode)) || (mode != 1 && mode != 2))
        return;
    vm_offset_t pmic = ml_io_map(0x1000d000, 0x1000);
    uint32_t hw = 0, proc2 = 0, sram2 = 0, proc1 = 0, sram1 = 0;
    if (!pmic || pmic_read(pmic, 8, &hw) || hw != 0x5920 ||
        pmic_read(pmic, 0x17a6, &proc2) || pmic_read(pmic, 0x1eac, &sram2) ||
        pmic_read(pmic, 0x1726, &proc1) || pmic_read(pmic, 0x1e8e, &sram1)) {
        printf("BEGONIA CLOCK: voltage/identity unavailable; unchanged\n");
        return;
    }
    if (mode == 2) {
        /* Step SRAM rails up before VPROC bucks per MT6359 tracking constraints:
         * LL+CCI OPP 5: VSRAM_PROC2=1000.0mV (0x50), VPROC2=900.00mV (0x50) -> 1666/1032 MHz
         * BIG    OPP 5: VSRAM_PROC1=1050.0mV (0x58), VPROC1=950.00mV (0x58) -> 1690 MHz */
        if (pmic_step_up(pmic, 0x1b42, 0x1eac, 8, 0x50, &sram2) ||
            pmic_step_up(pmic, 0x17b2, 0x17a6, 0, 0x50, &proc2)) {
            printf("BEGONIA CLOCK: LL/CCI OPP 5 rail step failed (%04x/%04x)\n", proc2, sram2);
        }
        if (pmic_step_up(pmic, 0x1b40, 0x1e8e, 8, 0x58, &sram1) ||
            pmic_step_up(pmic, 0x172e, 0x1726, 0, 0x58, &proc1)) {
            printf("BEGONIA CLOCK: BIG OPP 5 rail step failed (%04x/%04x)\n", proc1, sram1);
        }
    }
    uint32_t cpu_uv = 400000 + (proc2 & 127) * 6250;
    uint32_t sram_uv = 500000 + ((sram2 >> 8) & 127) * 6250;
    uint32_t ll = rd(pll, 0x204), cci = rd(pll, 0x2a4);
    uint32_t ll_div = rd(div, 0x2a0), cci_div = rd(div, 0x2e0);
    uint32_t new_ll = 0, new_cci = 0, ll_mhz = 1275, cci_mhz = 875;
    int ll_ok = (mode == 2)
        ? begonia_ll_cci_opp_values(cpu_uv, sram_uv, ll, cci, &new_ll, &new_cci, &ll_mhz, &cci_mhz)
        : begonia_clock_values(cpu_uv, sram_uv, ll, cci, &new_ll, &new_cci);
    if (ll_div != 0x03110aff || cci_div != 0x83100aff || ll_ok != 0) {
        printf("BEGONIA CLOCK: unexpected A55/CCI clock/rail state (%u/%u uV); unchanged\n", cpu_uv, sram_uv);
    } else {
        /* Park on CLKSQ (mux0) while changing PCW, then restore ARMPLL (mux1). Raise interconnect first. */
        boolean_t interrupts = ml_set_interrupts_enabled(FALSE);
        switch_cpu_pll(pll, div, 0x2a4, 0x2e0, cci_div, new_cci);
        switch_cpu_pll(pll, div, 0x204, 0x2a0, ll_div, new_ll);
        ml_set_interrupts_enabled(interrupts);
        printf("BEGONIA CLOCK: A55 %08x->%08x (%uMHz) CCI %08x->%08x (%uMHz) rails %u/%u uV\n",
               ll, rd(pll, 0x204), ll_mhz, cci, rd(pll, 0x2a4), cci_mhz, cpu_uv, sram_uv);
    }

    uint32_t big_uv = 400000 + (proc1 & 127) * 6250;
    uint32_t big_sram_uv = 500000 + ((sram1 >> 8) & 127) * 6250;
    uint32_t big = rd(pll, 0x214), big_div = rd(div, 0x2a4), new_big = 0, big_mhz = 0;
    if (!begonia_big_opp_values(big_uv, big_sram_uv, big, big_div, &new_big, &big_mhz)) {
        boolean_t interrupts = ml_set_interrupts_enabled(FALSE);
        switch_cpu_pll(pll, div, 0x214, 0x2a4, big_div, new_big);
        ml_set_interrupts_enabled(interrupts);
        printf("BEGONIA CLOCK: BIG %08x->%08x (%uMHz) rails %u/%u uV\n",
               big, rd(pll, 0x214), big_mhz, big_uv, big_sram_uv);
    } else {
        printf("BEGONIA CLOCK: BIG kept %08x (div=%08x, %u/%u uV)\n", big, big_div, big_uv, big_sram_uv);
    }
}

static bool perf_arg_enabled(const char *name)
{
    uint32_t v = 0;
    if (PE_parse_boot_argn(name, &v, sizeof(v)) && v == 1)
        return true;
    return PE_parse_boot_argn("begonia_gpu", &v, sizeof(v)) && v == 1;
}

static int begonia_halt_restart(unsigned int type)
{
    uint32_t fn = (type == 1u || type == 4u) ? 0x84000009u : 0x84000008u; /* PSCI_SYSTEM_RESET / OFF */
    register uint64_t x0 __asm__("x0") = fn;
    register uint64_t x1 __asm__("x1") = 0;
    register uint64_t x2 __asm__("x2") = 0;
    register uint64_t x3 __asm__("x3") = 0;
    __asm__ volatile("smc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3) : "memory");
    return 0;
}

void
begonia_perf_init(void)
{
    extern int (*PE_halt_restart)(unsigned int type);
    PE_halt_restart = begonia_halt_restart;
    if (!perf_arg_enabled("begonia_perf_probe"))
        return;
    vm_offset_t pll = ml_io_map(0x1000c000, 0x1000);
    vm_offset_t div = ml_io_map(0x0c53a000, 0x1000);
    vm_offset_t spm = ml_io_map(0x10006000, 0x1000);
    if (!pll || !div || !spm) {
        printf("BEGONIA PERF: mapping failed; no register access\n");
        return;
    }
    /* Report raw mux/divider state: PLL output alone is not CPU clock rate. */
    printf("BEGONIA PERF: MPIDR=%llx MIDR=%llx CNTFRQ=%llu\n",
        __builtin_arm_rsr64("MPIDR_EL1"), __builtin_arm_rsr64("MIDR_EL1"),
        __builtin_arm_rsr64("CNTFRQ_EL0"));
    printf("BEGONIA PERF: LL pll=%08x div=%08x BIG pll=%08x div=%08x CCI pll=%08x div=%08x\n",
        rd(pll, 0x204), rd(div, 0x2a0), rd(pll, 0x214), rd(div, 0x2a4),
        rd(pll, 0x2a4), rd(div, 0x2e0));
    printf("BEGONIA PERF: MFG pll_con0=%08x pll_con1=%08x pll_power=%08x SPM=%08x/%08x\n",
        rd(pll, 0x250), rd(pll, 0x254), rd(pll, 0x25c), rd(spm, 0x160), rd(spm, 0x164));
    /* Do not read 0x13040000: a powered-down Mali can fault/hang the CPU.
     * Power/clock/bus-protection ownership must be established first. */
    printf("BEGONIA PERF: Mali MMIO untouched; no DVFS or power-state changes\n");
    pmic_probe();
    clock_correct(pll,div);
    if(perf_arg_enabled("begonia_gpu_probe")) {
        extern void begonia_mali_probe_opp(uint32_t,uint32_t,int,uint32_t,uint32_t);
        vm_offset_t pw=ml_io_map(0x1000d000,0x1000);
        uint32_t hw=0,gv=0,ge=0,sv=0,se=0,req_mhz=0;
        if (!PE_parse_boot_argn("begonia_gpu_mhz", &req_mhz, sizeof(req_mhz)))
            req_mhz = 735;
        if(pw && !pmic_read(pw,8,&hw) && hw==0x5920 &&
           !pmic_read(pw,0x15a6,&gv) && !pmic_read(pw,0x15a8,&ge) &&
           !pmic_read(pw,0x14a6,&sv) && !pmic_read(pw,0x14a8,&se)) {
            uint32_t sram_uv = 400000 + (sv & 127) * 6250;
            struct beg_gpu_opp opp = { 270000u, 612500u, 0x22u, 0u };
            (void)begonia_gpu_opp_select(req_mhz, sram_uv, &opp);
            printf("BEGONIA GPU: rail readbacks core=%04x/%04x SRAM=%04x/%04x (target %u MHz @ %u mV)\n",
                   gv, ge, sv, se, opp.khz / 1000u, opp.uv / 1000u);
            if ((se & 1) == 0 && !pmic_write(pw, 0x14a8, se | 1)) {
                delay(200);
                (void)pmic_read(pw, 0x14a8, &se);
            }
            if ((ge & 1) == 0 && !pmic_write(pw, 0x15a8, ge | 1)) {
                delay(200);
                (void)pmic_read(pw, 0x15a8, &ge);
            }
            if ((gv & 0x7fu) < opp.vsel) {
                if (!pmic_step_up(pw, 0x15ac, 0x15a6, 0, opp.vsel, &gv)) {
                    printf("BEGONIA GPU: raised core rail to %u.%02u mV (reg 15a6=%04x)\n",
                           (400000u + (gv & 127u) * 6250u) / 1000u,
                           ((400000u + (gv & 127u) * 6250u) % 1000u) / 10u, gv);
                }
            }
            begonia_mali_probe_opp(400000+(gv&127)*6250, sram_uv, (ge&se&1)!=0, opp.khz, opp.mfgpll_con1);
        } else printf("BEGONIA GPU: PMIC identity/readback failed; untouched\n");
    }
}
