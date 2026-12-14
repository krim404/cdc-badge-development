/**
 * \file esp_adc/adc_oneshot.h (host shim)
 * \brief The ESP-IDF one-shot ADC calls of host_api_gpio.cpp. There is no
 *        analog input off-device: every conversion reads 0.
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ADC_CHANNEL_0 = 0,
    ADC_CHANNEL_1,
    ADC_CHANNEL_2,
    ADC_CHANNEL_3,
    ADC_CHANNEL_4,
    ADC_CHANNEL_5,
    ADC_CHANNEL_6,
    ADC_CHANNEL_7,
    ADC_CHANNEL_8,
    ADC_CHANNEL_9,
} adc_channel_t;

typedef enum { ADC_UNIT_1 = 0, ADC_UNIT_2 } adc_unit_t;
typedef enum { ADC_ULP_MODE_DISABLE = 0 } adc_ulp_mode_t;
typedef enum { ADC_ATTEN_DB_0 = 0, ADC_ATTEN_DB_12 = 3 } adc_atten_t;
typedef enum { ADC_BITWIDTH_DEFAULT = 0 } adc_bitwidth_t;

typedef struct {
    adc_unit_t     unit_id;
    int            clk_src;
    adc_ulp_mode_t ulp_mode;
} adc_oneshot_unit_init_cfg_t;

typedef struct {
    adc_atten_t    atten;
    adc_bitwidth_t bitwidth;
} adc_oneshot_chan_cfg_t;

typedef struct adc_oneshot_unit_ctx_t* adc_oneshot_unit_handle_t;

static inline esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t* cfg,
                                             adc_oneshot_unit_handle_t* out)
{
    (void)cfg;
    *out = 0;
    return ESP_OK;
}

static inline esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t unit,
                                                   adc_channel_t ch,
                                                   const adc_oneshot_chan_cfg_t* cfg)
{
    (void)unit;
    (void)ch;
    (void)cfg;
    return ESP_OK;
}

static inline esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t unit, adc_channel_t ch,
                                         int* out)
{
    (void)unit;
    (void)ch;
    *out = 0;
    return ESP_OK;
}

static inline esp_err_t adc_oneshot_del_unit(adc_oneshot_unit_handle_t unit)
{
    (void)unit;
    return ESP_OK;
}

#ifdef __cplusplus
}
#endif
