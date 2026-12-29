/**
 * \file HostUart.h
 * \brief The device at the other end of the virtual plugin UART: raw bytes
 *        from the console, or a simulated GM6x QR scanner.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace emu {

/// Sends bytes to the badge at the pace of the baud rate the badge set. Bytes
/// that arrive while no port is open, or while the receive buffer is full,
/// are lost, as on the badge.
void uartSend(const std::string& bytes);

/// True while sent bytes are on their way to the badge.
bool uartLineBusy();

/// Connects a GM6x scanner in place of the raw line: it answers register
/// commands and sends scans in the frame its output register selects.
void scannerConnect();
bool scannerConnected();

/// The scanner reads a code.
/// \return false while no scanner is connected.
bool scannerScan(const std::string& text);

}  // namespace emu
