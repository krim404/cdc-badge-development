# EASY: from a blank computer to a running plugin

No prior experience needed. Follow the steps for your operating system. Lines
starting with `$` are commands you type into a terminal.

> **One note up front:** on **macOS/Linux** type `python3` in the commands below;
> on **Windows** type `python`. (Even simpler: use the VS Code **Tasks**, which
> work the same on every OS.)

## 1. Install the prerequisites

You need three things: **VS Code** (the editor), **git** (to download the code)
and **Python** (runs the setup). On Windows you also install **Rust**; on
macOS/Linux the setup installs Rust for you.

### macOS (using Homebrew)

If you don't have Homebrew, install it from <https://brew.sh>, then:

```sh
$ brew install --cask visual-studio-code
$ brew install git python
```

### Linux (Debian/Ubuntu)

```sh
$ sudo apt update
$ sudo apt install -y git python3 python3-venv curl
$ sudo snap install code --classic      # or get VS Code from https://code.visualstudio.com
```

### Windows (using winget, built into Windows 10/11)

Open **PowerShell** or **Terminal** and run (you only run these install lines;
nothing else here uses PowerShell):

```powershell
> winget install Microsoft.VisualStudio.Code Git.Git Python.Python.3.12 Rustlang.Rustup
```

Close and reopen the terminal afterwards so the new tools are on your PATH.

## 2. Get this project

```sh
$ git clone --recursive https://github.com/krim404/cdc-badge-development
```

`--recursive` also downloads the bundled firmware and SDK. (If you forget it, run
`git submodule update --init --recursive` inside the folder.)

## 3. Open it in VS Code and set up the toolchain

- Open the `cdc-badge-development` folder in VS Code. When it offers the
  recommended extensions, click **Install**.
- Run the setup once: press `Ctrl/Cmd+Shift+P` → **Tasks: Run Task** → **Setup**.
  (Or in a terminal: `python3 scripts/setup.py`.)

This installs the Rust WebAssembly toolchain, `wasm-opt`, and a local Python
environment. It can take a few minutes the first time. It also writes a
`.vscode/settings.json` that points VS Code's Rust support (rust-analyzer)
straight at the toolchain it just set up.

**If the Rust features (rust-analyzer) still show errors** like "cannot find
cargo/rustc" or "failed to load workspace", reload the editor: press
`Ctrl/Cmd+Shift+P` → **Developer: Reload Window**. If it persists, run **Setup**
again (it re-detects the toolchain) and reload once more.

## 4. Build the example

- Run Task → **Build plugin** (keep the default name `starter`), or:

```sh
$ python3 tools/badge.py build starter
```

You should see it produce `dist/starter.wasm`. 🎉 You just built embedded software:
a small counter.

## 4b. See it run - no badge needed (the emulator)

You do not need the physical badge to watch your plugin work: the repo ships an
**emulator** that runs the plugin against the real firmware screen code, so the
window shows exactly what the e-paper would show.

It needs a C++ compiler and CMake (on Linux also `libsdl2-dev` for the window);
the Setup task tells you what is missing and how to install it. Then run Task →
**Run in emulator**, or:

```sh
$ python3 tools/badge.py emulate starter
```

The first run builds the emulator and takes some minutes, later runs start at once.
Try the plugins of the badge too, for example `emulate snake` or `emulate sci_calc`.

A window opens with the badge screen. Your keyboard is the keypad: **0-9**, the
**arrow keys** (up=2, left=4, right=6, down=8), **Y/Enter** = OK, **N/Esc** =
back; hold a key for a long press.

