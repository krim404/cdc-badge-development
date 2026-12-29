# Capabilities, lifecycle & error model

Authoritative manifest field rules: `vendor/cdc-badge-plugins/docs/manifest_schema.md`
and `capabilities.md`. This is the working summary.

## `meta.json` skeleton

Declare only what you use; every gated call needs its capability here or it fails
at runtime with `HOST_ERR_NO_CAPABILITY`. Full field rules: `manifest_schema.md`.

```json
{
  "id": "hello",
  "version": "0.1.0",
  "host_api_level_min": "0.9.4",
  "linear_memory_kb": 192,
  "i18n": { "default_language": "en",
            "meta": { "name": { "en": "Hello" }, "description": { "en": "..." } },
            "strings": { "save": { "en": "Save", "de": "Speichern" } } },
  "capabilities": {
    "wifi": false, "http": false, "socket": false, "net_listen": false,
    "ble": false, "vfat": false, "vcard": false, "alarm": false,
    "display_lowlevel": false, "usb_cdc": false,
    "pixel_strip": false, "ui_exclusive": false,
    "uart": false, "spi": false, "key_access": false,
    "background": false, "autoload": false, "prevent_sleep": false,
    "grove": false, "sao": false,
    "gpio_pins": [], "pwm_pins": [], "adc_pins": [], "i2c_bus": [],
    "rmem": [], "ecc": [], "ble_service_uuids": [], "message_types": [],
    "provides": [],
    "nvs_namespace": "plg_hello"
  },
  "prerequisites": {}
}
```

`linear_memory_kb` caps the whole linear memory, the initial memory included:
a module whose initial memory is larger does not load. The plugin templates
link a 32 KiB shadow stack through `.cargo/config.toml`
(`-zstack-size=32768`); without it Rust links a 1 MiB stack and the module
starts with 1088 KB. `dlmalloc` grows the heap in 64 KB pages, so budget the
peak heap on top (the templates use 192).

`plugin_main!()` writes the host API level of the vendored SDK into the module, and
the firmware refuses a module whose level is above its own. A plugin built here
therefore needs a firmware with host API `0.9.4`, also when it uses older functions
only; keep `host_api_level_min` at that level, so that the web flasher says so
before the upload. `PLUGIN INFO <id>` and the load error name both levels.

## Capability gating (runtime)

A gated call checks the declared capability first; denial returns
`HOST_ERR_NO_CAPABILITY` and the plugin keeps running.

| Call | Required |
|------|----------|
| `host_rmem_{read,write,erase}_named(name, ...)` | `rmem` contains `name` (and `nvs_namespace` declared) |
| `host_ecc_*(name, ...)` | `ecc` contains `name` |
| `host_wifi_request()` | `wifi: true` |
| `host_http_open(...)`, `host_browser_open(url)` | `http: true` |
| `host_net_listen/accept/close` (inbound TCP server) | `net_listen: true` |
| `host_vcard_*` | `vcard: true` |
| `host_alarm_*` | `alarm: true` |
| `host_ext_feature_register_handler(name, ...)` | `provides` contains `name` |
| `host_socket_*` | `socket: true` |
| `host_display_*` (low-level GFX) | `display_lowlevel: true` |
| `host_uart_*` | `uart: true`, and each pin granted like a GPIO pin |
| `host_spi_*` | `spi: true`, and each pin granted like a GPIO pin |
| `host_key_*` | `key_access: true` (gets a second warning before the first start) |
| `host_ble_*` | `ble: true` |
| `host_msg_*` | `ble: true` **and** non-empty `message_types` |
| `host_usb_cdc_*` | `usb_cdc: true` |
| `host_fs_*` (vFAT) | `vfat: true` |
| `host_gpio_*`, `host_gpio_pwm_*`, `host_adc_read` | pin in `gpio_pins`, `pwm_pins` or `adc_pins`, or `grove` (GPIO 2/3), or `sao` (GPIO 15/16) |
| `host_i2c_*` | bus in `i2c_bus` (bus 0 reserved) |
| `host_sao_eeprom_*` | `sao: true` (I2C1 @ 0x50) |
| `host_nvs_*` | always allowed, isolated to `nvs_namespace` |

## Behavioral capabilities

| Capability | Effect |
|------------|--------|
| `background` | Permission to stay loaded and keep receiving `plugin_on_tick` after the user leaves; the plugin must call `lifecycle::set_resident(true)` to stay. |
| `autoload` | Permission to be loaded at boot, headless (`plugin_init`, no `on_enter`); the plugin stays only after `lifecycle::set_resident(true)` in `plugin_init`. Orthogonal to `background`. |
| `uart_trigger` | `{"rx": 3, "baud": 9600, "heads": [3, 4]}`: a framed message on the RX pin starts the plugin (`hardware.md`). Needs `uart`. |
| `gpio_trigger` | `{"pin": 2, "edge": "falling", "pull": "up", "debounce_ms": 20}`: a level change starts the plugin (`hardware.md`). |
| `prevent_sleep` | Holds a sleep inhibitor while loaded; lock screen shows the caffeinated icon. |

