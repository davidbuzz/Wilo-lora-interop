# LoRa on the Pico 2 W's Wi-Fi chip. See README.md; build.sh sets the paths.
cmake_minimum_required(VERSION 3.20)
set(PICO_BOARD pico2_w CACHE STRING "")
include($ENV{PICO_SDK_PATH}/pico_sdk_init.cmake)
project(pico2w_lora24 C CXX ASM)
pico_sdk_init()
include($ENV{CYW43_FUN_PATH}/cyw43_fun.cmake)

cyw_add_program(radio SOURCES src/chip.c src/tones.c HEADERS src/block.h INCLUDES src RADIO OPTIONS -O3)

function(lora name)             # lora(name LORA_RX LORA_TX): one main.c, four firmwares
  add_executable(${name} src/main.c src/lora_in.c src/lora_codec.c)
  target_compile_definitions(${name} PRIVATE ${ARGN})
  target_compile_options(${name} PRIVATE -O3 -Wall)
  target_include_directories(${name} PRIVATE src ../esp32s3-lora24/main/common)
  target_link_libraries(${name} cyw_host radio pico_multicore pico_bootrom)
  pico_enable_stdio_usb(${name} 1)
  pico_enable_stdio_uart(${name} 0)
  pico_add_extra_outputs(${name})
endfunction()
lora(lora_rx LORA_RX)
lora(lora_tx LORA_TX)
lora(lora_trx LORA_RX LORA_TX)
lora(lora_hop LORA_RX LORA_HOP)
