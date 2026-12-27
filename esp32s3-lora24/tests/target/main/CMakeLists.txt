set(fw "${CMAKE_CURRENT_LIST_DIR}/../../../main")
idf_component_register(SRCS "target_test.c" "${fw}/common/lora_rx.c" "${fw}/common/lora_wave.c" "${fw}/common/lora_codec.c"
        "${fw}/common/modem_dsp.c" "${fw}/targets/esp32s3/modem_fft.S" "${fw}/targets/esp32s3/modem_vector.S"
    INCLUDE_DIRS "${fw}/common" REQUIRES esp_timer spi_flash
    EMBED_FILES rx812.bin rx1625.bin)
set_source_files_properties("${fw}/common/lora_rx.c" "${fw}/common/lora_wave.c" "${fw}/common/modem_dsp.c" PROPERTIES COMPILE_OPTIONS "-O3")
