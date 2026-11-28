#ifndef SSM_TEST_ESP_LOG_H
#define SSM_TEST_ESP_LOG_H

#include <cstdarg>

typedef int (*vprintf_like_t)(const char *, va_list);
typedef int esp_log_level_t;

inline void esp_log_level_set(const char *, esp_log_level_t) {}
inline void esp_log_set_vprintf(vprintf_like_t) {}

#endif
