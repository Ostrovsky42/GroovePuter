#pragma once

#if defined(ARDUINO_ARCH_ESP32) || defined(ESP_PLATFORM)
#include <esp_attr.h>
#endif

// The S3 linker reserves a separate RTC slow region. Keep UI/control data
// loadable so normal resets restore the initial values before constructors
// run. Never use this for DMA, audio buffers or synchronization primitives.
#if defined(CONFIG_IDF_TARGET_ESP32S3) && CONFIG_IDF_TARGET_ESP32S3
#define GP_CONTROL_RTC_ATTR RTC_SLOW_ATTR
#else
#define GP_CONTROL_RTC_ATTR
#endif
