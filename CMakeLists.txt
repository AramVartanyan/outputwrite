# Per-target component dependencies — see README.md, "ESP8266_RTOS_SDK notes".
# IDF_TARGET is a build property, not a plain variable, so it must be read
# via idf_build_get_property (a bare ${IDF_TARGET} is empty here).
# ESP-IDF 4.x has the legacy ADC calibration component (esp_adc_cal); the
# esp_adc component exists from ESP-IDF 5.0.
idf_build_get_property(_ow_target IDF_TARGET)
if(_ow_target STREQUAL "esp8266")
    idf_component_register(SRCS "outputwrite.c" "led_indicator.c"
                        INCLUDE_DIRS "."
                        REQUIRES esp8266 freertos)
elseif(IDF_VERSION_MAJOR LESS 5)
    idf_component_register(SRCS "outputwrite.c" "led_indicator.c"
                        INCLUDE_DIRS "."
                        REQUIRES driver esp_adc_cal freertos)
else()
    idf_component_register(SRCS "outputwrite.c" "led_indicator.c"
                        INCLUDE_DIRS "."
                        REQUIRES driver esp_adc freertos)
endif()
