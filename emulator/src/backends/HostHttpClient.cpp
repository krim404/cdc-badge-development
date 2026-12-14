/**
 * \file HostHttpClient.cpp
 * \brief Host implementation of the esp_http_client shim: HTTP/1.1 over BSD
 *        sockets, HTTPS via mbedTLS. Serves host_api_http.cpp unchanged, so
 *        plugin HTTP requests reach the real internet (FR-035).
 *
 * open() sends the request head, write() the body, fetch_headers() reads the
 * response head and reports every header as HTTP_EVENT_ON_HEADER, read()
 * hands out the de-chunked body. The I/O timeout bounds every receive; a
 * receive that times out returns -ESP_ERR_HTTP_EAGAIN like ESP-IDF.
 * shortcut: every open() starts a new connection (the request asks the server
 * to close it); add connection reuse when keep-alive behaviour must be tested.
 *
 * Dev-tool trade-off: TLS certificates are NOT verified (the badge trusts
 * ESP-IDF's bundle; shipping and updating a CA store in a dev emulator is out
 * of proportion). A warning is logged once per run. --offline short-circuits
 * every request with the plugin-visible network-error contract (FR-036).
 */
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#define strcasecmp _stricmp
#endif

#include "HostNet.h"
#include "cdc_log.h"

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"

extern "C" {
#include "esp_http_client.h"
}

#include "cdc_hal/TlsTrust.h"

namespace {

constexpr const char* TAG = "HostHttp";
constexpr size_t      kMaxHeadBytes = 16 * 1024;
constexpr size_t      kMaxBodyBytes = 16 * 1024 * 1024;
constexpr size_t      kRecvChunk = 4096;
constexpr int         kCrLfLen = 2;
constexpr int         kHexBase = 16;

struct Url {
    bool        https = false;
    std::string host;
    std::string port;
    std::string path;
};

bool parseUrl(const std::string& url, Url& out)
{
    std::string rest;
    if (url.rfind("https://", 0) == 0) {
        out.https = true;
        rest = url.substr(8);
    } else if (url.rfind("http://", 0) == 0) {
        out.https = false;
        rest = url.substr(7);
    } else {
        return false;
    }
    const size_t slash = rest.find('/');
    std::string  authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    out.path = slash == std::string::npos ? "/" : rest.substr(slash);
    const size_t colon = authority.find(':');
    if (colon != std::string::npos) {
        out.host = authority.substr(0, colon);
        out.port = authority.substr(colon + 1);
    } else {
        out.host = authority;
        out.port = out.https ? "443" : "80";
    }
    return !out.host.empty();
}

/// One TCP (+ optional TLS) connection, mbedTLS-net based for portability.
class Connection {
public:
    ~Connection() { close(); }