The terminal you started it from is a **command console** at the same time
(like the badge's serial port). Type `help` there - useful commands:

| Command | What it does |
|---------|--------------|
| `paste <text>` | types text into an open T9 editor (no multi-tap pain) |
| `key 5` / `keys 1,2,Y` | press keys from the console |
| `cmd <text>` | send a command to the plugin (`plugin_on_cmd`) and show its reply lines (`\| ...`) and `OK` / `ERR ...`, like the badge's `PLUGIN CMD` |
| `event battery_low` | fire a system event the plugin can react to |
| `scan hello` | act as a QR scanner on the badge's UART that reads this text |
| `pin 2 0` | pull GPIO 2 low, like a pressed button (`pin 2 z` lets go) |
| `speech on` | print what the badge's speech output says about each screen |
| `screenshot shot.png` | save the current screen as an image |
| `quit` | leave |

For scripts and tests there is a headless mode that writes screen images
instead of opening a window:

```sh
$ python3 tools/badge.py emulate starter --headless --keys 1,2,Y --frames out/
```

Alarms a plugin sets ring on the emulator screen (stop with Y). Bluetooth,
LED strips and USB serial are not emulated; GPIO pins are virtual, so their
writes show up as log lines and the `pin` command drives their inputs. The full
option list (snapshot testing, fake network offline mode, forcing prerequisite
failures) and what is emulated is in [`emulator/README.md`](./emulator/README.md).

## 5. Make your own plugin

### The classical way

```sh
$ python3 tools/badge.py new hello       # creates plugins/hello (with a test)
$ python3 tools/badge.py test hello      # run its tests - write tests first!
$ python3 tools/badge.py build hello     # compile
```

**Where you write code:** your plugin lives in **`plugins/hello/`** (named after
whatever you passed to `new`). Open **`plugins/hello/src/lib.rs`** in VS Code -
that is the file you edit. The pure logic at the top is what the tests cover; the
`#[cfg(target_arch = "wasm32")]` block is the on-badge behaviour. `meta.json` next
to it declares the plugin's name, its texts in English and German, and its
capabilities. The name may hold lower-case letters, digits and `_`.

Your badge needs **firmware 0.9.5 or newer**. Update an older one in Chrome or Edge
with the [firmware web flasher](https://krim404.github.io/cdc-badge-os/flasher/); it
warns that the update empties the storage for plugins and files. Then plug the badge
into USB and run:

```sh
$ python3 tools/badge.py flash hello --monitor
```

It builds, asks for the PIN of your badge, uploads the plugin and streams its log
(`--monitor` keeps running until you press Ctrl-C). Now unlock the badge, open your
plugin under **Plugins** and press **Y** on the page with its permissions. The badge
shows that page again after every change of the plugin.

### The AI way (vibe / spec-driven)

Open the project in **Claude Code**, **Codex** or **opencode** and just ask, for
example:

> Create a new plugin called `hello` that shows a "Hi!" toast when opened. Write
> a test first, build it, then flash it to my badge and show me the log.

The built-in `cdc-badge-plugin-dev` skill guides the assistant through the exact
commands above, writes a test first, comments the code for you, and reads the
serial log to confirm it works.

It should load automatically when you talk about plugins, but a loose "vibe"
prompt sometimes slips past it - if the assistant seems to be guessing at the API,
just tell it: *"use the cdc-badge-plugin-dev skill"*. And although the skill is
written for the assistant, its reference pages under
`.claude/skills/cdc-badge-plugin-dev/reference/` double as a concise human guide to
the host API, the UI views and the badge's pitfalls - worth a read even if you
build everything by hand.

#### Spec-driven development (the full SDD loop)

For a bigger feature, drive it as a spec instead of one prompt. In **Claude
Code**, type these slash commands in order (each builds on the last):

```text
/speckit-constitution      (optional) set the project's ground rules
/speckit-specify   Build a stopwatch plugin with start/stop/reset on the keypad
/speckit-clarify           answer a few questions to sharpen the spec
/speckit-plan              produce the technical plan
/speckit-tasks             break the plan into an ordered task list
/speckit-analyze           (optional) cross-check spec ↔ plan ↔ tasks
/speckit-implement         build it, with tests, task by task
```

What each does, in plain terms:

- `/speckit-specify <your idea>` - turns your description into a written spec.
- `/speckit-clarify` - asks you a few targeted questions and records the answers.
- `/speckit-plan` - decides the technical approach and structure.
- `/speckit-tasks` - produces a checklist of small, ordered steps.
- `/speckit-implement` - writes the code and tests to satisfy the tasks.

You type these literally, starting with `/`. In **Codex** and **opencode** the
same commands are available (they are committed in the repo); invoke them the way
your tool runs commands. Tests are included by default, and the code follows
`code-quality.md`.

## 6. Share it with friends (your own web flasher)

When you're happy with a plugin, let others install it from the browser - no
toolchain needed:

1. One-time: turn on GitHub Pages - open your repo's **Settings → Pages**, then
   under **Build and deployment** set **Source** to **GitHub Actions**.
2. Push your work to `main` (`git add -A && git commit -m "my plugin" && git push`).
3. GitHub builds a personal web flasher and publishes it. Find the link in the
   **Actions → deploy-flasher** run (or under Settings → Pages), e.g.
   `https://<your-username>.github.io/cdc-badge-development/`.
4. Send that link to a friend. They open it in Chrome/Edge, plug in their badge,
   and click install.

Your plugins are offered automatically; the `starter` test plugin is left out.

## What the badge is (and what fits)

The badge is an **ESP32-S3** with a small **2.9" e-paper screen (296×128)**, a
**12-key keypad** (with **T9 text entry** - there is a built-in T9 input view for
typing), **BLE + USB**, a **TROPIC01 secure element** (it is a crypto badge -
secrets and keys can live on-chip, not in plain flash), ~8 MB PSRAM (but tight
internal RAM), and a **6 MB** storage area shared by all plugins. That
shapes what is fun to build:

- An e-paper redraw takes 0.1 to 0.3 s and can ghost: redraw when a value changes,
  not all the time. For movement let the firmware do it (tweens, sprites, a
  marquee, at most 5 steps a second); the skill's `graphics.md` shows how.
- Plugins run as WebAssembly on a small chip - **keep the work light**.
- The network is modest - a small fetch now and then is fine, big downloads are not.

## Ideas to try

Small things that fit the hardware well **and that the badge does not already do**
(it already has TOTP, a password vault, a lock-screen clock and vCard contact
exchange built in - so build something new):

- **Conference badge face** - your team logo, a QR code to your page and a line that
  changes with the time of day. (`plugins/name_badge` has animated text effects,
  look there for ideas.)
- **Scorekeeper** - the starter counts one number; make it two teams with names.
- **Dice, coin flip or random picker** - press a key, let a sprite roll, show the result.
- **Magic 8-ball / decision maker** - ask, press a key, reveal a random answer.
- **Pocket flashcards / quiz** - flip question→answer with a key; ship a fixed set
  or type your own on the T9 keypad. Handy for studying.
- **Tip splitter or unit converter** - type numbers on the T9 keypad, show the result.
- **Pomodoro / countdown timer** - redraw once a minute, never every tick.
- **Badge-to-badge sticker or score swap** - send a custom payload (a high score,
  a short note typed on T9, a tiny drawn icon) to a nearby badge over BLE with the
  message-transfer API (`host_msg_*` / cdc_msg): the two badges confirm a matching
  number, then the payload arrives. (Ask the AI: *"make a plugin that sends a short
  text to another badge."*)
- **Board or puzzle game** - Snake is there already; try 2048, Sokoban or tic-tac-toe
  between two badges.
- **QR card** - show a WiFi login, a link or a ticket as a QR code (`qr` module).
- **Door bell or scanner** - a button or a QR scanner on the Grove port opens your
  plugin by itself (plugin triggers, `hardware.md`).
- **Quote / weather of the day** - one WiFi fetch, show the text, redraw once.

Not a good fit: fast action games, video or anything that needs more than 5 redraws
a second - the e-paper cannot keep up.

## Official docs (online)

The firmware ships full docs, published on GitHub Pages:

- **Developer & user docs (website):** <https://krim404.github.io/cdc-badge-os/>
- **Host API reference (Doxygen):** <https://krim404.github.io/cdc-badge-os/api/>

The same content is in the repo under `vendor/cdc-badge-os/website/` and in the
canonical header `vendor/cdc-badge-plugins/sdk/host_api.h` - use those if you ever
work offline.

## Stuck?

- **A plugin is stuck / traps the screen**: press **Y and N together** to force-quit
  the running app and return to the lockscreen.
- **`python: command not found`**: on macOS/Linux use `python3` (Windows: `python`).
- **Rust errors in VS Code** ("cannot find cargo/rustc", "failed to load workspace"):
  run **Setup**, then **Developer: Reload Window** (see step 3). Setup wires
  rust-analyzer to the toolchain via `.vscode/settings.json`.
- **Serial port "busy"**: close any open monitor - only one program can hold the port.
- **Badge asks for a PIN**: it is the PIN you chose at the first start of the badge;
  there is no default PIN. Type it when `flash` asks, or set the environment variable
  `BADGE_PIN`. The `monitor` command needs no PIN. If the PIN is rejected, ask the
  badge's owner - never try other PINs, wrong attempts lock the badge.
- **"plugin needs host API 0.9.4"**: the badge runs an older firmware. Update it to
  0.9.5 or newer, see step 5.
- **`flash --monitor` never returns**: that is expected - it streams the log until
  Ctrl-C. For a bounded read (scripts/agents) use `monitor --seconds N` or
  `monitor --until "<text>"`.
- See `code-quality.md` for how to write clean code and what mistakes to avoid.