## Hardware shortcuts

| Shortcut | Unlocks |
|----------|---------|
| `grove: true` | GPIO 2 (SIG0), GPIO 3 (SIG1) |
| `sao: true` | GPIO 15, GPIO 16, SAO EEPROM at I2C1 0x50 |

## Static checks at load

`host_api_level_min` (`MAJOR.MINOR` or `MAJOR.MINOR.PATCH`) has the firmware's
major and is not above its level;
`linear_memory_kb` in `[16, 4096]` (rounded up to 64 KB pages, it caps the
linear memory); `i2c_bus` does not name bus 0; `rmem`/`ecc` names 1-15 chars
(`rmem` also needs `nvs_namespace`); `ble_service_uuids` are lowercase 128-bit
`8-4-4-4-12`; `nvs_namespace` is `plg_<id>` cut to 15 chars or starts with it,
`[a-z0-9_]`, at most 15 chars (without it the plugin uses `plg_<id>` cut to 15
chars); `gpio_pins`/`pwm_pins`/`adc_pins` name only whitelisted pins (2, 3, 4,
5, 6, 7, 9, 14, 15, 16, 40, and 43/44 without the UART console).

## Lifecycle

```
load → init → prerequisites → on_enter → [running] → on_exit → release → deinit → unload
```

Required exports (the `plugin_main!()` macro generates the two API-level ones):
`plugin_required_api_major/minor`, `plugin_init`, `plugin_deinit`,
`plugin_on_enter`, `plugin_on_exit`.

Optional exports:

| Export | Fired when |
|--------|-----------|
| `plugin_on_action(action_id, idx, user_data)` | a UI view callback fires (bind to `user_data`); delivered on the next tick |
| `plugin_on_button(button_code)` | a key press while one of the plugin's views has the input focus; delivered on the next tick |
| `plugin_on_event(event_type, value)` | a subscribed EventBus event arrives |
| `plugin_on_tick(uptime_ms)` | **~every 50 ms (~20×/second)** - NOT a redraw signal; throttle UI updates to real changes (see e-paper pitfalls) |
| `plugin_on_cmd(len)` | host forwarded a command string (`PLUGIN CMD <id> <args>`); pull with `cmd::consume`, answer with `cmd::reply` / `cmd::reply_line` (4096 bytes per reply), return `0` or a negative `HOST_ERR_*`; `cmd::handle` does all of it |
| `plugin_on_prerequisite_failed(prereq_id, error_code)` | a `callback` prerequisite failed; return `0` to start anyway |

UI, canvas and display calls work only for the foreground plugin of an
unlocked badge: from `plugin_init`, a background resident or the locked badge
a view push returns `HOST_ERR_BUSY` and the other canvas calls
`HOST_ERR_NOT_FOUND`. Push the first view in `plugin_on_enter`.

## Cleanup (`plugin_on_exit` / `plugin_deinit`)

Release in `on_exit` (per visit) or `deinit` (on unload) whatever you acquired, or
the resource leaks and can wedge other plugins or crash on unload:

- pop any view/modal you pushed (`ui::pop` / `ui::pop_to_plugin`) - leaving views on
  the stack at unload has caused use-after-free crashes (see `pitfalls.md`).
- `msg::unregister_handler` / `ble::unregister_service` for anything you registered.
- `ui::release_exclusive` if you took the UI lock; `wifi::release` if you brought WiFi up.
- `gpio::release` / `pwm_stop` / `pixel_strip::deinit` for hardware you claimed.
- `event::unsubscribe` for EventBus subscriptions.

## Prerequisites (`meta.json` `prerequisites`)

Walked in order before `on_enter`; on success the resource is acquired (released
in reverse on exit). The known names are `wifi_connected` (needs `wifi`),
`time_synced`, `battery_min` (`min_pct`), `usb_connected`, `not_charging`,
`min_free_psram` (`kb`), `min_free_dram` (`kb`) and `unlocked`; any other name
stops the start. `on_fail` is `abort` (default) | `warn` | `callback`.

## Error model (Rust SDK)

Fallible calls return `cdc_badge_plugin::Result<T>` with one `Error` enum mapping
the `HOST_ERR_*` codes: `InvalidArg`, `NoCapability`, `NotFound`, `Timeout`,
`NoMemory`, `Busy`, `NotSupported`, `RmemFull`, `Cooldown`, `Generic`, `Other(code)`. Use `?`.
A lookup that can miss returns `Result<Option<T>>` (`Ok(None)` when the item
is absent, e.g. `nvs::get_u32`, `cmd::consume`, `keypad::consume_next`);
infallible reads return the value directly. `log::if_err(tag, result)` logs a
failed result in callbacks that cannot return it.
