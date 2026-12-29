/**
 * \file HostGpio.h
 * \brief Input side of the virtual pin bank: the level a device outside the
 *        badge puts on a pin.
 */
#pragma once

#include <cstdint>

namespace emu {

enum class PinDrive : uint8_t { None, Low, High };

/// Drives an input pin; PinDrive::None leaves it to its pull. An edge reaches
/// the interrupt handler of the pin at once.
/// \return false when the ESP32-S3 has no such pin.
bool gpioDrive(int pin, PinDrive drive);

}  // namespace emu
