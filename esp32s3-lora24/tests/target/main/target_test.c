/* Runs the modem's real Xtensa/PIE code under QEMU. No radio. GPL-3.0-or-later.
 * TX: every rendered sample is hashed and compared with the host model.
 * RX: decodes ADC words that tests/channel.py made for each bandwidth. */
#include <stdio.h>
#include <string.h>
#include "esp_cpu.h"
#include "esp_rom_crc.h"
#include "lora_rx.h"
#include "lora_wave.h"
#include "vectors.h"
static uint8_t memory[LORA_WAVE_BYTES] __attribute__((aligned(16)));
static uint32_t bank[16384+8] __attribute__((aligned(16)));
static unsigned good;
static void emit(const uint8_t *p,const lora7_header_t *h,const lora_rx_info_t *i){
    if(h->length==sizeof(payload) && !memcmp(p,payload,h->length))good++;
    printf("RX %.*s quality=%u cfo=%d\n",h->length,p,i->quality,(int)i->cfo);
}
static void test(unsigned khz,uint32_t want,const uint8_t *rx,const uint8_t *end){
    lora_phy_bandwidth(khz);
    uint8_t s[LORA7_MAX_SYMBOLS];unsigned n=lora7_encode(payload,sizeof(payload),1,true,s,sizeof(s));
    uint32_t total=lora_wave_build(memory,s,n),crc=0,worst=0;
    for(uint32_t at=0;at<total+8160;at+=8160){
        unsigned t=esp_cpu_get_cycle_count();lora_wave_render(bank,at,8160);t=esp_cpu_get_cycle_count()-t;
        if(t>worst)worst=t;
        crc=esp_rom_crc32_le(crc,(uint8_t *)bank,8160*4);
    }
    printf("%u TX %s crc=%08x render=%u\n",khz,crc==want?"PASS":"FAIL",(unsigned)crc,(unsigned)worst);
    good=0;lora_rx_start(emit);modem_decoder_start(1,NULL,NULL);modem_native_sink(lora_rx_block);
    unsigned words=(end-rx)/4;
    for(unsigned at=0;at<words;at+=8192){
        unsigned count=words-at>8192?8192:words-at;
        memcpy(bank,rx+at*4,count*4);
        for(unsigned k=0;k<count;k+=512)modem_decoder_native(bank,k,count-k>512?512:count-k,1,true);
    }
    lora_rx_stats_t r=lora_rx_stats();
    printf("%u RX %s block_cycles=%u input=%u fft_max=%u ffts=%u fft_cycles=%u\n",khz,good==1?"PASS":"FAIL",(unsigned)r.block_cycles,(unsigned)r.input,(unsigned)r.fft_max,(unsigned)r.ffts,(unsigned)r.fft_cycles);
}
extern const uint8_t a0[] asm("_binary_rx812_bin_start"),a1[] asm("_binary_rx812_bin_end");
extern const uint8_t b0[] asm("_binary_rx1625_bin_start"),b1[] asm("_binary_rx1625_bin_end");
void app_main(void){
    lora7_init();lora_trig_init();modem_dsp_init();
    unsigned t=esp_cpu_get_cycle_count();for(volatile int k=0;k<1000;k++){}
    printf("CAL %u\n",(unsigned)(esp_cpu_get_cycle_count()-t));
    test(812,TX812,a0,a1);test(1625,TX1625,b0,b1);
    printf("DONE\n");
}
