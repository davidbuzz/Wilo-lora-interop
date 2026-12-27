/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* One WS2812/SK6812 LED: red while a LoRa frame is on the air, and other colours
 * for the receiver. Sending the 24 bits masks this core's interrupts for about
 * 30 us, so transmit switches it only before or after the DAC runs. */
#include "driver/gpio.h"
#include "esp_attr.h"
#include "soc/gpio_reg.h"
#if CONFIG_ESP_SDR_TX_LED_GPIO >= 0
#define TX_LED_LEVEL 64u /* 0..255 */
static void IRAM_ATTR tx_led_send(uint32_t grb){
    const unsigned pin=CONFIG_ESP_SDR_TX_LED_GPIO;
    const uint32_t bit=1u<<(pin&31);
    const uint32_t set=pin<32?GPIO_OUT_W1TS_REG:GPIO_OUT1_W1TS_REG;
    const uint32_t clear=pin<32?GPIO_OUT_W1TC_REG:GPIO_OUT1_W1TC_REG;
    unsigned irq=portSET_INTERRUPT_MASK_FROM_ISR();
    for(int k=23;k>=0;k--){
        /* 240 MHz: 0.3 us high for 0, 0.7 us for 1, 1.25 us per bit. */
        uint32_t high=(grb>>k)&1u?168u:72u,t=esp_cpu_get_cycle_count();
        REG_WRITE(set,bit);
        while(esp_cpu_get_cycle_count()-t<high){}
        REG_WRITE(clear,bit);
        while(esp_cpu_get_cycle_count()-t<300u){}
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);
}
static void led_colour(bool red,bool green,bool blue){
    static bool ready;
    if(!ready){
        gpio_reset_pin(CONFIG_ESP_SDR_TX_LED_GPIO);
        gpio_set_direction(CONFIG_ESP_SDR_TX_LED_GPIO,GPIO_MODE_OUTPUT);
        gpio_set_level(CONFIG_ESP_SDR_TX_LED_GPIO,0);
        vTaskDelay(1); /* the LED needs a low line before its first bit */
        ready=true;
    }
    /* Green goes first. Red first was tried, and showed green on this board. */
    tx_led_send((green?TX_LED_LEVEL<<16:0)|(red?TX_LED_LEVEL<<8:0)|(blue?TX_LED_LEVEL:0));
}
static void tx_led(bool on){led_colour(on,false,false);}
#else
static void led_colour(bool red,bool green,bool blue){(void)red;(void)green;(void)blue;}
static void tx_led(bool on){(void)on;}
#endif
