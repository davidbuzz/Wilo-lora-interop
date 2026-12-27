/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* From power-on, light the LED while LoRa is heard. No PC is needed. Only the
 * text "SYNC" on the serial port ends this and starts the normal ESP-SDR
 * protocol. After ten seconds without a command the board restarts into LED mode. */
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_system.h"
#include "lora_detect.h"
#define LORA_LED_PIN 2
#define LORA_LED_MHZ 2437u  /* the S3 sends 2.5 MHz above this */
#define LORA_LED_GAIN 40u
#define LORA_LED_THRESHOLD 0.5f
#define LORA_LED_MISSES 4u  /* silent captures before the LED goes off */
#define LORA_LED_IDLE_US 10000000
static struct {uint32_t captures,hits,flashes,errors;int64_t us;} lora_led_count;
static volatile int64_t lora_led_command;
static bool lora_led_wanted(void){
    static const char word[]="SYNC";static unsigned at;char c;
    while(uart_read_bytes(UART_NUM_0,&c,1,0)==1){
        at=c==word[at]?at+1:c==word[0];
        if(at==4){at=0;return true;}
    }
    return false;
}
static void lora_led_idle(void *unused){
    (void)unused;
    if(esp_timer_get_time()-lora_led_command>LORA_LED_IDLE_US)esp_restart();
}
static void lora_led_run(void){
    unsigned misses=LORA_LED_MISSES,elapsed;bool lit=false;
    detect_init();
    frequency_mhz=LORA_LED_MHZ;rx_ready=false;hardware_agc=false;gain_code=LORA_LED_GAIN;prepare_rx();
    gpio_reset_pin(LORA_LED_PIN);
    gpio_set_direction(LORA_LED_PIN,GPIO_MODE_OUTPUT);
    gpio_set_level(LORA_LED_PIN,0);
    int64_t start=esp_timer_get_time();
    while(!lora_led_wanted()){
        bool got=acquire_iq(DETECT_WORDS,0,0,&elapsed);
        lora_led_count.captures++;lora_led_count.errors+=!got;
        if(got && detect_share(samples)>LORA_LED_THRESHOLD){misses=0;lora_led_count.hits++;}
        else if(misses<LORA_LED_MISSES)misses++;
        bool on=misses<LORA_LED_MISSES;
        lora_led_count.flashes+=on && !lit;lit=on;
        gpio_set_level(LORA_LED_PIN,on);
        vTaskDelay(1);
    }
    lora_led_count.us=esp_timer_get_time()-start;
    gpio_set_level(LORA_LED_PIN,0);
    gpio_set_direction(LORA_LED_PIN,GPIO_MODE_DISABLE);
    lora_led_command=esp_timer_get_time();
    static esp_timer_handle_t timer;
    const esp_timer_create_args_t args={.callback=lora_led_idle,.name="led_idle"};
    ESP_ERROR_CHECK(esp_timer_create(&args,&timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer,1000000));
}
/* LORALED? reports what LED mode saw since power-on. */
static bool lora_led_handle(const char *line){
    lora_led_command=esp_timer_get_time();
    if(strcmp(line,"LORALED?"))return false;
    reply("LORALED ms=%u captures=%u hits=%u flashes=%u errors=%u\n",(unsigned)(lora_led_count.us/1000),(unsigned)lora_led_count.captures,
          (unsigned)lora_led_count.hits,(unsigned)lora_led_count.flashes,(unsigned)lora_led_count.errors);
    return true;
}
