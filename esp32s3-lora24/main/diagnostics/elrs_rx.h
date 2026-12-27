/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "elrs_codec.h"
/* Listen on one channel for ExpressLRS SF7 packets.
 *   ELRSON <lo MHz> <invert 0|1|2> <bytes 8|13>
 * The channel is 2.5 MHz above the LO. invert 2 tries standard and inverted I/Q
 * in turn until a packet arrives. Any command that needs the radio, such as
 * MODEMOFF, ends it. Each frame gives one line:
 *   ELRSRX <ms> <invert> <cfo Hz> <quality> <wrong bits> <bytes hex> <symbols hex>
 * Frames are not checked here: a true packet has few wrong bits. */
#define ELRS_TUNING_HZ (-100000) /* ELRS channels end in .4 MHz, ours in .5 */
#define ELRS_TRY_US 5000000
#define ELRS_WRONG_MAX 3u
static struct {unsigned bytes;bool automatic;int64_t change_at;} elrs;
static unsigned elrs_running(void){return elrs.bytes;}
static void elrs_stopped(void){elrs.bytes=0;}
static bool elrs_listen(void){
    lora_rx_start(lora_queue);lora_rx_fixed(elrs_symbols(elrs.bytes),lora_phy.invert?-ELRS_TUNING_HZ:ELRS_TUNING_HZ);
    lora_application=false;
    modem_ring_decoder_sink(lora_rx_block);modem_ring_decoder_reset(lora_rx_discontinuity);
    elrs.change_at=esp_timer_get_time()+ELRS_TRY_US;
    if(!modem_ring_start(modem_node,1,true)){elrs.bytes=0;return false;}
    modem_health_active=true;modem_health.sessions++;return true;
}
static void elrs_frame(const uint8_t *symbols,unsigned count,const lora_rx_info_t *info){
    if(count!=elrs_symbols(elrs.bytes))return;
    uint8_t p[13];unsigned wrong=elrs_decode(symbols,elrs.bytes,p);
    if(wrong<=ELRS_WRONG_MAX)elrs.automatic=false;
    char h[200];unsigned used=snprintf(h,sizeof(h),"ELRSRX %" PRIu32 " %u %" PRId32 " %u %u ",
        (uint32_t)(esp_timer_get_time()/1000),lora_phy.invert,info->cfo,info->quality,wrong);
    for(unsigned j=0;j<elrs.bytes;j++)used+=snprintf(h+used,sizeof(h)-used,"%02x",p[j]);
    h[used++]=' ';
    for(unsigned j=0;j<count;j++)used+=snprintf(h+used,sizeof(h)-used,"%02x",symbols[j]);
    snprintf(h+used,sizeof(h)-used,"\n");reply(h);
}
static void elrs_poll(void){
    if(!elrs.bytes || !elrs.automatic || esp_timer_get_time()<elrs.change_at)return;
    unsigned bytes=elrs.bytes;
    if(!modem_idle())return;
    elrs.bytes=bytes;lora_phy.invert=!lora_phy.invert;(void)elrs_listen();
}