    bool open(const Url& url)
    {
        mbedtls_net_init(&net_);
        if (mbedtls_net_connect(&net_, url.host.c_str(), url.port.c_str(),
                                MBEDTLS_NET_PROTO_TCP) != 0) {
            return false;
        }
        connected_ = true;
        if (!url.https) {
            return true;
        }

        static bool warned = false;
        if (!warned) {
            warned = true;
            LOG_W(TAG, "TLS certificate verification is DISABLED (dev-only "
                       "emulator; do not treat connections as authenticated)");
        }

        mbedtls_ssl_init(&ssl_);
        mbedtls_ssl_config_init(&conf_);
        mbedtls_entropy_init(&entropy_);
        mbedtls_ctr_drbg_init(&drbg_);
        tls_ = true;
        if (mbedtls_ctr_drbg_seed(&drbg_, mbedtls_entropy_func, &entropy_,
                                  nullptr, 0) != 0 ||
            mbedtls_ssl_config_defaults(&conf_, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
            return false;
        }
        mbedtls_ssl_conf_authmode(&conf_, MBEDTLS_SSL_VERIFY_NONE);
        mbedtls_ssl_conf_rng(&conf_, mbedtls_ctr_drbg_random, &drbg_);
        mbedtls_ssl_conf_read_timeout(&conf_, timeout_ms_);
        if (mbedtls_ssl_setup(&ssl_, &conf_) != 0 ||
            mbedtls_ssl_set_hostname(&ssl_, url.host.c_str()) != 0) {
            return false;
        }
        mbedtls_ssl_set_bio(&ssl_, &net_, mbedtls_net_send, nullptr,
                            mbedtls_net_recv_timeout);
        int rc;
        while ((rc = mbedtls_ssl_handshake(&ssl_)) != 0) {
            if (rc != MBEDTLS_ERR_SSL_WANT_READ && rc != MBEDTLS_ERR_SSL_WANT_WRITE) {
                LOG_W(TAG, "TLS handshake with %s failed (-0x%04x)",
                      url.host.c_str(), (unsigned)-rc);
                return false;
            }
        }
        return true;
    }

    bool writeAll(const uint8_t* data, size_t len)
    {
        size_t off = 0;
        while (off < len) {
            int rc = tls_ ? mbedtls_ssl_write(&ssl_, data + off, len - off)
                          : mbedtls_net_send(&net_, data + off, len - off);
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
                continue;
            }
            if (rc <= 0) {
                return false;
            }
            off += static_cast<size_t>(rc);
        }
        return true;
    }

    /// Receive timeout in ms for the next reads; 0 waits forever.
    void setTimeout(uint32_t ms)
    {
        timeout_ms_ = ms;
        if (tls_) {
            mbedtls_ssl_conf_read_timeout(&conf_, ms);
        }
    }

    /// \return bytes read, 0 at end of stream, MBEDTLS_ERR_SSL_TIMEOUT on
    ///         timeout, another negative value on error.
    int read(uint8_t* buf, size_t len)
    {
        for (;;) {
            int rc = tls_ ? mbedtls_ssl_read(&ssl_, buf, len)
                          : mbedtls_net_recv_timeout(&net_, buf, len, timeout_ms_);
            if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
                continue;
            }
            if (rc == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) {
                return 0;
            }
            return rc;
        }
    }

    void close()
    {
        if (tls_) {
            mbedtls_ssl_close_notify(&ssl_);
            mbedtls_ssl_free(&ssl_);
            mbedtls_ssl_config_free(&conf_);
            mbedtls_ctr_drbg_free(&drbg_);
            mbedtls_entropy_free(&entropy_);
            tls_ = false;
        }
        if (connected_) {
            mbedtls_net_free(&net_);
            connected_ = false;
        }
    }

private:
    mbedtls_net_context      net_;
    mbedtls_ssl_context      ssl_;
    mbedtls_ssl_config       conf_;
    mbedtls_entropy_context  entropy_;
    mbedtls_ctr_drbg_context drbg_;
    bool                     tls_ = false;
    bool                     connected_ = false;
    uint32_t                 timeout_ms_ = 0;
};

}  // namespace

struct esp_http_client {
    esp_http_client_config_t           config;
    std::string                        url;
    esp_http_client_method_t           method = HTTP_METHOD_GET;
    std::map<std::string, std::string> headers;
    int                                timeout_ms = 0;
    std::unique_ptr<Connection>        conn;
    std::vector<uint8_t>               received;  ///< bytes after the response head
    int                                status = 0;
    int64_t                            content_length = -1;  ///< -1: not announced
    bool                               chunked = false;
    bool                               body_read = false;
    bool                               complete = false;
    bool                               timed_out = false;
    std::vector<uint8_t>               body;
    size_t                             read_pos = 0;
};

