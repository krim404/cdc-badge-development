# CDC Badge Off-Device Plugin Emulator

Runs a plugin's `.wasm` on your desktop against the **same WAMR runtime and
the same `"cdc"` host API (level 0.9, 320 imports)** the badge firmware exposes, and renders
into the **same drawing stack** (`Adafruit_GFX` / CalEPD `Gdey029T94`) the
badge uses - so what you see is what the e-paper shows, pixel for pixel. It
emulates the plugin and the host-API boundary only: no firmware boot, no badge
state machine, no SoC emulation.

## Quick start

```
python scripts/setup.py                      # once: toolchain + submodules
cmake -S emulator -B emulator/build
cmake --build emulator/build --parallel
python tools/badge.py emulate canvas_demo    # opens a window with the frame
```

Prebuilt, self-contained binaries are published per platform by the
`release-emulator` workflow (Linux AppImage, Windows `.exe`, macOS binary).

## CLI

`badge emulate <plugin>` resolves a plugin (in `plugins/`, the vendored
examples, the vendored plugin set, or a direct `.wasm` path), builds it if
needed, and launches the emulator:

| Option | Meaning |
|--------|---------|
| `--no-build` | use the existing `dist/<name>.wasm` |
| `--headless` | no window; PNG/hash output only (CI path) |
| `--keys 1,2,Y,N` | scripted keypad input; `5!` = long press (`N!` cancels the top modal or view, as on the badge), `@name[:v]` = EventBus event with a 32-bit value (e.g. `@battery_low`, `@usb_disconnected`, `@module_event:0x0105`) |
| `--cmd <str\|@file>` | run the badge's `PLUGIN CMD` once: the text reaches `plugin_on_cmd`, stdout shows each reply line as `\| <line>` and then the status line (`OK`, `ERR handler <rc>`, `ERR trap`, `ERR no_handler`, with ` truncated` when the reply exceeded 4096 bytes) |
| `--fail-prereq <name>` | force a declared prerequisite to fail (tests the plugin's error path; honors the manifest's `on_fail`: `warn` continues, `callback` asks `plugin_on_prerequisite_failed` with `HOST_ERR_NOT_FOUND`, `abort` refuses the start) |
| `--frames <dir>` | write a PNG per committed frame |
| `--snapshot <dir>` | regression mode: compare frame hashes, exit non-zero on mismatch |
| `--data <dir>` | base dir for NVS / vFAT sandbox / SE store |
| `--offline` | HTTP/socket fail with the plugin-visible network error; WiFi still reports connected |
| `--seconds <n>` / `--ticks <n>` | advance the virtual clock deterministically |
| `--serve <n>` | run headless in wall-clock time for `n` seconds so real TCP listeners stay reachable |
| `--sim-light-sleep` | simulate a light-sleep wake cycle after the scripted run; sockets stay open |
| `--sim-deep-sleep` | simulate a deep-sleep reboot after the scripted run; unload hooks run, then the plugin reloads |

Interactive window keys: `0`-`9`, `Y`/`Enter` = YES, `N`/`Esc`/`Backspace` =
NO, arrow keys = the badge's navigation digits (Up=2, Left=4, Right=6,
Down=8). Hold a key past 800 ms for a long press; when the active view
requested key repeat (e.g. canvas apps), holding repeats instead. `L` enters
the fake lockscreen.

## Interactive console (the off-device serial-in)

The terminal the emulator was launched from doubles as a command console,
analogous to the badge's serial interface. It is active whenever stdin is a
terminal and the run is not scripted (force it with `--repl`). Firmware log
output goes to stderr and the reused firmware's drawing traces are redirected
there too, so the console stays readable. Commands (`help` lists them):

| Command | Effect |
|---------|--------|
| `key <k>[!]` / `keys <seq>` | press badge keys (`!` = long press, `@name` = event) |
| `paste <text>` | append text to the open T9/password editor (the serial `PASTE` equivalent) |
| `cmd <text>` | deliver text via `plugin_on_cmd` and print the reply like `--cmd` |
| `event <name>[:v]` | publish an EventBus event |
| `advance <ms>` | advance the virtual clock deterministically |
| `screenshot <file>` | write the current frame as PNG |
| `offline <on\|off>` | toggle forced network errors at runtime |
| `status` | plugin id, uptime, network mode |
| `quit` / `exit` | leave |

Unknown commands and bad arguments produce a clear `error: ...` line - the
console never fails silently.

## What is real, what is not

- **Real**: drawing/view stack, plugin manager host-API bodies, WAMR
  interpreter semantics, NVS/vFAT persistence (file-backed under `--data`),
  crypto (mbedTLS P-256, Ed25519), HTTP/socket over your machine's real
  internet connection. WiFi always reports connected. The firmware rules of
  host API 0.9 apply unchanged: a module whose initial memory exceeds
  `linear_memory_kb` does not load, UI, canvas and display calls work only
  for the foreground plugin of an unlocked badge (otherwise view pushes
  return `HOST_ERR_BUSY` and other canvas calls `HOST_ERR_NOT_FOUND`, for
  example from `plugin_init` or a background resident), all plugins share
  the badge's network descriptor budget, and UI callbacks and key presses
  reach the plugin on its next tick.
