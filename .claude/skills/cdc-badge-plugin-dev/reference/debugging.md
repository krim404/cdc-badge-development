# Debugging a plugin (manual playbook)

When something is wrong, work top-down. The badge talks over USB-CDC serial at
**115200 baud** and enumerates as `BadgeV1` (`/dev/cu.usbmodem*` on macOS,
`/dev/ttyACM*` or `/dev/ttyUSB*` on Linux, a `COM*` port on Windows). Your
`log::info/warn/error(TAG, ...)` lines and firmware messages come out there.

> Only **one** program can hold the serial port at a time. Close the monitor /
> serial panel before flashing, and vice versa.

## Open the serial log

**Easiest (cross-platform):**

```sh
python3 tools/badge.py monitor                 # Ctrl-C to stop
python3 tools/badge.py monitor --seconds 10    # bounded read (scripts/agents)
python3 tools/badge.py monitor --until "init"  # stop when a line matches
```

**In VS Code:** the recommended **Serial Monitor** extension
(`ms-vscode.vscode-serial-monitor`, offered on first open) adds a *Serial Monitor*
tab in the bottom panel - pick the badge's port, set baud **115200**, click
**Start Monitoring**.

**By hand, per OS** (when you don't want the CLI):

- **macOS:** `ls /dev/cu.usbmodem*` to find it, then `screen /dev/cu.usbmodem1234 115200`.
  Quit screen with `Ctrl-A` then `K`, then `y`.
- **Linux:** `ls /dev/ttyACM* /dev/ttyUSB*`, then `screen /dev/ttyACM0 115200`
  (or `picocom -b 115200 /dev/ttyACM0`). If you get *permission denied*, add
  yourself to the dialout group once: `sudo usermod -aG dialout $USER`, then log out/in.
- **Windows:** find the COM number in Device Manager (Ports), then connect with
  **PuTTY** (Connection type: Serial, e.g. `COM5`, speed `115200`) or any serial terminal.

## The badge asks for a PIN

The badge asks for its PIN before it takes an upload. Type it when asked, or set
`BADGE_PIN` in the environment. There is **no default PIN**: the owner chose it at
the first start. If it is rejected, ask the owner; never try other PINs, wrong
attempts lock the badge.

## Does it load and start?

```sh
python3 tools/badge.py list            # is your plugin there? (id, version, disabled)
python3 tools/badge.py start <id>      # then watch the log for "[I][<tag>] init" / on_enter
```

Over serial you can also send `PLUGIN INFO <id>` (caps, api level, memory) and
`PLUGIN DEBUG` (toggle extra plugin debug logging). Common **load rejections**
(shown on flash / in the log):

- `ERR unconfirmed` → the plugin is new or changed: open it once under **Plugins** on
  the badge and confirm its permissions with `Y`.
- `ERR start 13` → the badge is locked: unlock it first.
- "plugin needs host API 0.9.4, firmware provides ..." → update the badge to firmware 0.9.5 or newer: the
  build embeds the level of the vendored SDK, so lowering `host_api_level_min` does not help.
- invalid manifest → check `meta.json` against `vendor/cdc-badge-plugins/docs/manifest_schema.md`.
- plugin too large → shrink the wasm / `linear_memory_kb`; "module starts with
  1088 KB linear memory" means the 32 KiB stack setting of `.cargo/config.toml`
  is missing.

## Emulator (no badge)

`python3 tools/badge.py emulate <name>` runs the plugin against the firmware's
own host API bodies (level 0.9.4), WAMR and drawing stack; frames are
pixel-identical to the e-paper. `--headless --keys 1,2,Y,N! --frames out/`
scripts a run, and a PNG per screen lands in `out/` (`N!` = long N, cancels the top modal or view), `--cmd "<args>"`
runs `PLUGIN CMD` and prints the `| ` reply lines and the status line, and the
terminal of an interactive run is a serial-like console (`help`).

- Real: views, canvas, NVS and vFAT (files under `--data`), crypto, HTTP and
  sockets over the host network, the firmware rules for foreground-only UI,
  locked badge, `linear_memory_kb`, network budget and prerequisites.
- Frame sequences (`canvas::frames_*`) play at the firmware pace and end
  with `FRAMES_DONE`; `--frames` captures every frame.
- Alarms ring on screen with the firmware alarm view (Y stops, N snoozes);
  the frontlight blinking is a log line, and so is the feedback toast of a
  secure-element key operation (`Feedback: service=.. op=.. result=..`).
- GPIO/PWM/ADC/I2C/SAO: firmware capability and pin checks over virtual pins
  (output changes are logged, inputs read the level of `pin <gpio> <0|1|z>` or
  their pull level, ADC reads 0, the I2C bus and the SPI bus have no device, no SAO).
- UART and triggers: `scan <text>` and `uart-in <hex>` feed the RX pin, `--scanner`
  connects a simulated GM6x QR scanner; `C` or `close` closes the plugin and `L` or
  `lock` locks the badge, so a frame or a pin edge can start it
  (`--keys "C,scan:hello"`, `--keys "L,scan:hello,wait:1000,Y"`).
- Speech output: `--speech` prints what the badge says about each view.
- `key_access` asks on the emulator screen; the PIN of the emulated badge is `123456`, and there is
  no SSH key.
- Stubbed (`HOST_ERR_NOT_SUPPORTED`, logged): Bluetooth, pixel strip, USB CDC.
  Badge-to-badge messages are JSON files under `<data>/msg/out/`.
- The secure element is a plaintext software mock: never treat it as secure.

## Interpret the error codes

Host calls return `int` (`host_api.h`); the Rust SDK maps them to `Error`:

| Code | Value | Meaning / fix |
|------|-------|---------------|
| `HOST_ERR_GENERIC` | -1 | unspecified |
| `HOST_ERR_INVALID_ARG` | -2 | bad argument / failed pointer-length check |
| `HOST_ERR_NO_CAPABILITY` | -3 | **declare the capability in `meta.json`** |
| `HOST_ERR_NOT_FOUND` | -4 | resource/key missing |
| `HOST_ERR_TIMEOUT` | -5 | operation timed out |
| `HOST_ERR_NO_MEMORY` | -6 | allocation failed (RAM is tight) |
| `HOST_ERR_BUSY` | -7 | resource/pin/port in use (or a pin held by another plugin) |
| `HOST_ERR_NOT_SUPPORTED` | -8 | not available |
| `HOST_ERR_RMEM_FULL` | -9 | secure-memory pool exhausted |
| `HOST_ERR_COOLDOWN` | -10 | a `key_access` request ended without success: wait 10 s |

Don't `unwrap()` host calls - handle the `Result`.

## Rust panics / traps

With the SDK's `panic_handler` feature, a Rust panic logs its message via
`host_log` and then traps the module (the plugin stops). So a panic shows up as a
log line in the monitor, then silence. Find that line; avoid `unwrap`/`expect` on
anything that can fail.

## Bisect when there's no obvious error

Add `log::info(TAG, "...")` lines at the lifecycle boundaries (`init`, `on_enter`,
before/after each host call) and watch how far it gets. Optional exports
(`plugin_on_tick`, etc.) are safe to omit - the firmware ignores a missing export
with a single warning, no crash.

## UI looks wrong but the log is clean

Layout and refresh bugs never appear in the log. **Verify visually on the device**:
text fits 296×128, nothing overlaps or overflows, the screen isn't refreshing
constantly, it's readable. See the e-paper / canvas entries in `pitfalls.md` and
the working layout in `codebook.md`.

## Symptoms → causes

| Symptom | Likely cause / fix |
|---------|--------------------|
| Compiles + tests green, but the display is garbled | e-paper / canvas layout - verify visually (`pitfalls.md`, `codebook.md`) |
| Screen flickers / ghosts | redrawing too often (per-tick) - redraw only on change |
| `python: command not found` | use `python3` on macOS/Linux (`python` on Windows) |
| `cargo`/`rustc` not found, or `cargo --version` prints `rustup ...` | a broken `~/.cargo/bin` proxy - re-run `scripts/setup.py` (it discovers the real toolchain and points the CLI + rust-analyzer at it), then **Reload Window** |
| serial port "busy" / can't open | another program holds it - close the monitor before flashing |
| `HOST_ERR_NO_CAPABILITY` in the log | declare that capability in `meta.json` |
| keypresses do nothing on a canvas | the canvas key callback consumes all keys - handle the back key and `ui::pop()` |
| plugin not in `badge list` after flash | load rejected - check api level / manifest / size |
