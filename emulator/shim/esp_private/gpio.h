/**
 * \file esp_private/gpio.h (host shim) - pad switches without an effect on the
 * virtual pin bank.
 */
#pragma once

#include "driver/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline esp_err_t gpio_input_enable(gpio_num_t pin) { (void)pin; return ESP_OK; }
static inline esp_err_t gpio_od_enable(gpio_num_t pin) { (void)pin; return ESP_OK; }
static inline esp_err_t gpio_od_disable(gpio_num_t pin) { (void)pin; return ESP_OK; }

#ifdef __cplusplus
}
#endif
