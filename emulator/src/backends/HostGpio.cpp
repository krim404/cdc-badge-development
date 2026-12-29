/**
 * \file HostGpio.cpp
 * \brief Virtual pin bank behind the driver/gpio.h shim, an empty expansion
 *        I2C bus and an absent SAO EEPROM, so the firmware's
 *        host_api_gpio.cpp runs unchanged with its capability and pin policy.
 *
 * An output keeps the level written to it, an input reads the level gpioDrive()
 * puts on it, else its pull level (low without a pull-up). Every level change
 * of an output is logged, and every level change calls the handler of an
 * enabled matching interrupt. The expansion bus has no device: probes find nothing, transfers fail.
 */
#include <array>
#include <cstdio>

#include "HostGpio.h"
#include "cdc_hal/II2cBus.h"
#include "mod_sao/sao.h"

extern "C" {
#include "driver/gpio.h"
}

namespace {

/// ESP32-S3 GPIO numbers 0..48.
constexpr size_t kPinCount = 49;

struct Pin {
    bool            output = false;
    bool            pullUp = false;
    int             written = 0;  ///< level of an output
    gpio_int_type_t intrType = GPIO_INTR_DISABLE;
    bool            intrEnabled = false;
    gpio_isr_t      handler = nullptr;
    void*           handlerArg = nullptr;
};

std::array<Pin, kPinCount> g_pins{};
/// Level a device outside puts on the pin; survives a pin reset.
std::array<emu::PinDrive, kPinCount> g_drive{};

bool validPin(gpio_num_t pin)
{
    return pin >= 0 && static_cast<size_t>(pin) < kPinCount;
}

int levelOf(size_t pin)
{
    const Pin& p = g_pins[pin];
    if (p.output) {
        return p.written;
    }
    if (g_drive[pin] != emu::PinDrive::None) {
        return g_drive[pin] == emu::PinDrive::High ? 1 : 0;
    }
    return p.pullUp ? 1 : 0;
}

/// Runs `change` on the pin and calls the interrupt handler when that changed
/// its level the way the interrupt type asks for.
template <typename Change>
void changePin(size_t pin, Change change)
{
    const int before = levelOf(pin);
    change(g_pins[pin]);
    const int after = levelOf(pin);
    const Pin& p = g_pins[pin];
    if (before == after || !p.intrEnabled || !p.handler) {
        return;
    }
    const gpio_int_type_t edge = after ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE;
    if (p.intrType == GPIO_INTR_ANYEDGE || p.intrType == edge) {
        p.handler(p.handlerArg);
    }
}

bool isOutput(gpio_mode_t mode)
{
    return mode == GPIO_MODE_OUTPUT || mode == GPIO_MODE_OUTPUT_OD ||
           mode == GPIO_MODE_INPUT_OUTPUT || mode == GPIO_MODE_INPUT_OUTPUT_OD;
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

namespace emu {

bool gpioDrive(int pin, PinDrive drive)
{
    if (!validPin(pin)) {
        return false;
    }
    changePin(static_cast<size_t>(pin),
              [&](Pin&) { g_drive[static_cast<size_t>(pin)] = drive; });
    return true;
}

}  // namespace emu

extern "C" {

esp_err_t gpio_config(const gpio_config_t* cfg)
{
    if (!cfg) {
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t pin = 0; pin < kPinCount; ++pin) {
        if ((cfg->pin_bit_mask >> pin) & 1u) {
            changePin(pin, [&](Pin& p) {
                p.pullUp = cfg->pull_up_en == GPIO_PULLUP_ENABLE;
                p.output = isOutput(cfg->mode);
                p.intrType = cfg->intr_type;
                p.intrEnabled = cfg->intr_type != GPIO_INTR_DISABLE;
            });
        }
    }
    return ESP_OK;
}

esp_err_t gpio_set_direction(gpio_num_t pin, gpio_mode_t mode)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    changePin(static_cast<size_t>(pin), [&](Pin& p) { p.output = isOutput(mode); });
    return ESP_OK;
}

esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    const int value = level != 0 ? 1 : 0;
    changePin(static_cast<size_t>(pin), [&](Pin& p) {
        if (p.output && p.written != value) {
            fprintf(stderr, "I (HostGpio) GPIO %d -> %d\n", pin, value);
        }
        p.written = value;
    });
    return ESP_OK;
}

int gpio_get_level(gpio_num_t pin)
{
    return validPin(pin) ? levelOf(static_cast<size_t>(pin)) : 0;
}

esp_err_t gpio_set_pull_mode(gpio_num_t pin, gpio_pull_mode_t pull)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    changePin(static_cast<size_t>(pin), [&](Pin& p) {
        p.pullUp = pull == GPIO_PULLUP_ONLY || pull == GPIO_PULLUP_PULLDOWN;
    });
    return ESP_OK;
}

esp_err_t gpio_pullup_en(gpio_num_t pin) { return gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY); }

esp_err_t gpio_reset_pin(gpio_num_t pin)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    Pin& p = g_pins[static_cast<size_t>(pin)];
    const Pin old = p;
    p = Pin{};
    p.handler = old.handler;
    p.handlerArg = old.handlerArg;
    return ESP_OK;
}

esp_err_t gpio_install_isr_service(int flags)
{
    (void)flags;
    return ESP_OK;
}

esp_err_t gpio_isr_handler_add(gpio_num_t pin, gpio_isr_t handler, void* arg)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    Pin& p = g_pins[static_cast<size_t>(pin)];
    p.handler = handler;
    p.handlerArg = arg;
    p.intrEnabled = true;
    return ESP_OK;
}

esp_err_t gpio_isr_handler_remove(gpio_num_t pin)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    Pin& p = g_pins[static_cast<size_t>(pin)];
    p.handler = nullptr;
    p.intrEnabled = false;
    return ESP_OK;
}

esp_err_t gpio_set_intr_type(gpio_num_t pin, gpio_int_type_t type)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    g_pins[static_cast<size_t>(pin)].intrType = type;
    return ESP_OK;
}

esp_err_t gpio_intr_enable(gpio_num_t pin)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    g_pins[static_cast<size_t>(pin)].intrEnabled = true;
    return ESP_OK;
}

esp_err_t gpio_intr_disable(gpio_num_t pin)
{
    if (!validPin(pin)) {
        return ESP_ERR_INVALID_ARG;
    }
    g_pins[static_cast<size_t>(pin)].intrEnabled = false;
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
