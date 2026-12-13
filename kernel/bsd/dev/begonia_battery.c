/* SPDX-License-Identifier: MIT
 * MT6359 PMIC battery telemetry driver for Xiaomi Redmi Note 8 Pro (Begonia).
 * Reads AUXADC CH0 (VBAT), Fuel Gauge current (FGADC_CUR_CON0), and CHRDET
 * via PWRAP WACS2 and publishes state to HakiOS HakiosBattery (IOPMPowerSource).
 */
#include <kern/clock.h>
#include <kern/thread.h>
#include <libkern/libkern.h>
#include <mach/mach_types.h>
#include <pexpert/pexpert.h>
#include <sys/hakios.input.h>
#include <sys/systm.h>
#include "begonia_battery_policy.h"

extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);

#define PWRAP_BASE              0x1000d000u
#define PWRAP_WACS2_CMD         0xc20u
#define PWRAP_WACS2_RDATA       0xc24u
#define PWRAP_WACS2_VLDCLR      0xc28u

#define MT6359_HWCID_ADDR       0x0008u
#define MT6359_CHR_CON0         0x0a88u  /* bit 0 = RGS_CHRDET */
#define MT6359_FGADC_CUR_CON0   0x0d8au  /* 16-bit signed current */
#define MT6359_AUXADC_ADC0      0x1088u  /* bit 15 = RDY_CH0, bits[14:0] = OUT_CH0 */
#define MT6359_AUXADC_RQST0     0x1108u  /* bit 0 = RQST_CH0 */

static vm_offset_t pmic_pwrap;

static inline uint32_t
pw_rd(unsigned offset)
{
    return *(volatile uint32_t *)(pmic_pwrap + offset);
}

static inline void
pw_wr(unsigned offset, uint32_t value)
{
    *(volatile uint32_t *)(pmic_pwrap + offset) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}

static int
bat_pmic_read(unsigned address, uint32_t *value)
{
    if (!pmic_pwrap || (address & 1u) || address > 0xfffeu)
        return -1;
    uint32_t state = pw_rd(PWRAP_WACS2_RDATA);
    if (!(state & (1u << 22)) || ((state >> 16) & 7u) != 0)
        return -1;
    pw_wr(PWRAP_WACS2_CMD, (address >> 1) << 16);
    for (unsigned i = 0; i < 1000; i++) {
        state = pw_rd(PWRAP_WACS2_RDATA);
        if (((state >> 16) & 7u) == 6u) {
            *value = state & 0xffffu;
            pw_wr(PWRAP_WACS2_VLDCLR, 1u);
            return 0;
        }
        delay(10);
    }
    return -1;
}

static int
bat_pmic_write(unsigned address, uint32_t value)
{
    if (!pmic_pwrap || (address & 1u) || address > 0xfffeu || (value & ~0xffffu))
        return -1;
    uint32_t state = pw_rd(PWRAP_WACS2_RDATA);
    if (!(state & (1u << 22)) || ((state >> 16) & 7u) != 0)
        return -1;
    pw_wr(PWRAP_WACS2_CMD, (1u << 31) | ((address >> 1) << 16) | (value & 0xffffu));
    for (unsigned i = 0; i < 1000; i++) {
        state = pw_rd(PWRAP_WACS2_RDATA);
        if (((state >> 16) & 7u) == 0)
            return 0;
        delay(10);
    }
    return -1;
}

static int
bat_read_auxadc_ch0(uint16_t *raw_out)
{
    uint32_t cur = 0;
    if (bat_pmic_read(MT6359_AUXADC_RQST0, &cur))
        return -1;
    if (bat_pmic_write(MT6359_AUXADC_RQST0, cur | 1u))
        return -1;
    delay(200);
    for (unsigned i = 0; i < 150; i++) {
        uint32_t adc0 = 0;
        if (bat_pmic_read(MT6359_AUXADC_ADC0, &adc0))
            return -1;
        if (adc0 & 0x8000u) {
            *raw_out = (uint16_t)(adc0 & 0x7fffu);
            return 0;
        }
        delay(200);
    }
    return -1;
}

