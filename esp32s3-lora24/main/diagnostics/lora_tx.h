#pragma once
/* On-chip LoRa transmit: lora_wave.c renders the frame into the two sample
 * banks while the DAC plays them. Each call sends whole frames, then silence. */
#include "lora_wave.h"
#include "tx_led.h"
#define LORA_TX_GAP 8192u /* silent samples between repeats */
static unsigned lora_repeats=1;
_Static_assert(LORA_WAVE_BYTES<=65536u,"chirp tables must fit RF bank 1");
static bool modem_lora_transmit(const uint8_t *data,unsigned length,unsigned cr,bool diagnostic){
    static uint8_t symbols[LORA7_MAX_SYMBOLS];
    unsigned count=lora7_encode(data,length,cr,true,symbols,sizeof(symbols));
    /* TX hands off only banks 0 and 2. Bank 1 stays with the CPU and holds the
     * chirp tables. The caller has already stopped ADC capture. */
    uint32_t samples=count?lora_wave_build((void *)0x3fcc0000u,symbols,count):0;
    if(!samples){reply("ERR lora_frame\n");return false;}
    lora_wave_schedule(lora_repeats,LORA_TX_GAP);
    memset(&feed,0,sizeof(feed));feed.render=lora_wave_render;
    /* Two extra halves: the last frame leaves the DAC before it stops. */
    feed.limit=((samples+LORA_TX_GAP)*lora_repeats+2*FEED_WORDS)*6u;
    feed_write(IQ_BUFFER,0);feed_write(IQ_BUFFER+FEED_HALF,1);
    feed_write((uint32_t *)0x3fcb0000u,2);feed_write((uint32_t *)0x3fcb0000u+FEED_HALF,1);
    tx_led(true);
    prepare_tx(0);phy_stop_tx_tone(1);uint32_t owner=REG_READ(SRAM_OWNER_REG);feed.owner=owner;
    REG_WRITE(S3_RX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,(owner&~15u)|4u);
    TaskHandle_t task;
    if(xTaskCreatePinnedToCore(feed_task,"lora_tx",4096,NULL,4,&task,1)!=pdPASS){feed.status=3;feed.done=true;}
    while(!feed.done)vTaskDelay(1);
    REG_WRITE(S3_TX_CTRL_REG,0);REG_WRITE(SRAM_OWNER_REG,owner);tx_teardown();tx_led(false);rx_ready=false;prepare_rx();s_loaded_words=0;
    feed.render=NULL;
    if(diagnostic || feed.status){
        char h[240];
        snprintf(h,sizeof(h),"LORATX status=%u symbols=%u samples=%" PRIu32 " repeats=%u refills=%u late_cycles=%u copy_cycles=%u copy_budget=%u\n",
            feed.status,count,samples,lora_repeats,feed.refills,feed.late,feed.copy_max,FEED_HALF*6u-2*FEED_GUARD);reply(h);
    }
    return feed.status==0;
}
/* Render cost without touching the radio. The budget is one half-buffer. */
static void lora_tx_bench(void){
    static const uint8_t symbols[]={5,9,21,33,45,57,69,81,93,105,117,1,13,25,37,49};
    if(!lora_wave_build((void *)0x3fcc0000u,symbols,sizeof(symbols)))return;
    unsigned worst=0;
    for(unsigned k=0;k+1<12;k++){
        unsigned irq=portSET_INTERRUPT_MASK_FROM_ISR(),t=esp_cpu_get_cycle_count();
        lora_wave_render((uint32_t *)0x3fcb0000u,k*FEED_HALF,FEED_HALF);
        lora_wave_render((uint32_t *)0x3fcb0000u+FEED_HALF,(k+1)*FEED_HALF,FEED_HALF);
        t=esp_cpu_get_cycle_count()-t;portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);
        if(t>worst)worst=t;
    }
    char h[100];snprintf(h,sizeof(h),"LORATXBENCH cycles=%u budget=%u\n",worst,FEED_HALF*6u-2*FEED_GUARD);reply(h);
}
