/**
 * \file driver/spi_master.h (host shim) - an SPI bus without a device, for the
 * firmware's host_api_spi.cpp: transfers succeed and read the level of the
 * undriven MISO pin. The EpdSpi transport is replaced by EpdSpiStub.cpp.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void* spi_device_handle_t;
typedef void* spi_host_device_t_ptr;

typedef enum {
    SPI1_HOST = 0,
    SPI2_HOST = 1,
    SPI3_HOST = 2,
} spi_host_device_t;

#define SPI_DMA_CH_AUTO 3

typedef struct {
    int mosi_io_num;
    int miso_io_num;
    int sclk_io_num;
    int quadwp_io_num;
    int quadhd_io_num;
    int max_transfer_sz;
} spi_bus_config_t;

typedef struct {
    uint8_t  command_bits;
    uint8_t  address_bits;
    uint8_t  dummy_bits;
    uint8_t  mode;
    uint16_t duty_cycle_pos;
    uint16_t cs_ena_pretrans;
    uint8_t  cs_ena_posttrans;
    int      clock_speed_hz;
    int      input_delay_ns;
    int      spics_io_num;
    uint32_t flags;
    int      queue_size;
    void (*pre_cb)(void*);
    void (*post_cb)(void*);
} spi_device_interface_config_t;

typedef struct spi_transaction_t {
    uint32_t    flags;
    uint16_t    cmd;
    uint64_t    addr;
    size_t      length;
    size_t      rxlength;
    void*       user;
    const void* tx_buffer;
    void*       rx_buffer;
} spi_transaction_t;

/* MISO pin of the bus this source file opened. */
static int emu_spi_miso __attribute__((unused)) = -1;

static inline esp_err_t spi_bus_initialize(spi_host_device_t host,
                                           const spi_bus_config_t* cfg, int dma)
{
    (void)host;
    emu_spi_miso = cfg->miso_io_num;
    (void)dma;
    return ESP_OK;
}
static inline esp_err_t spi_bus_free(spi_host_device_t host)
{
    (void)host;
    return ESP_OK;
}
static inline esp_err_t spi_bus_remove_device(spi_device_handle_t dev)
{
    (void)dev;
    return ESP_OK;
}
static inline esp_err_t spi_bus_add_device(spi_host_device_t host,
                                           const spi_device_interface_config_t* cfg,
                                           spi_device_handle_t* out)
{
    (void)host;
    (void)cfg;
    if (out) {
        *out = out; /* any non-null handle */
    }
    return ESP_OK;
}
static inline esp_err_t spi_device_transmit(spi_device_handle_t dev,
                                            spi_transaction_t* txn)
{
    (void)dev;
    if (txn->rx_buffer) {
        memset(txn->rx_buffer, gpio_get_level(emu_spi_miso) ? 0xFF : 0x00, txn->length / 8);
    }
    return ESP_OK;
}
static inline esp_err_t spi_device_polling_transmit(spi_device_handle_t dev,
                                                    spi_transaction_t* txn)
{
    (void)dev;
    (void)txn;
    return ESP_OK;
}

#ifdef __cplusplus
}
#endif
