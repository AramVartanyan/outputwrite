#pragma once
#include <stdio.h>
#include "esp_err.h"
extern int ls_log_info;
typedef enum { ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO } esp_log_level_t;
static inline void esp_log_level_set(const char* t, esp_log_level_t l) { (void) t; (void) l; }
#define ESP_LOGE(tag, fmt, ...) fprintf(stderr, "    [E %s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) fprintf(stderr, "    [W %s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) do { ls_log_info++; } while (0)
#define ESP_LOGD(tag, fmt, ...) do { (void) (tag); } while (0)
#define ESP_ERROR_CHECK_WITHOUT_ABORT(x) (x)
