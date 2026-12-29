# Host API map

Canonical signatures live in `vendor/cdc-badge-plugins/sdk/host_api.h` (grouped by
`\defgroup`); the safe Rust wrappers are one module per area under
`vendor/cdc-badge-plugins/sdk/cdc-badge-plugin/src/`. Use this map to find the
right place, then read the actual signature there - do not rely on memory.

This page is the **index**: the **Detailed reference pages** list below points to
the page for each area (signatures + the per-call contracts). For rendered online docs
(GitHub Pages build of the vendored firmware) see the host API reference
<https://krim404.github.io/cdc-badge-os/dev/host-api/> and the Doxygen for
`host_api.h` <https://krim404.github.io/cdc-badge-os/api/host__api_8h.html>; prefer
the pinned `vendor/` sources when they disagree.

| host_api.h defgroup | SDK module | Capability | Notes |
|---------------------|-----------|------------|-------|
| `logging` | `log` | none | `log::info/warn/error/debug(tag, msg)` |
| `time` | `time` | none | uptime, unix time, local time / RTC |
| `alarm` | `alarm` | `alarm` | alarms the firmware stores and rings (shared pool of 64) |
| `lifecycle` | `lifecycle` | `background` / `autoload` | `set_resident(true)` keeps a permitted plugin loaded |
| `power` | `power` | none | battery %, USB state, charge status (read-only) |
| `sysinfo` | `sysinfo` | none | free RAM/PSRAM, version |
| `crypto` | `crypto` | none | hashing, AES helpers |
| `secure_element` | `secure_element` | named `ecc` | TROPIC01 ECC operations |
| `key_access` | `key_access` | `key_access` | SSH login signatures and own 2FA entries, each with the user's consent |
| `http` (streamed) | `http` | `http` | `host_http_open/read/...` |
| `socket` | `socket` | `socket` | TCP/UDP client |
| `net` | `net` | `net_listen` | one inbound TCP listener for all plugins |
| `wifi` | `wifi` | `wifi` | `host_wifi_request()` brings WiFi up |
| `ble` | `ble` | `ble` | GATT peripheral + central |
| `nvs` | `nvs` | none | per-plugin namespaced KV; isolated to `nvs_namespace` |
| `vfat` | `fs` | `vfat` | sandboxed file storage |
| `ui_views` | `ui` | none | toast/message/confirm/list/info; `ui::ListBuilder` |
| `ui_desc` | `describe` | none | amend what speech output says about the plugin's view, announce events |
| `ui_canvas` | `canvas` | none | pixel canvas view + key callback |
| `canvas_anim`, `sprites` | `anim`, `sprite`, `canvas::frames_*` | none | tweens and sprites on canvas elements; firmware-paced frame sequences (`canvas.md`) |
| `qr`, `image`, `surface` | `qr`, `image`, `surface` | none | QR encoding, PNG/JPEG decoding, offscreen 1-bpp surfaces |
| `ui_lowlevel` | `display` | `display_lowlevel` | direct GFX primitives |
| `i18n` | `i18n` | none | `tr_key`, `current_language` |
| `events` | `event` | none | subscribe to EventBus with an action id |
| `keypad` | `keypad` | none | consume key presses |
| `usb_cdc` | `usb` | `usb_cdc` | CDC serial I/O |
| `cmd` | `cmd` | none | receive `PLUGIN CMD <id> <args>` payloads and reply (`cmd::reply`) |
| `msg` | `msg` | `ble` + `message_types` | badge-to-badge MIME-typed transfer |
| `ext_feature` | `feature` | `provides` (provider) | call features another plugin provides |
| `vcard` | `vcard` | `vcard` | own and received vCard store |
| `strings` | (host) | none | explicit display-string normalisation helpers |
| `gpio` (GPIO/PWM/ADC/I2C/SAO) | `gpio`/`i2c`/`sao` | `gpio_pins`/`pwm_pins`/`adc_pins`/`i2c_bus` or `grove`/`sao` | bus 0 reserved |
| `uart` | `uart` | `uart` | one UART on granted pins; `uart_trigger` starts the plugin by a frame |
| `spi` | `spi` | `spi` | one SPI master bus on granted pins |
| `pixel_strip` | `pixel_strip` | `pixel_strip` | addressable LED strip |
| `lockscreen` | `lockscreen` | none | quick-action slot |

## Detailed reference pages

Signatures, per-call contracts and a snippet per family:

| Area | Page |
|------|------|
| Host-rendered views (lists, sliders, menus, dialogs, pickers, icons, speech output, callback contract) | `ui-views.md` |
| Plugin-drawn canvas + widgets | `canvas.md` |
| `nvs`, `fs` (vFAT), `rmem` | `storage.md` |
| `wifi`, `http`, `socket`, `ble`, `msg` | `connectivity.md` |
| `gpio`/`pwm`/`adc`, `uart`, `spi`, triggers, `i2c`, `sao`, `pixel_strip`, low-level `display`, pin policy | `hardware.md` |
| `crypto`, `secure_element` (ECC), `key_access`, `random` | `crypto.md` |
| `time`, `power`, `event`, `i18n`, `keypad`, `cmd`, `sysinfo`, `usb`, `lockscreen`, `log`, `alarm` | `system.md` |

Capability, behavioral flags and lifecycle: `capabilities-and-lifecycle.md`.
Copy-ready patterns: `codebook.md`.

## Counts (rough surface size, for orientation)

`host_ui_*` ~43, `host_view_*` ~30, `host_ble_*` ~27, `host_wifi_*` ~12,
`host_msg_*` / `host_display_*` ~11 each, `host_nvs_*` ~9, `host_http_*` /
`host_gpio_*` / `host_fs_*` / `host_pixel_*` ~8 each, plus crypto/secure-element,
`host_rmem_*` ~6, `host_socket_*`/`host_ecc_*` ~5 each, events/time/etc.

## Forbidden (not exported to plugins, regardless of capability)

Anything touching the lock-screen / PIN system, BLE bond management, charger
control, deep sleep, and direct HID report emission. See the firmware's host API
reference for the exact list. Don't try to reach these.
