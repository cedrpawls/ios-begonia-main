/* SPDX-License-Identifier: MIT */
#ifndef BEGONIA_BATTERY_POLICY_H
#define BEGONIA_BATTERY_POLICY_H

#include <stdint.h>

/* Redmi Note 8 Pro (Begonia): 4500 mAh Li-Po cell, MT6359 PMIC */
#define BEG_BAT_DESIGN_UAH      4500000
#define BEG_BAT_FG_UNIT_NA      610352ll  /* 6.10352 * 100 uA per LSB @ 5 mOhm R_FG */
#define BEG_BAT_RDC_MOHM        115ll     /* Nominal internal resistance from 25C profile */

/* MT6359 AUXADC CH0 (BATADC): resistance-ratio = <7 2>, VOLT_FULL = 1800 mV, 15-bit. */
static inline int32_t
begonia_mt6359_auxadc_vbat_mv(uint16_t raw15)
{
    uint32_t sample = raw15 & 0x7fffu;
    return (int32_t)((sample * 7u * 1800u / 2u) >> 15);
}

/* MT6359 FG_CURRENT_OUT (0xd8a): signed 16-bit, >0 charging, <0 discharging. */
static inline int32_t
begonia_mt6359_fg_current_ua(uint16_t fg_cur_reg)
{
    int16_t raw = (int16_t)fg_cur_reg;
    return (int32_t)(((int64_t)raw * BEG_BAT_FG_UNIT_NA) / 1000ll);
}

/* Piecewise linear SoC (0..10000 hundredths of %) from Begonia mt6785_battery_table.dtsi (25C). */
static inline int32_t
begonia_bat_ocv_percent_hundredths(int32_t vbat_mv, int32_t current_ua)
{
    static const struct {
        int32_t ocv_mv;
        int32_t pct_x100;
    } curve[] = {
        { 4372, 10000 },
        { 4252,  9000 },
        { 4138,  8000 },
        { 4034,  7000 },
        { 3943,  6000 },
        { 3854,  5000 },
        { 3814,  4000 },
        { 3777,  3000 },
        { 3740,  2000 },
        { 3692,  1000 },
        { 3441,   200 },
        { 3037,     0 },
    };

    if (vbat_mv <= 0)
        return 0;

    /* Subtract I * R_dc so load sag or charge boost doesn't skew OCV heavily. */
    int64_t comp_mv = (int64_t)(current_ua / 1000) * BEG_BAT_RDC_MOHM / 1000ll;
    if (comp_mv > 250) comp_mv = 250;
    if (comp_mv < -250) comp_mv = -250;
    int32_t ocv_mv = vbat_mv - (int32_t)comp_mv;

    if (ocv_mv >= curve[0].ocv_mv)
        return 10000;
    unsigned n = (unsigned)(sizeof(curve) / sizeof(curve[0]));
    if (ocv_mv <= curve[n - 1].ocv_mv)
        return 0;

    for (unsigned i = 0; i + 1 < n; i++) {
        if (ocv_mv >= curve[i + 1].ocv_mv) {
            int32_t hi_v = curve[i].ocv_mv, lo_v = curve[i + 1].ocv_mv;
            int32_t hi_p = curve[i].pct_x100, lo_p = curve[i + 1].pct_x100;
            return lo_p + ((ocv_mv - lo_v) * (hi_p - lo_p)) / (hi_v - lo_v);
        }
    }
    return 0;
}

#endif /* BEGONIA_BATTERY_POLICY_H */
