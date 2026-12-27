/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* From power-on, light the LED while LoRa is heard. No PC is needed. The first
 * serial byte ends this and starts the normal ESP-SDR protocol until a reset. */
#include "driver/gpio.h"
#include "driver/uart.h"
#include "lora_detect.h"
#define LORA_LED_PIN 2
#define LORA_LED_MHZ 2437u  /* the S3 sends 2.5 MHz above this */
#define LORA_LED_GAIN 40u
#define LORA_LED_THRESHOLD 0.5f
#define LORA_LED_MISSES 4u  /* silent captures before the LED goes off */
static void lora_led_run(void){
    size_t waiting=0;unsigned misses=LORA_LED_MISSES,elapsed;
    detect_init();
    frequency_mhz=LORA_LED_MHZ;rx_ready=false;hardware_agc=false;gain_code=LORA_LED_GAIN;prepare_rx();
    gpio_reset_pin(LORA_LED_PIN);
    gpio_set_direction(LORA_LED_PIN,GPIO_MODE_OUTPUT);
    gpio_set_level(LORA_LED_PIN,0);
    while(uart_get_buffered_data_len(UART_NUM_0,&waiting)==ESP_OK && !waiting){
        if(acquire_iq(DETECT_WORDS,0,0,&elapsed) && detect_share(samples)>LORA_LED_THRESHOLD)misses=0;
        else if(misses<LORA_LED_MISSES)misses++;
        gpio_set_level(LORA_LED_PIN,misses<LORA_LED_MISSES);
        vTaskDelay(1);
    }
    gpio_set_level(LORA_LED_PIN,0);
    gpio_set_direction(LORA_LED_PIN,GPIO_MODE_DISABLE);
}
