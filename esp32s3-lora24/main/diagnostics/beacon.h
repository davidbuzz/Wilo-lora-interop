/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* With only power connected, send a short LoRa burst every second. A serial
 * command pauses this for ten seconds; CHAT or a running receiver holds it off.
 * Fixed settings: 2439.5 MHz, SF7, 812.5 kHz, sync 0x12, lowest power. */
#if CONFIG_ESP_SDR_BEACON
#define BEACON_PERIOD_US 1000000
#define BEACON_PAUSE_US 10000000
#define BEACON_COPIES 8u
#define BEACON_BACKOFF 80u
static int64_t beacon_at;
static void beacon_pause(void){beacon_at=esp_timer_get_time()+BEACON_PAUSE_US;}
static void beacon_poll(void){
    static const char text[]="ESP32-S3 LORA BEACON 2439.5 MHZ SF7 BW812";
    if(!modem_ready || elrs_bound() || terminal_active || modem_ring_running() || esp_timer_get_time()<beacon_at)return;
    beacon_at=esp_timer_get_time()+BEACON_PERIOD_US;
    const unsigned mhz=frequency_mhz,backoff=tx_backoff,repeats=lora_repeats;
    const lora_phy_t phy=lora_phy;
    if(!modem_idle())return;
    tx_backoff=BEACON_BACKOFF;
    if(lora_settings(812,6,0x12,0,BEACON_COPIES))
        (void)modem_lora_transmit((const uint8_t *)text,sizeof(text)-1,1,false);
    frequency_mhz=mhz;tx_backoff=backoff;lora_repeats=repeats;lora_phy=phy;
    rx_ready=false;prepare_rx();
}
#else
static void beacon_pause(void){}
static void beacon_poll(void){}
#endif
