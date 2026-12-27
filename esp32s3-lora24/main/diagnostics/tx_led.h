/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
/* One WS2812/SK6812 LED: red while a LoRa frame is on the air. It is switched
 * only while the receiver is stopped and before or after the DAC runs, because
 * sending the 24 bits masks interrupts for about 30 us. */
#include "driver/gpio.h"
#include "esp_attr.h"
#include "soc/gpio_reg.h"
#if CONFIG_ESP_SDR_TX_LED_GPIO >= 0
#define TX_LED_RED 64u /* 0..255 */
static void IRAM_ATTR tx_led_send(uint32_t rgb){
    const unsigned pin=CONFIG_ESP_SDR_TX_LED_GPIO;
    const uint32_t bit=1u<<(pin&31);
    const uint32_t set=pin<32?GPIO_OUT_W1TS_REG:GPIO_OUT1_W1TS_REG;
    const uint32_t clear=pin<32?GPIO_OUT_W1TC_REG:GPIO_OUT1_W1TC_REG;
    unsigned irq=portSET_INTERRUPT_MASK_FROM_ISR();
    for(int k=23;k>=0;k--){
        /* 240 MHz: 0.3 us high for 0, 0.7 us for 1, 1.25 us per bit. */
        uint32_t high=(rgb>>k)&1u?168u:72u,t=esp_cpu_get_cycle_count();
        REG_WRITE(set,bit);
        while(esp_cpu_get_cycle_count()-t<high){}
        REG_WRITE(clear,bit);
        while(esp_cpu_get_cycle_count()-t<300u){}
    }
    portCLEAR_INTERRUPT_MASK_FROM_ISR(irq);
}
static void tx_led(bool on){
    static bool ready;
    if(!ready){
        gpio_reset_pin(CONFIG_ESP_SDR_TX_LED_GPIO);
        gpio_set_direction(CONFIG_ESP_SDR_TX_LED_GPIO,GPIO_MODE_OUTPUT);
        gpio_set_level(CONFIG_ESP_SDR_TX_LED_GPIO,0);
        vTaskDelay(1); /* the LED needs a low line before its first bit */
        ready=true;
    }
    /* The DevKitM-1 v1.0 tested here takes red first. Many WS2812 parts take
     * green first and would show this as green. */
    tx_led_send(on?TX_LED_RED<<16:0);
}
#else
static void tx_led(bool on){(void)on;}
#endif
