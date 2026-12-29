# Agent guide: cdc-badge-development

Shared instructions for AI coding agents (Claude Code, Codex, opencode) working
in this repository. `CLAUDE.md` points here; this is the single source.

## What this repo is

A trivial-to-start environment for building, flashing and debugging **Rust
WebAssembly plugins** for the CDC Badge. It contains **no firmware**; the
firmware and the plugin SDK are vendored read-only under `vendor/` as git
submodules. `host_api.h` is canonical in the firmware submodule - never fork or
edit it; always verify host API calls against
`vendor/cdc-badge-plugins/sdk/host_api.h`.

## The one command you need: `badge`

Run it with the project venv Python (the VS Code tasks do this). The `Setup`
task / `python scripts/setup.py` provisions everything first.

| Action | Command |
|--------|---------|
| New plugin | `python tools/badge.py new <name>` |
| Build | `python tools/badge.py build <name>` |
| Test (host) | `python tools/badge.py test <name>` |
| Run off-device | `python tools/badge.py emulate <name>` |
| Flash + logs | `python tools/badge.py flash <name> --monitor` |
| Serial log | `python tools/badge.py monitor` |
| Manage | `python tools/badge.py list|start|stop|delete ...` |

`badge emulate` runs a plugin **without hardware** against the real firmware
drawing stack and host API (same WAMR runtime, pixel-identical frames). It builds
the emulator when needed (the first time takes some minutes). Iterate with `--headless --keys 1,2,Y,N --frames out/`
for scripted, deterministic runs or `--snapshot` for regression checks. See
`emulator/README.md` for the full option table and what is (not) emulated.

`<name>` is a plugin in `plugins/` or one of the vendored examples and plugins, so
`python tools/badge.py emulate snake` works too. `flash` and `emulate` always build
first; `--no-build` uses the existing `.wasm`.

The badge asks for its PIN before it takes an upload. Type it when asked, or set
`BADGE_PIN` in the environment. There is **no default PIN**: the owner chose it at
the first start. If it is rejected, ask the owner; never try other PINs, wrong
attempts lock the badge. For an agent that means: ask the user to set
`BADGE_PIN`, never guess one.

The badge starts a new or changed plugin only after the user opened it under Plugins
and confirmed its permissions with `Y`: ask them to do that after every flash, and
test with `emulate` first. `start` works only for a plugin confirmed since its last
upload, on an unlocked badge.

Plugins built here need badge firmware **0.9.5** or newer (host API level 0.9.4).

Flashing and the serial monitor run **on the host** over USB (115200). WebSerial
is not a way around USB - it still needs the badge plugged in, just accessed by a
browser instead of the CLI. So if you are in a sandbox without USB passthrough
(e.g. a container), you cannot flash from there; the human runs the WebSerial
webflasher in `vendor/cdc-badge-plugins/webflasher` in a browser on the physical
machine the badge is plugged into. Do not assume USB inside a container.

## How to work here (apply when generating or reviewing code)

- **Test-Driven Development is standard.** Write a failing host-side test
  (`badge test`), then implement, then keep it green. New plugins start
  test-ready. SDD-generated features include tests by default.
- **Follow `code-quality.md`**: DRY, KISS, single responsibility, clear names, no
  magic numbers, error handling. Read it before writing code.
- **Generated code is for beginners**: comment generously to explain *what* the
  code does, so a learner can follow each step (teaching exception to the usual
  "why over what" rule, documented in `code-quality.md`).
- **Guard against the common AI-agent mistakes** (see `code-quality.md`): verify
  every host API call against the vendored `host_api.h`, build and run tests
  before claiming done, prefer existing patterns, keep changes minimal, do not
  invent APIs/packages.
- **Docs describe the current state only** - no history, rationale, or migration notes.

After an update of the submodules run `python scripts/check_guides.py`: it lists
every function, return type, path and API level in the guides that no longer
matches the SDK.

## Where to look

- Plugin-dev skill: `.claude/skills/cdc-badge-plugin-dev/`. It covers develop/test/flash/debug and the badge-specific pitfalls.
- Knowledge hub: `knowledge/index.md` (links into the vendored SDK, host-API
  reference, manifest schema, serial commands, and firmware specs).
- Spec-driven development: the `specify`/`plan`/`tasks`/`implement` commands are
  committed and active for all three agents - no install needed.

<!-- SPECKIT START -->
For additional context about technologies to be used, project structure,
shell commands, and other important information, read the current plan
<!-- SPECKIT END -->
