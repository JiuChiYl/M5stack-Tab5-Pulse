idf_component_register(SRCS "main.cpp" INCLUDE_DIRS "." EMBED_FILES "fonts.bin")

# Give all three time sources a chance within the OTA clock wait. Validate
# the responding endpoint and request timestamp. Keep backoff between rounds.
idf_component_get_property(lwip_target lwip COMPONENT_LIB)
target_compile_definitions(${lwip_target} PRIVATE
    SNTP_RECV_TIMEOUT=3500 SNTP_RETRY_TIMEOUT=15000 SNTP_CHECK_RESPONSE=2)
if(NOT CONFIG_LCD_DSI_ISR_CACHE_SAFE OR NOT CONFIG_DW_GDMA_ISR_IRAM_SAFE OR CONFIG_FREERTOS_PLACE_FUNCTIONS_INTO_FLASH)
    message(FATAL_ERROR "Tab5 needs cache-safe DSI, DMA and FreeRTOS ISR code. Refresh sdkconfig from sdkconfig.defaults.")
endif()
if(CONFIG_LWIP_SNTP_MAX_SERVERS LESS 3)
    message(FATAL_ERROR "Enable at least three SNTP servers. Refresh sdkconfig from sdkconfig.defaults.")
endif()