namespace {

const char* methodName(esp_http_client_method_t method)
{
    switch (method) {
    case HTTP_METHOD_POST:
        return "POST";
    case HTTP_METHOD_PUT:
        return "PUT";
    case HTTP_METHOD_PATCH:
        return "PATCH";
    case HTTP_METHOD_DELETE:
        return "DELETE";
    case HTTP_METHOD_HEAD:
        return "HEAD";
    default:
        return "GET";
    }
}

void fireEvent(esp_http_client* c, esp_http_client_event_id_t id, char* key = nullptr,
               char* value = nullptr)
{
    if (!c->config.event_handler) {
        return;
    }
    esp_http_client_event_t evt = {};
    evt.event_id = id;
    evt.client = c;
    evt.user_data = c->config.user_data;
    evt.header_key = key;
    evt.header_value = value;
    (void)c->config.event_handler(&evt);
}

/// Receive more bytes into `out`. \return bytes read, 0 at end of stream,
/// -1 on error; sets c->timed_out on a receive timeout.
int receive(esp_http_client* c, std::vector<uint8_t>& out)
{
    uint8_t   chunk[kRecvChunk];
    const int n = c->conn->read(chunk, sizeof(chunk));
    if (n > 0) {
        out.insert(out.end(), chunk, chunk + n);
        return n;
    }
    if (n == MBEDTLS_ERR_SSL_TIMEOUT) {
        c->timed_out = true;
        return -1;
    }
    return n == 0 ? 0 : -1;
}

/// Decode a complete chunked body into `out`. \return false while the
/// terminating zero-length chunk has not arrived.
bool dechunk(const std::vector<uint8_t>& raw, std::vector<uint8_t>& out)
{
    out.clear();
    size_t pos = 0;
    for (;;) {
        size_t lineEnd = pos;
        while (lineEnd + 1 < raw.size() &&
               !(raw[lineEnd] == '\r' && raw[lineEnd + 1] == '\n')) {
            ++lineEnd;
        }
        if (lineEnd + 1 >= raw.size()) {
            return false;
        }
        const std::string sizeLine(raw.begin() + static_cast<long>(pos),
                                   raw.begin() + static_cast<long>(lineEnd));
        const unsigned long chunkLen = strtoul(sizeLine.c_str(), nullptr, kHexBase);
        pos = lineEnd + kCrLfLen;
        if (chunkLen == 0) {
            return true;
        }
        if (pos + chunkLen + kCrLfLen > raw.size()) {
            return false;
        }
        out.insert(out.end(), raw.begin() + static_cast<long>(pos),
                   raw.begin() + static_cast<long>(pos + chunkLen));
        pos += chunkLen + kCrLfLen;
    }
}

/// Whether `raw` holds the whole body announced by the response head.
bool bodyComplete(esp_http_client* c, const std::vector<uint8_t>& raw)
{
    if (c->chunked) {
        return dechunk(raw, c->body);
    }
    if (c->content_length >= 0 &&
        raw.size() >= static_cast<size_t>(c->content_length)) {
        c->body.assign(raw.begin(), raw.begin() + static_cast<long>(c->content_length));
        return true;
    }
    return false;
}

/// Receive the body until it is complete, the stream ends or a receive
/// fails, then keep it for read().
void readWholeBody(esp_http_client* c)
{
    c->body_read = true;
    std::vector<uint8_t> raw = std::move(c->received);
    while (!(c->complete = bodyComplete(c, raw))) {
        if (raw.size() > kMaxBodyBytes) {
            LOG_W(TAG, "response body exceeds %zu bytes", kMaxBodyBytes);
            break;
        }
        const int n = receive(c, raw);
        if (n == 0 && !c->chunked && c->content_length < 0) {
            // A body without length or chunking ends with the connection.
            c->body = std::move(raw);
            c->complete = true;
            break;
        }
        if (n <= 0) {
            if (!c->chunked) {
                c->body = std::move(raw);
            }
            break;
        }
    }
}

std::string trim(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

}  // namespace

extern "C" {

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config)
{
    if (!config || !config->url) {
        return nullptr;
    }
    auto* client = new esp_http_client();
    client->config = *config;
    client->url = config->url;
    client->method = config->method;
    client->timeout_ms = config->timeout_ms;
    return client;
}

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client)
{
    delete client;
    return ESP_OK;
}

