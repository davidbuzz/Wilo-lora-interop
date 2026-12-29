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
static void boot_listen_start(void){}
#endif
