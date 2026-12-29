/**
 * \file HostUart.cpp
 * \brief One virtual UART (UART_NUM_1, the plugin UART) behind the
 *        driver/uart.h shim, so the firmware's host_api_uart.cpp and
 *        UartTrigger.cpp run unchanged. See HostUart.h for the far end.
 *
 * Received bytes pass the line in virtual time, ten bit times each, and wait
 * in the receive buffer the driver was installed with. Sent bytes go to the
 * scanner, or to the log without one. Opened with one pin for both directions
 * the port also receives what it sends.
 */
#include "HostUart.h"

#include <algorithm>
#include <cstdio>
#include <deque>
#include <map>
#include <vector>

#include "VirtualClock.h"

extern "C" {
#include "driver/uart.h"
#include "freertos/task.h"
}

namespace {

constexpr int64_t kBitsPerByte = 10;  // start bit, 8 data bits, stop bit
constexpr int64_t kUsPerSecond = 1000000;
constexpr int     kDefaultBaud = 9600;

struct Port {
    bool   installed = false;
    size_t capacity = 0;
    int    baud = kDefaultBaud;
    int    tx = UART_PIN_NO_CHANGE;
    int    rx = UART_PIN_NO_CHANGE;
    std::deque<uint8_t> buffer;
};

Port                g_port;
std::deque<uint8_t> g_line;          ///< bytes on their way to the badge
int64_t             g_line_us = 0;   ///< time the last byte of g_line that arrived was complete

/// Moves the bytes that had time to arrive from the line to the buffer.
void receiveLine()
{
    const int64_t byteUs = kBitsPerByte * kUsPerSecond / g_port.baud;
    const int64_t now = emu::VirtualClock::instance().nowUs();
    while (!g_line.empty() && g_line_us + byteUs <= now) {
        g_line_us += byteUs;
        if (g_port.installed && g_port.rx != UART_PIN_NO_CHANGE &&
            g_port.buffer.size() < g_port.capacity) {
            g_port.buffer.push_back(g_line.front());
        }
        g_line.pop_front();
    }
}

/// GM6x scanner: the register commands of the manufacturer's serial protocol
/// (0x7E 0x00, type, count, register, data, CRC) and its two scan formats.
class Scanner {
public:
    void receive(const uint8_t* bytes, size_t len)
    {
        received_.insert(received_.end(), bytes, bytes + len);
        while (takeCommand()) {}
    }

    std::string scan(const std::string& text) const
    {
        const uint8_t output = registerAt(kRegOutput);
        std::string data;
        if (output & kOutputPrefix) {
            for (uint16_t i = 0; i < registerAt(kRegPrefixLength) >> 4; ++i) {
                data += static_cast<char>(registerAt(static_cast<uint16_t>(kRegPrefix + i)));
            }
        }
        if (output & kOutputCodeId) {
            data += kQrCodeId;
        }
        data += text;
        if (!(output & kOutputFramed)) {
            return data + "\r";
        }
        std::string frame(1, kScanHead);
        frame += static_cast<char>((data.size() >> 8) & 0xFF);
        frame += static_cast<char>(data.size() & 0xFF);
        return frame + data;
    }

private:
    static constexpr uint8_t  kHead[2] = {0x7E, 0x00};
    static constexpr uint8_t  kTypeRead = 0x07;
    static constexpr uint8_t  kTypeWrite = 0x08;
    static constexpr uint8_t  kTypeSave = 0x09;
    static constexpr size_t   kFixedBytes = 6;  // head, type, count, register
    static constexpr size_t   kCrcBytes = 2;
    static constexpr char     kScanHead = 0x03;
    static constexpr uint16_t kRegOutput = 0x0060;
    static constexpr uint8_t  kOutputFramed = 0x80;
    static constexpr uint8_t  kOutputPrefix = 0x08;
    static constexpr uint8_t  kOutputCodeId = 0x04;
    static constexpr uint16_t kRegPrefixLength = 0x0062;  // bits 7-4
    static constexpr uint16_t kRegPrefix = 0x0063;
    static constexpr char     kQrCodeId = 'Q';

    uint8_t registerAt(uint16_t reg) const
    {
        const auto it = registers_.find(reg);
        return it == registers_.end() ? 0 : it->second;
    }

    static void reply(const std::vector<uint8_t>& data)
    {
        std::vector<uint8_t> out = {0x02, 0x00, 0x00, static_cast<uint8_t>(data.size())};
        out.insert(out.end(), data.begin(), data.end());
        const uint16_t crc = crcOf(out.data() + 2, out.size() - 2);
        out.push_back(static_cast<uint8_t>(crc >> 8));
        out.push_back(static_cast<uint8_t>(crc));
        emu::uartSend(std::string(out.begin(), out.end()));
    }

