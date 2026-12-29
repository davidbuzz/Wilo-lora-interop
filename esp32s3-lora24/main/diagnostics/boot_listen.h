/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* CONFIG_ESP_SDR_BOOT_LISTEN: from power-on the board listens like after CHAT, /iq 1,
 * and its LED is green for a moment after every good frame. */
#if CONFIG_ESP_SDR_BOOT_LISTEN
#define BOOT_LISTEN_BLINK_US 200000
static int64_t boot_listen_dark_at;     /* 0 = the LED is off */
static bool terminal_command(char *line);
static void boot_listen_heard(void){
    led_colour(false,true,false);boot_listen_dark_at=esp_timer_get_time()+BOOT_LISTEN_BLINK_US;
}
static void boot_listen_poll(void){
    if(boot_listen_dark_at && esp_timer_get_time()>=boot_listen_dark_at){boot_listen_dark_at=0;led_colour(false,false,false);}
}
static void boot_listen_start(void){
    char line[]="CHAT";
    burst_serial_use(BURST_SERIAL_UART);
    lora_phy.invert=true;
    (void)terminal_command(line);
}
#else
static void boot_listen_heard(void){}
static void boot_listen_poll(void){}
#if CONFIG_ESP_SDR_BOOT_HOP
/* CONFIG_ESP_SDR_BOOT_HOP: from power-on the board is the hopping ExpressLRS sender of tests 6 and 11, at 250, 500 and
 * 150 Hz in turn, a minute each, at the lowest power, throttle down, disarmed. Made-up binding phrase "buzz-bench-test-6". The Pico 2 W
 * firmware lora_hop follows it. */
static bool elrs_transmit(unsigned seconds,uint32_t id,unsigned channel,const elrs_rate_t *rate);
static void boot_listen_start(void){
    const unsigned backoff=tx_backoff;
    burst_serial_use(BURST_SERIAL_UART);
    tx_backoff=80;
    for(unsigned k=1;elrs_transmit(60,0x3985579du,80,&elrs_rates[k%ELRS_RATES]);k++){}
    tx_backoff=backoff;
}
#elif CONFIG_ESP_SDR_BOOT_FOLLOW
/* CONFIG_ESP_SDR_BOOT_FOLLOW: from power-on the board finds any 150, 250 or 500 Hz ExpressLRS transmitter, learns its hop
 * order, follows it and reports on the UART bridge. It remembers the last one in RAM only: the saved binding
 * stays, and is not used. It answers only the Pico 2 W's test sender and the radio of the saved binding, see elrs_reply.h. */
static void boot_listen_start(void){
    burst_serial_use(BURST_SERIAL_UART);
    memcpy(erp_own,elrs_saved.uid,4);erp_bound=elrs_saved.bound;
    memset(elrs_saved.uid,0,4);elrs_saved.invert=0;elrs_saved.output=0;elrs_saved.bound=1;
    elrs_show_until=INT64_MAX;elrs_reply_start();
}
#else
static void boot_listen_start(void){}
#endif
#endif
