# Host-API family coverage notes (T065, FR-008)

How each in-scope family is provided off-device, and how it is verified.
"Reused body" means the firmware's `host_api_<family>.cpp` compiles unchanged
in `emulator/CMakeLists.txt`; the linked backend is what differs.

| Family | Reused body | Backend | Verified by |
|--------|-------------|---------|-------------|
| `canvas` | yes | reused `CanvasView` on host `Gdey029T94`; frame sequences through the reused `FrameStore`/`FrameSequencer`, rendered every tick while one plays | `canvas_demo_snapshot` (pixel-identical frames); canvas_demo page 11 run (`--frames`: the pulse frames cycle on `EVENT_FRAMES_DONE`) |
| `ui_desc` (speech output) | yes | reused `A11yAnnouncer`, `TextCapture` and `PluginDescription`; drawn text comes from the firmware's Adafruit-GFX patch | `triggers` (list and announcement with `--speech`) |
| `ui`, `ui_views` | yes | reused `PluginUiState` + `ViewStack` (std::recursive_mutex shim) | compile + canvas_demo footer/title rendering |
| `display` | yes | HostDisplay -> host `Gdey029T94` | canvas_demo frames |
| `log` | yes | `HostLog.cpp` (stderr + error ring) | log lines in every run |
| `time` | yes | VirtualClock via `esp_timer` shim | deterministic re-runs produce identical hashes |
| `keypad` | yes | HostKeypad KeyEvent buffer (short and long presses in order, drained like AppUi) | `canvas_demo_snapshot` key script `Y,Y`; `alarm_cmd` (Y stops an alarm) |
| `event` | yes (reused EventBus) | FreeRTOS queue shim | covered by T013 compile; runtime exercised in phase-8 example runs |
| `nvs` | yes | HostNvs file KV (`nvs_*` shim) | `test_backends` round-trip + persistence |
| `se` | yes | HostSecureElement (P-256 and Ed25519 from the firmware's `Crypto.cpp`, file RMEM) | `test_backends` external signature verification, RMemHeader round-trip; `se_safety` |
| `crypto` | yes (pure mbedTLS helpers) | the firmware's `Crypto.cpp` on statically linked Mbed TLS 4.1 (PSA), Ed25519 from Monocypher | covered by T013 compile; sha/hmac/base64 are library calls |
| `fs` | yes (sandboxing logic lives in the reused body) | POSIX under `<data>/` via PluginStorage host paths | phase-8 example-set run (`sci_calc` uses vfat) |
| `i18n` | yes (reused I18n) | overlay dir under `<data>/system/i18n` (absent -> English) | covered by T013 compile + canvas_demo strings |
| `cmd` | yes | PluginManagerHost `dispatchCmd`/`consumeCmd`/`replyCmd` with the firmware `CmdReply`; `--cmd` and console `cmd` print the `PLUGIN CMD` reply | `alarm_cmd` (framed reply + status line) |
| `alarm` | yes | firmware `AlarmService`/`AlarmSchedule`/`AlarmView`, polled every tick; HostNvs stores the table | `alarm_cmd` (rings on screen, Y stops it) |
| `gpio` (GPIO/PWM/ADC/I2C/SAO) | yes | virtual pin bank (`HostGpio.cpp`), LEDC/ADC shims, empty expansion I2C bus, no SAO | `sdk_probe` run (pin policy refuses blocked pins), `run_examples.py` (`grove_blink`, `gpio_mqtt`) |
| `gpio_watch`, `gpio_trigger` | yes | pin levels from the console or `--keys`; edges call the firmware's interrupt handlers | `triggers` |
| `uart`, `uart_trigger` | yes | virtual line at the baud rate (`HostUart.cpp`), raw bytes, framed scans or the GM6x simulation; lock alert from the firmware's `TriggerAlertUi.cpp` | `triggers`, `test_backends`, `run_examples.py --all` (`qr_totp`) |
| `spi` | yes | bus without a device, reads the MISO level | `run_examples.py --all` (`sdk_probe`) |
| `key_access` | yes | firmware 2FA store in the HostSecureElement, fixed badge PIN, no SSH key source | `sdk_probe` run (refusals); adding an entry from `qr_totp` by hand |
| `sysinfo` | yes | HostCpuStats (constant plausible load) | covered by T013 compile |
| `strings` | yes (pure CP437 helpers) | reused `RenderHelpers`/`Cp437` | covered by T013 compile |
| `power` | yes | HostPower constants + SleepManager inhibitor host defs | covered by T013 compile |
| `wifi` | yes | HostWifi always-connected + WifiHandlers host defs | phase-6 test (`--offline` keeps WiFi on) |
| `http` | yes | HostHttpClient (sockets + mbedTLS) via `esp_http_client` shim | phase-6/8 live-network runs (excluded from hash gate, FR-036) |
| `socket` | yes | BSD sockets via `lwip/sockets.h` shim | phase-6/8 live-network runs |

Out-of-scope families (`ble`, `pixel_strip`, `usb`) are NOT compiled from
firmware bodies; `src/StubApis.cpp` defines the same symbols with the
`host_api.h` signatures, returning `HOST_ERR_NOT_SUPPORTED` (or a neutral
value) + one log line per symbol (FR-009/FR-010). The same file logs the
firmware's critical-operation feedback reports (`feedback_report*`) as one
line each instead of a toast.

`msg` is functional: the reused `host_api_msg.cpp` runs against a
JSON-packet MessageTransfer backend (`HostMessageTransfer.cpp`) - sends
write `<data>/msg/out/*.json`, `--msg-in`/console `msg-in` injects packets
(with headless wake-up of an unloaded handler); verified by `test_msg.py`.

`lockscreen` is functional against the emulator's fake lockscreen: quick
actions register, appear on the lockscreen and dispatch to the (background-)
resident plugin; verified by `test_lockscreen.py` (path B).