- **Frame sequences** (`canvas::frames_*`) play at the firmware pace: each
  frame stays at least its frame time and steps on only once it was drawn,
  so every tick renders while a sequence plays (`--frames` captures each
  frame) and `EVENT_FRAMES_DONE` reaches the foreground plugin when it ends.
- **Feedback toasts** of critical operations (a plugin's secure-element key
  create, import, delete or sign, saving the own vCard) are a log line
  (`Feedback: service=<n> op=<n> result=<n> detail=<text>`, the
  `cdc_core/feedback_report.h` enum values) instead of a toast.
- **Alarms** (`alarm` capability): the firmware alarm service stores the
  alarms (NVS namespace `alarm` under `--data`) and rings a due alarm with the
  firmware alarm view on the emulator screen; `Y` or a long `N` stops it, `N`
  snoozes it. The frontlight blinking is logged (`frontlight blinks (alert)`).
  The emulator clock starts set (2026-01-01 12:00 UTC on scripted runs, the
  host clock in interactive runs), so alarms can be added.
- **GPIO/PWM/ADC/I2C/SAO** run the firmware's capability and pin-policy checks
  against virtual hardware: an output pin keeps its level and every level
  change is logged (`GPIO 2 -> 1`), an input reads its pull level, PWM calls
  succeed without an output, the ADC reads 0, the expansion I2C bus has no
  device (scan finds nothing, transfers fail with `HOST_ERR_GENERIC`) and no
  SAO is attached.
- **Clean stubs** (return a defined "unavailable" error, logged once per
  call): Bluetooth, pixel strip, USB CDC.
- **Badge-to-badge messaging via JSON packet files**: every send lands as a
  JSON packet under `<data>/msg/out/` ({"mime", "payload" base64, "peer"});
  inject a packet into a running emulator with `--msg-in <file>` or the
  console's `msg-in` command - including waking an unloaded handler plugin
  headless, exactly like the badge's `activateForMessageType`. There is no
  radio: the outbox directory is the "nearby badge".
- **Fake lockscreen / residency**: pressing `L` (window), the `lock` console
  command, a scripted `L` key token, or backing out of the plugin's last view
  shows a fake lockscreen (no PIN; `Y` unlocks). A plugin with
  `capabilities.background = true` that called
  `lifecycle::set_resident(true)` stays loaded and keeps ticking while
  locked, and its registered lockscreen quick-action is selectable by digit;
  a foreground-only plugin goes through the full unload cycle and unlock
  reloads it from scratch - both residency paths are testable. While the
  fake lockscreen shows, the badge counts as locked for the host API, as on
  the device.
- **Partially emulated**: `autoload` and `prevent_sleep` are not full badge
  boot/power semantics. `--sim-deep-sleep` does exercise unload plus reload for
  the current plugin, so autoload-style resident services can verify reboot
  cleanup. `prevent_sleep` has no power-management effect off-device.
- **Prerequisites** (`wifi_connected`, `time_synced`, `battery_min`,
  `usb_connected`, `not_charging`, `min_free_psram`, `min_free_dram`,
  `unlocked`) run before `plugin_on_enter` exactly like the firmware; the host
  environment satisfies all of them, so use `--fail-prereq` to exercise a
  plugin's failure handling. Any other name stops the start, as on the badge.

## Security notice - dev-only software secure element

The "secure element" is a **software mock**: key material and R-Memory records
live as **plaintext files** under `<data>/se/` so tests can inspect them. TLS
certificate verification in the HTTP client is **disabled**. This is a
development tool; it provides **no security whatsoever** and must never be
treated as a real TROPIC01. It also implements **no irreversible operation**
(pairing-key write and invalidate return `NOT_SUPPORTED`, no monotonic
counters, no OTP) - a CI test (`se_safety`) enforces that.

## Determinism

A single `VirtualClock` drives `esp_timer`, FreeRTOS ticks and
`plugin_on_tick` (every 50 ms, like the firmware's tick task). Scripted runs
(`--keys`/`--seconds`/`--ticks`) advance it deterministically and the RNG is
seeded, so identical runs produce byte-identical frames - the basis of the
snapshot tests. Live-network runs are excluded from that guarantee.

## macOS: running the unsigned binary

The published macOS binary is **unsigned** (no signing or notarization on our
side). Gatekeeper will block the first run; either

```
xattr -d com.apple.quarantine ./cdc-badge-emulator-macos
```

or self-sign it with an ad-hoc signature:

```
codesign --force --sign - ./cdc-badge-emulator-macos
```

Both are one-time steps; afterwards the binary starts normally. Building from
source (`cmake -S emulator -B emulator/build`) avoids the topic entirely.

## Tests

```
python tools/badge.py build canvas_demo      # snapshot test fixtures
python tools/badge.py build mini_messenger
ctest --test-dir emulator/build --output-on-failure
python emulator/tests/run_examples.py        # whole example set, no crashes
```

`badge build` runs cargo inside the plugin directory, so the toolchain of the
nearest `rust-toolchain.toml` and the 32 KiB shadow stack of the nearest
`.cargo/config.toml` apply. The test fixtures under `emulator/tests/fixtures/`
(`bg_probe` for background residency, `alarm_probe` for alarms and
`PLUGIN CMD` replies) are built by their tests on demand.

`emulator/tests/coverage_notes.md` documents how each host-API family is
provided and verified.
