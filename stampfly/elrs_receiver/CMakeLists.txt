# The software ELRS receiver as an ESP-IDF component. The signal processing is the
# same source as the test firmware in esp32s3-lora24.
get_filename_component(modem "${CMAKE_CURRENT_LIST_DIR}/../../esp32s3-lora24/main" ABSOLUTE)
idf_component_register(
    SRCS elrs_air.c "${modem}/common/lora_rx.c" "${modem}/common/lora_codec.c" "${modem}/common/lora_wave.c"
         "${modem}/common/modem_ring.c" "${modem}/targets/esp32s3/modem_fft.S"
         "${modem}/targets/esp32s3/modem_vector.S" "${modem}/targets/esp32s3/lora_chip.S"
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "${modem}/common"
    REQUIRES esp_phy esp_wifi esp_event nvs_flash esp_timer)
target_compile_definitions(${COMPONENT_LIB} PRIVATE MODEM_RAW_ONLY=1)
if(DEFINED ENV{ELRS_AIR_FAKE})
    target_compile_definitions(${COMPONENT_LIB} PRIVATE ELRS_AIR_FAKE=1)
endif()
set_source_files_properties("${modem}/common/lora_rx.c" "${modem}/common/lora_wave.c" PROPERTIES COMPILE_OPTIONS "-O3")
target_link_options(${COMPONENT_LIB} INTERFACE "-T${CMAKE_CURRENT_LIST_DIR}/sram_guard.ld")