static void
bat_sample_and_report(bool log_line)
{
    uint16_t adc_raw = 0;
    uint32_t fg_cur = 0, chr_con0 = 0;
    if (bat_read_auxadc_ch0(&adc_raw) ||
        bat_pmic_read(MT6359_FGADC_CUR_CON0, &fg_cur) ||
        bat_pmic_read(MT6359_CHR_CON0, &chr_con0)) {
        return;
    }

    int32_t vbat_mv = begonia_mt6359_auxadc_vbat_mv(adc_raw);
    if (vbat_mv < 2500 || vbat_mv > 5000)
        return;

    int32_t cur_ua = begonia_mt6359_fg_current_ua((uint16_t)fg_cur);
    int32_t ext = (chr_con0 & 1u) ? 1 : 0;
    int32_t raw_pct = begonia_bat_ocv_percent_hundredths(vbat_mv, cur_ua);

    static int32_t smooth_pct = -1;
    if (smooth_pct < 0) {
        smooth_pct = raw_pct;
    } else {
        int32_t ema = (smooth_pct * 15 + raw_pct) / 16;
        int32_t delta = ema - smooth_pct;
        if (delta > 50) delta = 50;
        if (delta < -50) delta = -50;
        smooth_pct += delta;
    }
    int32_t pct = smooth_pct;

    struct hakios_battery_state st;
    bzero(&st, sizeof(st));
    st.size = sizeof(st);
    st.percent_hundredths = pct;
    st.voltage_uv = vbat_mv * 1000;
    st.current_ua = cur_ua;
    st.temperature_hundredths = 2500;
    st.present = 1;
    st.external = ext;
    if (ext && pct >= 9950 && cur_ua <= 150000) {
        st.status = 4; /* FULL */
    } else if (ext && cur_ua > 0) {
        st.status = 1; /* CHARGING */
    } else if (ext) {
        st.status = 3; /* NOT_CHARGING */
    } else {
        st.status = 2; /* DISCHARGING */
    }
    st.design_uah = BEG_BAT_DESIGN_UAH;
    st.full_uah = BEG_BAT_DESIGN_UAH;
    st.charge_uah = (int32_t)(((int64_t)BEG_BAT_DESIGN_UAH * pct) / 10000ll);
    st.usb_type = ext ? 2 : 0;

    hakios_battery_report(&st);
    if (log_line) {
        printf("BEGONIA BATTERY: %d.%02d%% V=%d mV I=%d mA ext=%d status=%d\n",
               pct / 100, pct % 100, vbat_mv, cur_ua / 1000, ext, st.status);
    }
}

static void
begonia_battery_thread(__unused void *param, __unused wait_result_t wait_result)
{
    for (unsigned tick = 0;; tick++) {
        if (tick == 1) {
            uint32_t kc = 0;
            if (PE_parse_boot_argn("begonia_keep_console", &kc, sizeof(kc)) && kc == 1) {
                extern void begonia_wifi_diag_print(void);
                begonia_wifi_diag_print();
            }
        }
        bat_sample_and_report((tick % 6u) == 0u);
        delay_for_interval(10000, NSEC_PER_MSEC);
    }
}

void
begonia_battery_init(void)
{
    uint32_t enabled = 1;
    if (PE_parse_boot_argn("begonia_battery", &enabled, sizeof(enabled)) && enabled == 0)
        return;

    pmic_pwrap = ml_io_map(PWRAP_BASE, 0x1000);
    uint32_t hw = 0;
    if (!pmic_pwrap || bat_pmic_read(MT6359_HWCID_ADDR, &hw) || (hw & 0xff00u) != 0x5900u) {
        printf("BEGONIA BATTERY: MT6359 PMIC not detected (hw=%04x); disabled\n", hw);
        return;
    }

    bat_sample_and_report(true);
    thread_t thr = THREAD_NULL;
    if (kernel_thread_start(begonia_battery_thread, NULL, &thr) == KERN_SUCCESS)
        thread_deallocate(thr);
}
