#include <assert.h>
#include <stdio.h>
#include "../kernel/bsd/dev/begonia_clock_policy.h"
int main(void) {
 uint32_t a=0,b=0,big=0,ll_mhz=0,cci_mhz=0,big_mhz=0;
 assert(!begonia_clock_values(800000,900000,0x8116989d,0x821789d8,&a,&b));
 assert((a&0x7fc00000)==(0x8116989d&0x7fc00000));
 assert((b&0x7fc00000)==(0x821789d8&0x7fc00000));
 uint64_t ll=(uint64_t)(a&0x3fffff)*26000000/(16384*2);
 uint64_t cci=(uint64_t)(b&0x3fffff)*26000000/(16384*4);
 assert(ll<=1275000000 && ll>1274999000);
 assert(cci<=875000000 && cci>874999000);
 assert(begonia_clock_values(775000,900000,0x8116989d,0x821789d8,&a,&b));
 assert(begonia_clock_values(800000,875000,0x8116989d,0x821789d8,&a,&b));
 assert(begonia_clock_values(800000,1100000,0x8116989d,0x821789d8,&a,&b));
 assert(begonia_clock_values(800000,900000,0x8116989c,0x821789d8,&a,&b));

 /* Extended MT6785 A55/CCI OPP 7 @ 856.25mV / 962.5mV SRAM */
 assert(!begonia_ll_cci_opp_values(856250,962500,0x8116989d,0x821789d8,&a,&b,&ll_mhz,&cci_mhz));
 assert(ll_mhz==1500 && cci_mhz==980);
 ll=(uint64_t)(a&0x3fffff)*26000000/(16384*2);
 cci=(uint64_t)(b&0x3fffff)*26000000/(16384*4);
 assert(ll<=1500000000 && ll>1499999000);
 assert(cci<=980000000 && cci>979999000);

 /* Stock MT6785 A76 (BIG) OPP 7 @ 912.5mV / 1012.5mV SRAM */
 assert(!begonia_big_opp_values(912500,1012500,0x0114dd89,0x03110aff,&big,&big_mhz));
 assert(big_mhz==1530 && (big&0x7fc00000)==0x01000000);
 uint64_t bf=(uint64_t)(big&0x3fffff)*26000000/(16384*2);
 assert(bf<=1530000000 && bf>1529999000);
 assert(begonia_big_opp_values(912500,950000,0x0114dd89,0x03110aff,&big,&big_mhz)); /* SRAM margin too small */

 /* Stock MT6785 GPU OPP table (VSRAM_GPU=850mV) */
 struct beg_gpu_opp g={0};
 assert(!begonia_gpu_opp_select(735,850000,&g));
 assert(g.khz==735000 && g.uv==750000 && g.vsel==0x38 && g.mfgpll_con1==0x821c44ec);
 assert(!begonia_gpu_opp_select(0,850000,&g));
 assert(g.khz==735000 && g.vsel==0x38);
 assert(!begonia_gpu_opp_select(595,850000,&g));
 assert(g.khz==595000 && g.uv==693750 && g.vsel==0x2f);
 assert(!begonia_gpu_opp_select(470,850000,&g));
 assert(g.khz==470000 && g.uv==662500 && g.vsel==0x2a);
 assert(begonia_gpu_opp_select(735,840000,&g));    /* SRAM 840mV < 850mV floor refused */
 puts("Clock policy passes: A55/CCI, A76 BIG, GPU OPP selection & SRAM rail bounds");
}
