#include <assert.h>
#include <stdio.h>
#include "../kernel/bsd/dev/begonia_battery_policy.h"

int main(void) {
    /* AUXADC CH0 VBAT conversion: (raw * 7 * 1800 / 2) >> 15 */
    assert(begonia_mt6359_auxadc_vbat_mv(0) == 0);
    assert(begonia_mt6359_auxadc_vbat_mv(0x7fff) == 6299);
    int32_t v42 = begonia_mt6359_auxadc_vbat_mv(21845);
    assert(v42 >= 4199 && v42 <= 4201);

    /* Fuel gauge current: signed 16-bit * 610352 / 1000 uA (>0 charging) */
    assert(begonia_mt6359_fg_current_ua(0) == 0);
    assert(begonia_mt6359_fg_current_ua(1000) == 610352);
    assert(begonia_mt6359_fg_current_ua((uint16_t)(int16_t)-1000) == -610352);

    /* Piecewise OCV curve against Begonia 25C table */
    assert(begonia_bat_ocv_percent_hundredths(4400, 0) == 10000);
    assert(begonia_bat_ocv_percent_hundredths(3854, 0) == 5000);
    assert(begonia_bat_ocv_percent_hundredths(3441, 0) == 200);
    assert(begonia_bat_ocv_percent_hundredths(3000, 0) == 0);
    /* IR compensation under 2A discharge sag (~230 mV rise in inferred OCV) */
    int32_t p_idle = begonia_bat_ocv_percent_hundredths(3750, 0);
    int32_t p_load = begonia_bat_ocv_percent_hundredths(3750, -2000000);
    assert(p_load > p_idle);

    puts("Battery policy passes: MT6359 AUXADC 7/2 scaling, FGADC signed current, Begonia OCV curve");
    return 0;
}
