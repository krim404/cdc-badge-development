/**
 * \file driver/uart.h (host shim) - the ESP-IDF UART driver calls of the
 * firmware's plugin UART and UART trigger, over the virtual line of
 * emulator/src/backends/HostUart.cpp.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { UART_NUM_0 = 0, UART_NUM_1, UART_NUM_2 } uart_port_t;
typedef enum {
    UART_DATA_5_BITS = 0,
    UART_DATA_6_BITS,
    UART_DATA_7_BITS,
    UART_DATA_8_BITS,
} uart_word_length_t;
typedef enum {
    UART_PARITY_DISABLE = 0,
    UART_PARITY_EVEN = 2,
    UART_PARITY_ODD = 3,
} uart_parity_t;
typedef enum { UART_STOP_BITS_1 = 1, UART_STOP_BITS_2 = 3 } uart_stop_bits_t;
typedef enum { UART_HW_FLOWCTRL_DISABLE = 0 } uart_hw_flowcontrol_t;
typedef enum { UART_SCLK_XTAL = 0 } uart_sclk_t;

#define UART_PIN_NO_CHANGE (-1)

typedef struct {
    int                   baud_rate;
    uart_word_length_t    data_bits;
    uart_parity_t         parity;
    uart_stop_bits_t      stop_bits;
    uart_hw_flowcontrol_t flow_ctrl;
    uint8_t               rx_flow_ctrl_thresh;
    uart_sclk_t           source_clk;
} uart_config_t;

esp_err_t uart_driver_install(uart_port_t port, int rx_buffer_size, int tx_buffer_size,
                              int queue_size, QueueHandle_t* queue, int intr_flags);
esp_err_t uart_driver_delete(uart_port_t port);
esp_err_t uart_param_config(uart_port_t port, const uart_config_t* cfg);
esp_err_t uart_set_pin(uart_port_t port, int tx, int rx, int rts, int cts);
esp_err_t uart_set_rx_full_threshold(uart_port_t port, int threshold);
int       uart_tx_chars(uart_port_t port, const char* data, uint32_t len);
esp_err_t uart_wait_tx_done(uart_port_t port, TickType_t ticks);
int       uart_read_bytes(uart_port_t port, void* buf, uint32_t len, TickType_t ticks);
esp_err_t uart_get_buffered_data_len(uart_port_t port, size_t* len);

#ifdef __cplusplus
}
#endif
