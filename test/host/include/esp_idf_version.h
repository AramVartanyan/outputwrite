#pragma once
#ifndef SIM_IDF_MAJOR
#define SIM_IDF_MAJOR 5
#define SIM_IDF_MINOR 5
#endif
#define ESP_IDF_VERSION_VAL(a, b, c) (((a) << 16) | ((b) << 8) | (c))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(SIM_IDF_MAJOR, SIM_IDF_MINOR, 0)