esp_err_t esp_http_client_set_url(esp_http_client_handle_t client, const char* url)
{
    if (!client || !url) {
        return ESP_ERR_INVALID_ARG;
    }
    if (url[0] == '/') {
        // Same-origin redirect target: keep scheme and authority.
        Url parsed;
        if (!parseUrl(client->url, parsed)) {
            return ESP_ERR_INVALID_ARG;
        }
        const std::string scheme = parsed.https ? "https://" : "http://";
        client->url = scheme + parsed.host + ":" + parsed.port + url;
        return ESP_OK;
    }
    client->url = url;
    return ESP_OK;
}

esp_err_t esp_http_client_set_method(esp_http_client_handle_t client,
                                     esp_http_client_method_t method)
{
    if (!client) {
        return ESP_ERR_INVALID_ARG;
    }
    client->method = method;
    return ESP_OK;
}

esp_err_t esp_http_client_set_header(esp_http_client_handle_t client,
                                     const char* key, const char* value)
{
    if (!client || !key || !value) {
        return ESP_ERR_INVALID_ARG;
    }
    client->headers[key] = value;
    return ESP_OK;
}

esp_err_t esp_http_client_delete_header(esp_http_client_handle_t client, const char* key)
{
    if (!client || !key) {
        return ESP_ERR_INVALID_ARG;
    }
    client->headers.erase(key);
    return ESP_OK;
}

