#ifndef BEGONIA_CLOCK_POLICY_H
#define BEGONIA_CLOCK_POLICY_H
#include <stdint.h>

/* Conservative first operating points from captured MT6785 Linux DT. */
static inline int begonia_clock_values(uint32_t cpu_uv, uint32_t sram_uv,
    uint32_t ll, uint32_t cci, uint32_t *new_ll, uint32_t *new_cci)
{
    if (cpu_uv < 800000 || cpu_uv > 850000 || sram_uv < 900000 ||
        sram_uv > 1000000 || sram_uv < cpu_uv + 100000 || sram_uv > cpu_uv + 250000)
        return -1;
    if ((ll & 0x7fffffffu) != 0x0116989du || (cci & 0x7fffffffu) != 0x021789d8u)
        return -1;
    uint32_t a = (uint32_t)((uint64_t)1275000000u * 2 * 16384 / 26000000u);
    uint32_t b = (uint32_t)((uint64_t)875000000u * 4 * 16384 / 26000000u);
    *new_ll = (ll & ~0x3fffffu) | a | 0x80000000u;
    *new_cci = (cci & ~0x3fffffu) | b | 0x80000000u;
    return 0;
}

static inline int begonia_armpll_pcw(uint32_t existing_pll, uint32_t freq_hz,
    uint32_t posdiv, uint32_t *out_pll)
{
    uint32_t pos_sel = (posdiv == 1) ? 0u : (posdiv == 2) ? 1u : (posdiv == 4) ? 2u : 99u;
    if (!out_pll || pos_sel > 2u || freq_hz < 400000000u || freq_hz > 2100000000u)
        return -1;
    uint64_t pcw = ((uint64_t)freq_hz * posdiv * 16384ull) / 26000000ull;
    if (pcw == 0 || pcw > 0x3fffffu)
        return -1;
    *out_pll = (existing_pll & 0x78c00000u) | (pos_sel << 24) | (uint32_t)pcw | 0x80000000u;
    return 0;
}

/* Extended stock MT6785 A55 (LL) + CCI operating points gated by verified VPROC2/VSRAM2. */
static inline int begonia_ll_cci_opp_values(uint32_t cpu_uv, uint32_t sram_uv,
    uint32_t ll, uint32_t cci, uint32_t *new_ll, uint32_t *new_cci,
    uint32_t *out_ll_mhz, uint32_t *out_cci_mhz)
{
    static const struct { uint32_t ll_hz, cci_hz, min_uv; } opp[] = {
        { 1666000000u, 1032000000u, 900000u }, /* MT6785 OPP 5 */
        { 1500000000u,  980000000u, 856250u }, /* MT6785 OPP 7 */
        { 1375000000u,  927000000u, 825000u }, /* MT6785 OPP 8 */
        { 1275000000u,  875000000u, 800000u }, /* MT6785 OPP 9 */
    };
    if (!new_ll || !new_cci || cpu_uv < 800000u || cpu_uv > 950000u ||
        sram_uv < cpu_uv + 100000u || sram_uv > 1100000u)
        return -1;
    if ((ll & 0x7fffffffu) != 0x0116989du || (cci & 0x7fffffffu) != 0x021789d8u)
        return -1;
    for (unsigned i = 0; i < sizeof(opp) / sizeof(opp[0]); i++) {
        if (cpu_uv >= opp[i].min_uv) {
            if (begonia_armpll_pcw(ll, opp[i].ll_hz, 2u, new_ll) ||
                begonia_armpll_pcw(cci, opp[i].cci_hz, 4u, new_cci))
                return -1;
            if (out_ll_mhz) *out_ll_mhz = opp[i].ll_hz / 1000000u;
            if (out_cci_mhz) *out_cci_mhz = opp[i].cci_hz / 1000000u;
            return 0;
        }
    }
    return -1;
}

/* Stock MT6785 A76 (BIG) operating points (opp_tbl_L_6785 + opp_tbl_method_L_6785, posdiv=2). */
static inline int begonia_big_opp_values(uint32_t big_uv, uint32_t sram_uv,
    uint32_t big_pll, uint32_t big_div, uint32_t *new_big_pll, uint32_t *out_big_mhz)
{
    static const struct { uint32_t big_hz, min_uv; } opp[] = {
        { 1690000000u, 950000u }, /* MT6785 OPP 5 (FP(2, 1)) */
        { 1530000000u, 912500u }, /* MT6785 OPP 7 (FP(2, 1)) */
        { 1419000000u, 875000u }, /* MT6785 OPP 8 (FP(2, 1)) */
        { 1308000000u, 843750u }, /* MT6785 OPP 9 (FP(2, 1)) */
        { 1169000000u, 800000u }, /* MT6785 OPP 10 (FP(2, 1)) */
    };
    if (!new_big_pll || big_div != 0x03110affu || (big_pll & 0x7fffffffu) != 0x0114dd89u)
        return -1;
    if (big_uv < 800000u || big_uv > 1000000u || sram_uv < big_uv + 100000u || sram_uv > 1193750u)
        return -1;
    for (unsigned i = 0; i < sizeof(opp) / sizeof(opp[0]); i++) {
        if (big_uv >= opp[i].min_uv) {
            if (begonia_armpll_pcw(big_pll, opp[i].big_hz, 2u, new_big_pll))
                return -1;
            if (out_big_mhz) *out_big_mhz = opp[i].big_hz / 1000000u;
            return 0;
        }
    }
    return -1;
}

struct beg_gpu_opp {
    uint32_t khz;
    uint32_t uv;
    uint32_t vsel;
    uint32_t mfgpll_con1;
};

/* Stock MT6785 GPU OPP subset from mtk_gpufreq_core.h/.c keeping VSRAM_GPU >= 850mV invariant. */
static inline int begonia_gpu_opp_select(uint32_t req_mhz, uint32_t sram_uv, struct beg_gpu_opp *out)
{
    static const struct beg_gpu_opp table[] = {
        { 735000u, 750000u, 0x38u, 0x821c44ecu }, /* OPP 20 */
        { 595000u, 693750u, 0x2fu, 0x8216e276u }, /* OPP 29 */
        { 470000u, 662500u, 0x2au, 0x82121361u }, /* OPP 34 */
        { 270000u, 612500u, 0x22u, 0u },          /* OPP 42 (boot MFGPLL) */
    };
    if (!out || sram_uv < 850000u || sram_uv > 1000000u)
        return -1;
    uint32_t cap_mhz = req_mhz ? req_mhz : 735u;
    for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (table[i].khz / 1000u <= cap_mhz && sram_uv >= table[i].uv + 100000u) {
            *out = table[i];
            return 0;
        }
    }
    *out = table[3];
    return 0;
}

#endif
