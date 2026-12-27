/* SPDX-License-Identifier: GPL-3.0-or-later
 * One LoRa chip straight from the ADC: 20 IQ10 words times a 2.5 MHz mixer,
 * summed. lora_chip_c in lora_rx.c says the same thing in C.
 * uint32_t lora_chip(words, taps of this phase, eight ones): I low, Q high.
 * Reads up to 24 words. The word's I is moved to the top of the low half and Q
 * to the top of the high half in turn; taps are 0 for the other half. */
    .section .iram1,"ax",@progbits
    .align 4
    .global lora_chip
    .type lora_chip,@function
.macro TERM q
    ee.vsl.32 q5,\q
    ee.vmulas.s16.accx.ld.ip q6,a3,16,q5,q6
    ee.vmulas.s16.qacc.ld.ip q7,a3,16,q5,q7
.endm
lora_chip:
    entry a1,32
    ee.zero.accx
    ee.zero.qacc
    ee.ld.128.usar.ip q0,a2,16
    ee.vld.128.ip q1,a2,16
    ee.src.q.ld.ip q2,a2,16,q0,q1
    ee.src.q.ld.ip q3,a2,16,q1,q2
    ee.src.q.ld.ip q4,a2,16,q2,q3
    ee.src.q.ld.ip q5,a2,16,q3,q4
    ee.src.q q4,q4,q5
    ee.vld.128.ip q6,a3,16
    ee.vld.128.ip q7,a3,16
    ssai 6
    TERM q0
    TERM q1
    TERM q2
    TERM q3
    TERM q4
    ssai 12
    TERM q0
    TERM q1
    TERM q2
    TERM q3
    TERM q4
    movi.n a8,20
    ee.srs.accx a9,a8,0
    movi.n a8,18
    ee.srcmb.s16.qacc q5,a8,0
    ee.vld.128.ip q6,a4,0
    ee.zero.accx
    ee.vmulas.s16.accx q5,q6
    movi.n a8,2
    ee.srs.accx a10,a8,0
    extui a2,a9,0,16
    slli a10,a10,16
    or a2,a2,a10
    retw.n
    .size lora_chip,.-lora_chip