esp_err_t esp_http_client_set_timeout_ms(esp_http_client_handle_t client, int timeout_ms)
{
    if (!client) {
        return ESP_ERR_INVALID_ARG;
    }
    client->timeout_ms = timeout_ms;
    if (client->conn) {
        client->conn->setTimeout(static_cast<uint32_t>(timeout_ms));
    }
    return ESP_OK;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t client, int write_len)
{
    if (!client || write_len < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    (void)esp_http_client_close(client);
    if (emu::HostWifi::isOffline()) {
        LOG_W(TAG, "--offline: request to %s fails with a network error",
              client->url.c_str());
        return ESP_FAIL;
    }
    Url parsed;
    if (!parseUrl(client->url, parsed)) {
        LOG_W(TAG, "unsupported URL: %s", client->url.c_str());
        return ESP_FAIL;
    }
    client->conn.reset(new Connection());
    client->conn->setTimeout(static_cast<uint32_t>(client->timeout_ms));
    if (!client->conn->open(parsed)) {
        LOG_W(TAG, "connect to %s:%s failed", parsed.host.c_str(), parsed.port.c_str());
        client->conn.reset();
        return ESP_FAIL;
    }
    fireEvent(client, HTTP_EVENT_ON_CONNECTED);

    std::string request = std::string(methodName(client->method)) + " " + parsed.path +
                          " HTTP/1.1\r\nConnection: close\r\nAccept-Encoding: identity\r\n";
    bool haveHost = false;
    bool haveUa = false;
    for (const auto& [key, value] : client->headers) {
        request += key + ": " + value + "\r\n";
        haveHost = haveHost || strcasecmp(key.c_str(), "Host") == 0;
        haveUa = haveUa || strcasecmp(key.c_str(), "User-Agent") == 0;
    }
    if (!haveHost) {
        request += "Host: " + parsed.host + "\r\n";
    }
    if (!haveUa) {
        request += "User-Agent: cdc-badge-emulator\r\n";
    }
    if (write_len > 0 || client->method == HTTP_METHOD_POST ||
        client->method == HTTP_METHOD_PUT) {
        request += "Content-Length: " + std::to_string(write_len) + "\r\n";
    }
    request += "\r\n";
    if (!client->conn->writeAll(reinterpret_cast<const uint8_t*>(request.data()),
                                request.size())) {
        (void)esp_http_client_close(client);
        return ESP_FAIL;
    }
    fireEvent(client, HTTP_EVENT_HEADERS_SENT);
    return ESP_OK;
}

int esp_http_client_write(esp_http_client_handle_t client, const char* buffer, int len)
{
    if (!client || !client->conn || !buffer || len < 0) {
        return -1;
    }
    return client->conn->writeAll(reinterpret_cast<const uint8_t*>(buffer),
                                  static_cast<size_t>(len))
               ? len
               : -1;
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client)
{
    if (!client || !client->conn) {
        return ESP_FAIL;
    }
    std::vector<uint8_t> raw;
    size_t               headEnd = std::string::npos;
    while (headEnd == std::string::npos) {
        if (raw.size() > kMaxHeadBytes) {
            return ESP_FAIL;
        }
        if (receive(client, raw) <= 0) {
            return client->timed_out ? -ESP_ERR_HTTP_EAGAIN : ESP_FAIL;
        }
        const std::string text(raw.begin(), raw.end());
        headEnd = text.find("\r\n\r\n");
    }
    const std::string head(raw.begin(), raw.begin() + static_cast<long>(headEnd));
    client->received.assign(raw.begin() + static_cast<long>(headEnd + 4), raw.end());
    if (sscanf(head.c_str(), "HTTP/%*d.%*d %d", &client->status) != 1) {
        return ESP_FAIL;
    }
    size_t lineStart = head.find("\r\n");
    while (lineStart != std::string::npos) {
        lineStart += kCrLfLen;
        const size_t lineEnd = head.find("\r\n", lineStart);
        const std::string line = head.substr(lineStart, lineEnd - lineStart);
        lineStart = lineEnd;
        const size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        std::string key = trim(line.substr(0, colon));
        std::string value = trim(line.substr(colon + 1));
        if (strcasecmp(key.c_str(), "Content-Length") == 0) {
            client->content_length = strtoll(value.c_str(), nullptr, 10);
        } else if (strcasecmp(key.c_str(), "Transfer-Encoding") == 0 &&
                   strcasecmp(value.c_str(), "chunked") == 0) {
            client->chunked = true;
        }
        fireEvent(client, HTTP_EVENT_ON_HEADER, key.data(), value.data());
    }
    // ESP-IDF reports 0 for a body without a Content-Length.
    return client->chunked || client->content_length < 0 ? 0 : client->content_length;
}

int esp_http_client_get_status_code(esp_http_client_handle_t client)
{
    return client ? client->status : 0;
}

int esp_http_client_read(esp_http_client_handle_t client, char* buffer, int len)
{
    if (!client || !client->conn || !buffer || len <= 0) {
        return ESP_FAIL;
    }
    if (!client->body_read) {
        readWholeBody(client);
    }
    const size_t remaining = client->body.size() - client->read_pos;
    if (remaining == 0) {
        return client->timed_out ? -ESP_ERR_HTTP_EAGAIN : 0;
    }
    const size_t n = remaining < static_cast<size_t>(len) ? remaining
                                                          : static_cast<size_t>(len);
    memcpy(buffer, client->body.data() + client->read_pos, n);
    client->read_pos += n;
    return static_cast<int>(n);
}

bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client)
{
    return client && client->complete && client->read_pos == client->body.size();
}

esp_err_t esp_http_client_close(esp_http_client_handle_t client)
{
    if (!client) {
        return ESP_ERR_INVALID_ARG;
    }
    if (client->conn) {
        client->conn.reset();
        fireEvent(client, HTTP_EVENT_DISCONNECTED);
    }
    client->received.clear();
    client->status = 0;
    client->content_length = -1;
    client->chunked = false;
    client->body_read = false;
    client->complete = false;
    client->timed_out = false;
    client->body.clear();
    client->read_pos = 0;
    return ESP_OK;
}

}  // extern "C"

namespace cdc::hal {

esp_err_t attachTlsTrust(void* conf)
{
    // No trust store off-device: certificates are not verified (see above).
    (void)conf;
    return ESP_OK;
}

}  // namespace cdc::hal
