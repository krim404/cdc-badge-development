# CDC Badge Development

**The easy way to start building embedded software for the CDC Badge.** Write a
small Rust plugin, build it, flash it onto the badge, watch it run - on macOS,
Linux or Windows. This repository is built for two kinds of newcomer:

- **Classical developers** who want a ready-made toolchain and a simple command line.
- **Vibe-coding / spec-driven (SDD) developers** who want an AI assistant and a
  guided spec → plan → tasks → implement workflow, in Claude Code, Codex or opencode.

It contains **no firmware** - it bundles the tools, an AI assistant skill, and
the official firmware/plugin projects (as `vendor/` submodules) so everything
just works.

> **Heads-up: the platform is pre-1.0 and under active development.** The CDC
> Badge firmware and plugin SDK still change between versions and have bugs - so
> something may break, not run correctly, or behave unexpectedly, and it may well
> be the upstream platform rather than your plugin. The `vendor/` submodules are
> pinned to a known state; update them deliberately, and report genuine platform
> bugs upstream. Plugins built here need a badge firmware with host API level
> 0.9.4 or newer (the level `PLUGIN INFO` reports, not the firmware version).

## ▶ Start here

**New to all this? Follow [`EASY.md`](./EASY.md)** - it walks an absolute
beginner from "nothing installed" to a running plugin, step by step (including
how to install VS Code on each OS).

In short:

1. Install VS Code, git and Python (see `EASY.md` for the exact per-OS command).
2. `git clone --recursive https://github.com/krim404/cdc-badge-development`
3. Open the folder in VS Code and run the **Setup** task (or `python scripts/setup.py`).
4. Build the example: **Build plugin** task, or `python tools/badge.py build starter`.

## Two paths

### Classical (no AI)

Run the **Setup** task first (see [Start here](#-start-here)). Then - on
macOS/Linux type `python3`, on Windows `python`:

```sh
python3 tools/badge.py new   hello        # create a plugin in plugins/hello/
python3 tools/badge.py test  hello        # run host-side tests (write tests first!)
python3 tools/badge.py build hello        # compile to .wasm
python3 tools/badge.py flash hello --start --monitor   # upload, run, watch (Ctrl-C to stop)
```

Your code lives in **`plugins/hello/src/lib.rs`**.

### No badge at hand? Use the emulator

The repo ships an **off-device emulator** that runs your plugin against the
real firmware drawing stack and host API - what you see is pixel-identical to
the e-paper. Build it once, then iterate without hardware:

```sh
cmake -S emulator -B emulator/build && cmake --build emulator/build
python3 tools/badge.py emulate hello          # opens a window; keys 0-9/Y/N + arrows
python3 tools/badge.py emulate hello --headless --keys 1,2,Y --frames out/
```

While it runs, the terminal doubles as the badge's serial console: type `help`
for commands like `paste <text>` (into an open T9 editor), `key`, `event`,
`cmd`, `scan`, `pin` or `screenshot`. See [`emulator/README.md`](./emulator/README.md) for
everything it can (and deliberately cannot) do.

### Vibe / spec-driven (AI)

Open the repo in **Claude Code**, **Codex** or **opencode**. A ready-made skill
(`cdc-badge-plugin-dev`) guides developing, testing, flashing and debugging, and
the spec-driven-development commands (`/speckit-specify`, `/speckit-plan`, …) are
active out of the box - no setup. The AI follows the standards in
[`code-quality.md`](./code-quality.md), writes tests first, and comments code for
learners.

## The badge & its limits

The badge is an **ESP32-S3** with a **2.9" e-paper screen (296×128)**, a **12-key
keypad** (T9 text entry), **BLE + USB**, a **TROPIC01 secure element** (it's a
crypto badge), ~8 MB PSRAM but tight internal RAM, 16 MB flash, and a **2 MB**
storage area shared by all plugins. That shapes what is fun to build: e-paper redraws are slow (~0.1-0.3 s) so avoid animation and redraw only
on change; plugins run as WebAssembly on a small chip so keep the work light; the
network is modest. Good fits: a name tag, counters, dice, a small status view, a
single fetch, **badge-to-badge messages** - things the badge does not already do
(it ships TOTP, a password vault, a clock and vCard exchange). The skill knows
these limits and will tell you if an idea won't fit - see `EASY.md` → "Ideas to try".

## What's inside

| Path | What |
|------|------|
| `scripts/setup.py` | One-command, cross-platform toolchain setup |
| `tools/badge.py` | The `badge` command: new/build/test/emulate/flash/monitor |
| `emulator/` | Off-device emulator: run plugins without a badge ([guide](./emulator/README.md)) |
| `plugins/starter/` | A commented, test-ready example plugin |
| `.claude/skills/`, `.agents/skills/` | The AI plugin-dev skill + Spec Kit commands |
| `knowledge/index.md` | Links into the vendored SDK, host API and firmware docs |
| `vendor/` | The firmware and plugin SDK (git submodules, updatable) |
| `code-quality.md`, `EASY.md` | How to write good code; the beginner walkthrough |

## Share your plugins (personal web flasher)

Happy with your work? Push it to GitHub and you get **your own web flasher** -
a page that installs *your* plugins onto a CDC Badge straight from the browser
(WebSerial), with no toolchain. Share the link with colleagues.

1. One-time: enable GitHub Pages - open your repo's **Settings → Pages**, then
   under **Build and deployment** set **Source** to **GitHub Actions**.
2. Push to `main`. The `deploy-flasher` workflow builds every plugin under
   `plugins/` (**except** the `starter` test plugin), generates a catalog, and
   publishes the flasher to your Pages URL (e.g. `https://<you>.github.io/cdc-badge-development/`).
3. Send that link to a colleague. They open it in Chrome/Edge, connect the badge
   over USB, and click install - same flasher as the official plugin catalog.

## Official resources

- Firmware: <https://github.com/krim404/cdc-badge-os> · docs <https://krim404.github.io/cdc-badge-os/>
- Plugin SDK & examples: <https://github.com/krim404/cdc-badge-plugins>
- Host API reference: <https://krim404.github.io/cdc-badge-os/dev/host-api/> (Doxygen: <https://krim404.github.io/cdc-badge-os/api/host__api_8h.html>)
- Web installer: <https://krim404.github.io/cdc-badge-plugins/>
- Spec Kit (SDD): <https://github.com/github/spec-kit>
- Agents: [Claude Code](https://docs.anthropic.com/en/docs/claude-code) · [Codex](https://developers.openai.com/codex) · [opencode](https://opencode.ai/docs/)

## License

GPL-3.0 (matching the upstream projects).