    /// CRC-CCITT with polynomial 0x1021 and start value 0.
    static uint16_t crcOf(const uint8_t* data, size_t len)
    {
        uint16_t crc = 0;
        for (size_t i = 0; i < len; ++i) {
            crc = static_cast<uint16_t>(crc ^ (data[i] << 8));
            for (int bit = 0; bit < 8; ++bit) {
                crc = static_cast<uint16_t>((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
            }
        }
        return crc;
    }

    /// \return true when a command or a byte that starts none was taken.
    bool takeCommand()
    {
        if (received_.empty()) {
            return false;
        }
        const size_t head = std::min(received_.size(), sizeof(kHead));
        if (!std::equal(kHead, kHead + head, received_.begin())) {
            received_.erase(received_.begin());
            return true;
        }
        if (received_.size() < kFixedBytes) {
            return false;
        }
        const uint8_t  type = received_[2];
        const uint8_t  count = received_[3];
        const uint16_t reg = static_cast<uint16_t>(received_[4] << 8 | received_[5]);
        const size_t   data = type == kTypeWrite ? count : 1;
        const size_t   total = kFixedBytes + data + kCrcBytes;
        if (received_.size() < total) {
            return false;
        }
        const uint16_t crc = crcOf(received_.data() + sizeof(kHead), total - sizeof(kHead) - kCrcBytes);
        const uint16_t sent = static_cast<uint16_t>(received_[total - 2] << 8 | received_[total - 1]);
        if (crc == sent && type == kTypeWrite) {
            for (size_t i = 0; i < count; ++i) {
                registers_[static_cast<uint16_t>(reg + i)] = received_[kFixedBytes + i];
            }
            fprintf(stderr, "I (HostUart) scanner register 0x%04X: %u byte(s) written\n", reg, count);
            reply({0x00});
        } else if (crc == sent && type == kTypeSave) {
            fprintf(stderr, "I (HostUart) scanner settings saved\n");
            reply({0x00});
        } else if (crc == sent && type == kTypeRead) {
            std::vector<uint8_t> values;
            for (size_t i = 0; i < received_[kFixedBytes]; ++i) {
                values.push_back(registerAt(static_cast<uint16_t>(reg + i)));
            }
            reply(values);
        }
        received_.erase(received_.begin(), received_.begin() + static_cast<long>(total));
        return true;
    }

    std::vector<uint8_t>        received_;
    std::map<uint16_t, uint8_t> registers_;
};

Scanner g_scanner;
bool    g_scanner_connected = false;

}  // namespace

namespace emu {

void uartSend(const std::string& bytes)
{
    receiveLine();
    if (g_line.empty()) {
        g_line_us = VirtualClock::instance().nowUs();
    }
    g_line.insert(g_line.end(), bytes.begin(), bytes.end());
}

bool uartLineBusy()
{
    receiveLine();
    return !g_line.empty();
}

void scannerConnect() { g_scanner_connected = true; }

bool scannerConnected() { return g_scanner_connected; }

bool scannerScan(const std::string& text)
{
    if (!g_scanner_connected) {
        return false;
    }
    uartSend(g_scanner.scan(text));
    return true;
}

}  // namespace emu

extern "C" {

esp_err_t uart_driver_install(uart_port_t port, int rx_buffer_size, int tx_buffer_size,
                              int queue_size, QueueHandle_t* queue, int intr_flags)
{
    (void)tx_buffer_size;
    (void)queue_size;
    (void)queue;
    (void)intr_flags;
    if (port != UART_NUM_1 || g_port.installed) {
        return ESP_FAIL;
    }
    receiveLine();
    g_port = Port{};
    g_port.installed = true;
    g_port.capacity = static_cast<size_t>(rx_buffer_size);
    return ESP_OK;
}

esp_err_t uart_driver_delete(uart_port_t port)
{
    (void)port;
    receiveLine();
    g_port.installed = false;
    g_port.buffer.clear();
    return ESP_OK;
}

esp_err_t uart_param_config(uart_port_t port, const uart_config_t* cfg)
{
    (void)port;
    if (!cfg || cfg->baud_rate <= 0) {
        return ESP_ERR_INVALID_ARG;
    }
    receiveLine();
    g_port.baud = cfg->baud_rate;
    return ESP_OK;
}

esp_err_t uart_set_pin(uart_port_t port, int tx, int rx, int rts, int cts)
{
    (void)port;
    (void)rts;
    (void)cts;
    g_port.tx = tx;
    g_port.rx = rx;
    return ESP_OK;
}

esp_err_t uart_set_rx_full_threshold(uart_port_t port, int threshold)
{
    (void)port;
    (void)threshold;
    return ESP_OK;
}

int uart_tx_chars(uart_port_t port, const char* data, uint32_t len)
{
    (void)port;
    if (!g_port.installed || !data) {
        return -1;
    }
    if (g_port.tx == g_port.rx) {
        emu::uartSend(std::string(data, len));
    }
    if (g_scanner_connected) {
        g_scanner.receive(reinterpret_cast<const uint8_t*>(data), len);
    } else {
        fprintf(stderr, "I (HostUart) sent %u byte(s):", (unsigned)len);
        for (uint32_t i = 0; i < len; ++i) {
            fprintf(stderr, " %02X", static_cast<unsigned char>(data[i]));
        }
        fprintf(stderr, "\n");
    }
    return static_cast<int>(len);
}

esp_err_t uart_wait_tx_done(uart_port_t port, TickType_t ticks)
{
    (void)port;
    (void)ticks;
    return ESP_OK;
}

int uart_read_bytes(uart_port_t port, void* buf, uint32_t len, TickType_t ticks)
{
    (void)port;
    if (!g_port.installed || !buf) {
        return -1;
    }
    receiveLine();
    for (; ticks > 0 && g_port.buffer.size() < len; --ticks) {
        vTaskDelay(1);
        receiveLine();
    }
    const size_t n = std::min<size_t>(len, g_port.buffer.size());
    std::copy_n(g_port.buffer.begin(), n, static_cast<uint8_t*>(buf));
    g_port.buffer.erase(g_port.buffer.begin(), g_port.buffer.begin() + static_cast<long>(n));
    return static_cast<int>(n);
}

esp_err_t uart_get_buffered_data_len(uart_port_t port, size_t* len)
{
    (void)port;
    if (!g_port.installed || !len) {
        return ESP_FAIL;
    }
    receiveLine();
    *len = g_port.buffer.size();
    return ESP_OK;
}

}  // extern "C"
