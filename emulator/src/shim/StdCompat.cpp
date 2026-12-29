/**
 * \file StdCompat.cpp
 * \brief Non-standard libc helpers the vendored sources expect from newlib
 *        (itoa/utoa are ESP32/newlib extensions missing on glibc/macOS/MSVC),
 *        plus the host definitions of small firmware singletons whose real
 *        implementations do not compile off-device.
 */
#include <cstdio>

extern "C" {

char* itoa(int value, char* str, int base)
{
    if (base == 16) {
        snprintf(str, 34, "%x", value);
    } else if (base == 8) {
        snprintf(str, 34, "%o", value);
    } else {
        snprintf(str, 34, "%d", value);
    }
    return str;
}

char* utoa(unsigned value, char* str, int base)
{
    if (base == 16) {
        snprintf(str, 34, "%x", value);
    } else if (base == 8) {
        snprintf(str, 34, "%o", value);
    } else {
        snprintf(str, 34, "%u", value);
    }
    return str;
}

}  // extern "C"

/* --- PinManager host definitions: the badge PIN of the emulator is always the
 * factory default 123456 and is never blocked. ------------------------------ */
#include <cstring>

#include "cdc_core/PinManager.h"

namespace cdc::core {

PinManager& PinManager::instance()
{
    static PinManager manager;
    return manager;
}

PinManager::BadgeBlock PinManager::getBadgeBlock() const { return BadgeBlock::NONE; }

uint8_t PinManager::getBadgeRetries() const { return MAX_RETRIES; }

uint32_t PinManager::getLockoutRemainingMs() const { return 0; }

bool PinManager::isBatteryTooLowToStore() const { return false; }

bool PinManager::verifyBadgePin(const char* pin, PinInput input)
{
    (void)input;
    return pin && std::strcmp(pin, "123456") == 0;
}

}  // namespace cdc::core

/* --- ModuleRegistry host definitions: only the lock state exists off-device
 * (no modules). EmulatorCore unlocks before the plugin starts and follows the
 * fake lockscreen. --------------------------------------------------------- */
#include "cdc_core/EventBus.h"
#include "cdc_core/ModuleRegistry.h"

namespace cdc::core {

ModuleRegistry& ModuleRegistry::instance()
{
    static ModuleRegistry registry;
    return registry;
}

void ModuleRegistry::dispatchUnlock()
{
    locked_.store(false, std::memory_order_release);
    EventBus::instance().publish(EventType::SYSTEM_UNLOCK, 0);
}

void ModuleRegistry::dispatchLock()
{
    if (locked_.exchange(true, std::memory_order_acq_rel)) {
        return;
    }
    EventBus::instance().publish(EventType::SYSTEM_LOCK, 0);
}

}  // namespace cdc::core
