/**
 * \file HostGpio.cpp
 * \brief Virtual pin bank behind the driver/gpio.h shim, an empty expansion
 *        I2C bus and an absent SAO EEPROM, so the firmware's
 *        host_api_gpio.cpp runs unchanged with its capability and pin policy.
 *
 * An output keeps the level written to it, an input reads its pull level
 * (low without a pull-up). Every level change of an output is logged. The
 * expansion bus has no device: probes find nothing, transfers fail.
 */
#include <array>
#include <cstdio>

#include "cdc_hal/II2cBus.h"
#include "mod_sao/sao.h"

extern "C" {
#include "driver/gpio.h"
}

namespace {

/// ESP32-S3 GPIO numbers 0..48.
constexpr size_t kPinCount = 49;

struct Pin {
    bool output = false;
    bool pullUp = false;
    int  level = 0;
};

std::array<Pin, kPinCount> g_pins{};

bool validPin(gpio_num_t pin)
{
    return pin >= 0 && static_cast<size_t>(pin) < kPinCount;
}

void setMode(gpio_num_t pin, gpio_mode_t mode)
{
    Pin& p = g_pins[static_cast<size_t>(pin)];
    p.output = mode == GPIO_MODE_OUTPUT || mode == GPIO_MODE_OUTPUT_OD ||
               mode == GPIO_MODE_INPUT_OUTPUT || mode == GPIO_MODE_INPUT_OUTPUT_OD;
    if (!p.output) {
        p.level = p.pullUp ? 1 : 0;
    }
}

/// Expansion bus without devices.
class EmptyI2cBus : public cdc::hal::II2cBus {
public:
    bool init() override { return true; }
    bool start() override { return true; }
    void stop() override {}
    cdc::core::ServiceState getState() const override
    {
        return cdc::core::ServiceState::STARTED;
    }
    const char* getName() const override { return "EmptyI2cBus"; }

    esp_err_t addDevice(uint8_t, cdc::hal::I2cDeviceHandle*) override { return ESP_ERR_NOT_FOUND; }
    esp_err_t writeReg(cdc::hal::I2cDeviceHandle, uint8_t, const uint8_t*, size_t) override
    {
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t readReg(cdc::hal::I2cDeviceHandle, uint8_t, uint8_t*, size_t) override
    {
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t writeRaw(uint8_t, const uint8_t*, size_t) override { return ESP_ERR_NOT_FOUND; }
    esp_err_t readRaw(uint8_t, uint8_t*, size_t) override { return ESP_ERR_NOT_FOUND; }
    esp_err_t writeReadRaw(uint8_t, const uint8_t*, size_t, uint8_t*, size_t) override
    {
        return ESP_ERR_NOT_FOUND;
    }
    bool probe(uint8_t) override { return false; }
    esp_err_t eepromRead(uint8_t, cdc::hal::EepromAddressing, uint16_t, uint8_t*, size_t) override
    {
        return ESP_ERR_NOT_FOUND;
    }
    esp_err_t eepromWrite(uint8_t, cdc::hal::EepromAddressing, uint16_t, const uint8_t*,
                          size_t) override
    {
        return ESP_ERR_NOT_FOUND;
    }
};

}  // namespace

extern "C" {

esp_err_t gpio_config(const gpio_config_t* cfg)
{
    if (!cfg) {
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t pin = 0; pin < kPinCount; ++pin) {
        if ((cfg->pin_bit_mask >> pin) & 1u) {
            g_pins[pin].pullUp = cfg->pull_up_en == GPIO_PULLUP_ENABLE;
            setMode(static_cast<gpio_num_t>(pin), cfg->mode);
        }
    }
    return ESP_OK;
}

esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    setMode(pin, mode);
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    Pin& p = g_pins[static_cast<size_t>(pin)];
    const int value = level != 0 ? 1 : 0;
    if (p.output && p.level != value) {
        fprintf(stderr, "I (HostGpio) GPIO %d -> %d\n", pin, value);
    }
    p.level = value;
    return ESP_OK;
}

int gpio_get_level(gpio_num_t pin)
{
    return validPin(pin) ? g_pins[static_cast<size_t>(pin)].level : 0;
}

esp_err_t gpio_set_pull_mode(gpio_num_t pin, gpio_pull_mode_t pull)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    Pin& p = g_pins[static_cast<size_t>(pin)];
    p.pullUp = pull == GPIO_PULLUP_ONLY || pull == GPIO_PULLUP_PULLDOWN;
    if (!p.output) {
        p.level = p.pullUp ? 1 : 0;
    }
    return ESP_OK;
}

esp_err_t gpio_reset_pin(gpio_num_t pin)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    g_pins[static_cast<size_t>(pin)] = Pin{};
    return ESP_OK;
}

}  // extern "C"

esp_err_t sao_eeprom_read(uint16_t offset, uint8_t* buf, size_t len)
{
    // No SAO is attached: the firmware's result without an I2C bus.
    (void)offset;
    (void)buf;
    (void)len;
    return ESP_FAIL;
}

esp_err_t sao_eeprom_write(uint16_t offset, const uint8_t* buf, size_t len)
{
    (void)offset;
    (void)buf;
    (void)len;
    return ESP_FAIL;
}

namespace cdc::hal {

II2cBus* getI2cBus1()
{
    static EmptyI2cBus bus;
    return &bus;
}

}  // namespace cdc::hal
