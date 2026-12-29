/**
 * \file StubApis.cpp
 * \brief Clean stubs for the out-of-scope host-API families (FR-009/US5):
 *        Bluetooth, pixel strip and USB CDC. Every call returns the defined
 *        "unavailable" contract (HOST_ERR_NOT_SUPPORTED or a neutral
 *        value) and logs once per symbol, so plugins degrade gracefully
 *        and the emulator never crashes.
 *
 * Every host_api.h symbol of these families that WamrImports.cpp registers
 * has a stub here with the header's exact signature. The feedback reports
 * of the reused sources end here as log lines.
 */
#include "cdc_core/feedback_report.h"
#include "cdc_log.h"
#include "plugin_manager/host_api.h"

namespace {

void logUnavailable(const char* symbol)
{
    // One log line per symbol per run keeps scripted output readable.
    LOG_W("HostStub", "%s: unavailable in the emulator (out-of-scope family)",
          symbol);
}

#define STUB_ONCE(symbol)                                                      \
    do {                                                                       \
        static bool warned = false;                                            \
        if (!warned) {                                                         \
            warned = true;                                                     \
            logUnavailable(symbol);                                            \
        }                                                                      \
    } while (0)

}  // namespace

extern "C" {

bool host_ble_is_enabled(void)
{
    STUB_ONCE("host_ble_is_enabled");
    return false;
}

int host_ble_mac(uint8_t out[6])
{
    (void)out;
    STUB_ONCE("host_ble_mac");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_device_name(char* out, size_t out_size)
{
    (void)out;
    (void)out_size;
    STUB_ONCE("host_ble_device_name");
    return HOST_ERR_NOT_SUPPORTED;
}

int8_t host_ble_rssi(void)
{
    STUB_ONCE("host_ble_rssi");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_register_service(ble_service_def_t* def, ble_char_def_t* chars, uint32_t num_chars)
{
    (void)def;
    (void)chars;
    (void)num_chars;
    STUB_ONCE("host_ble_register_service");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_unregister_service(uint32_t service_handle)
{
    (void)service_handle;
    STUB_ONCE("host_ble_unregister_service");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_send_notification(uint32_t char_handle, const uint8_t* data, size_t len)
{
    (void)char_handle;
    (void)data;
    (void)len;
    STUB_ONCE("host_ble_send_notification");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_send_indication(uint32_t char_handle, const uint8_t* data, size_t len)
{
    (void)char_handle;
    (void)data;
    (void)len;
    STUB_ONCE("host_ble_send_indication");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_consume_write(uint32_t char_handle, uint8_t* buf, size_t buf_size)
{
    (void)char_handle;
    (void)buf;
    (void)buf_size;
    STUB_ONCE("host_ble_consume_write");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_scan_start(uint32_t duration_ms)
{
    (void)duration_ms;
    STUB_ONCE("host_ble_scan_start");
    return HOST_ERR_NOT_SUPPORTED;
}

bool host_ble_scan_done(void)
{
    STUB_ONCE("host_ble_scan_done");
    return false;
}

int host_ble_scan_results(ble_scan_result_t* out, size_t* count)
{
    (void)out;
    (void)count;
    STUB_ONCE("host_ble_scan_results");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_connect(const uint8_t addr[6], uint8_t addr_type)
{
    (void)addr;
    (void)addr_type;
    STUB_ONCE("host_ble_connect");
    return HOST_ERR_NOT_SUPPORTED;
}

uint32_t host_ble_conn_handle(void)
{
    STUB_ONCE("host_ble_conn_handle");
    return 0;
}

int host_ble_conn_peer(uint32_t conn, uint8_t addr_out[6], uint8_t* addr_type_out)
{
    (void)conn;
    (void)addr_out;
    (void)addr_type_out;
    STUB_ONCE("host_ble_conn_peer");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_disconnect(uint32_t conn)
{
    (void)conn;
    STUB_ONCE("host_ble_disconnect");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_discover(uint32_t conn, const uint8_t uuid[16], uint32_t action_id)
{
    (void)conn;
    (void)uuid;
    (void)action_id;
    STUB_ONCE("host_ble_discover");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_consume_discovery(ble_remote_char_t* out, size_t* count)
{
    (void)out;
    (void)count;
    STUB_ONCE("host_ble_consume_discovery");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_read_char(uint32_t conn, uint16_t value_handle, uint32_t action_id)
{
    (void)conn;
    (void)value_handle;
    (void)action_id;
    STUB_ONCE("host_ble_read_char");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_consume_read(uint8_t* buf, size_t buf_size)
{
    (void)buf;
    (void)buf_size;
    STUB_ONCE("host_ble_consume_read");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_write_char(uint32_t conn, uint16_t value_handle, const uint8_t* data, size_t len, uint8_t with_response)
{
    (void)conn;
    (void)value_handle;
    (void)data;
    (void)len;
    (void)with_response;
    STUB_ONCE("host_ble_write_char");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_subscribe(uint32_t conn, uint16_t cccd_handle, uint32_t action_id)
{
    (void)conn;
    (void)cccd_handle;
    (void)action_id;
    STUB_ONCE("host_ble_subscribe");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_consume_notification(uint16_t* value_handle_out, uint8_t* buf, size_t buf_size)
{
    (void)value_handle_out;
    (void)buf;
    (void)buf_size;
    STUB_ONCE("host_ble_consume_notification");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_subscribe_char(uint32_t conn, uint16_t value_handle, uint32_t action_id)
{
    (void)conn;
    (void)value_handle;
    (void)action_id;
    STUB_ONCE("host_ble_subscribe_char");
    return HOST_ERR_NOT_SUPPORTED;
}

uint16_t host_ble_get_mtu(uint32_t conn)
{
    (void)conn;
    STUB_ONCE("host_ble_get_mtu");
    return 0;
}

int host_ble_on_write_complete(uint32_t action_id)
{
    (void)action_id;
    STUB_ONCE("host_ble_on_write_complete");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_scan_is_badge(const uint8_t* addr)
{
    (void)addr;
    STUB_ONCE("host_ble_scan_is_badge");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_track_start(const uint8_t* addr)
{
    (void)addr;
    STUB_ONCE("host_ble_track_start");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_track_stop(void)
{
    STUB_ONCE("host_ble_track_stop");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_ble_track_samples(ble_rssi_sample_t* out, size_t* count)
{
    (void)out;
    (void)count;
    STUB_ONCE("host_ble_track_samples");
    return HOST_ERR_NOT_SUPPORTED;
}

/* host_msg_send refuses the address of a paired host; there is none here. */
bool plg_ble_is_paired_device(const uint8_t* addr, uint8_t addr_type)
{
    (void)addr;
    (void)addr_type;
    return false;
}

int host_usb_cdc_write(const uint8_t* data, size_t len)
{
    (void)data;
    (void)len;
    STUB_ONCE("host_usb_cdc_write");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_pixel_strip_init(uint8_t gpio_pin, uint16_t num_pixels, uint8_t format)
{
    (void)gpio_pin;
    (void)num_pixels;
    (void)format;
    STUB_ONCE("host_pixel_strip_init");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_pixel_strip_deinit(void)
{
    STUB_ONCE("host_pixel_strip_deinit");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_pixel_strip_set(uint16_t index, uint8_t r, uint8_t g, uint8_t b)
{
    (void)index;
    (void)r;
    (void)g;
    (void)b;
    STUB_ONCE("host_pixel_strip_set");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_pixel_strip_fill(uint8_t r, uint8_t g, uint8_t b)
{
    (void)r;
    (void)g;
    (void)b;
    STUB_ONCE("host_pixel_strip_fill");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_pixel_strip_clear(void)
{
    STUB_ONCE("host_pixel_strip_clear");
    return HOST_ERR_NOT_SUPPORTED;
}

int host_pixel_strip_refresh(void)
{
    STUB_ONCE("host_pixel_strip_refresh");
    return HOST_ERR_NOT_SUPPORTED;
}

uint16_t host_pixel_strip_length(void)
{
    STUB_ONCE("host_pixel_strip_length");
    return 0;
}

bool host_pixel_strip_ready(void)
{
    STUB_ONCE("host_pixel_strip_ready");
    return false;
}

/* Critical-operation feedback (cdc_core/feedback_report.h): the badge shows a
 * toast; the emulator logs one line per report. */
void feedback_report_detail(feedback_service_t service, feedback_op_t op,
                            feedback_result_t result, const char* detail)
{
    LOG_I("Feedback", "service=%d op=%d result=%d detail=%s",
          static_cast<int>(service), static_cast<int>(op),
          static_cast<int>(result), detail ? detail : "");
}

void feedback_report(feedback_service_t service, feedback_op_t op,
                     feedback_result_t result)
{
    feedback_report_detail(service, op, result, nullptr);
}

}  // extern "C"
