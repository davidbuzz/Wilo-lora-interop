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
/* CONFIG_ESP_SDR_BOOT_HOP: from power-on the board is test 6's hopping ExpressLRS sender, at the
 * lowest power, throttle down, disarmed. Made-up binding phrase "buzz-bench-test-6". The Pico 2 W
 * firmware lora_hop follows it. */
static void elrs_transmit(unsigned seconds,uint32_t id,unsigned channel);
static void boot_listen_start(void){
    const unsigned backoff=tx_backoff;
    burst_serial_use(BURST_SERIAL_UART);
    tx_backoff=80;elrs_transmit(0,0x3985579du,80);tx_backoff=backoff;
}
#else
static void boot_listen_start(void){}
#endif
#endif
