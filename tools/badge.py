#!/usr/bin/env python3
"""The `badge` command: one automated entry point for the whole plugin loop.

    python tools/badge.py new   <name>     # create a new, test-ready plugin
    python tools/badge.py build <name>     # compile to an optimised .wasm
    python tools/badge.py test  <name>     # run host-side unit tests (TDD)
    python tools/badge.py emulate <name>   # build + run without a badge
    python tools/badge.py flash <name>     # build + upload to a connected badge
    python tools/badge.py monitor          # stream the badge's serial log
    python tools/badge.py list|start|stop|delete ...

Design notes for the curious student:
  * It is pure Python so it behaves the same on macOS, Linux and Windows.
  * Flashing and the serial monitor talk to the badge over USB-CDC at 115200.
    They reuse the firmware's well-tested `vendor/cdc-badge-os/tools/upload.py`
    instead of re-implementing the upload protocol.
  * Run it with the project virtual environment's Python (the VS Code tasks do
    this for you) so `pyserial` is available.
"""

from __future__ import annotations

import argparse
import getpass
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLUGINS = ROOT / "plugins"
DIST = ROOT / "dist"
STARTER = PLUGINS / "starter"
UPLOAD_PY = ROOT / "vendor" / "cdc-badge-os" / "tools" / "upload.py"
VENDOR_PLUGINS = ROOT / "vendor" / "cdc-badge-plugins"
EMULATOR_DIR = ROOT / "emulator"
WASM_TARGET = "wasm32-unknown-unknown"
WASM_OPT_FLAGS = ["-Oz", "--enable-bulk-memory", "--enable-nontrapping-float-to-int"]
BINARYEN_VERSION = "version_119"
BAUD = 115200
# Plugin ids: the badge derives file names and the NVS namespace from them.
PLUGIN_NAME = re.compile(r"[a-z][a-z0-9_]{0,30}")
FIRMWARE = ROOT / "vendor" / "cdc-badge-os"
# Firmware submodules that the emulator compiles, relative to FIRMWARE.
EMULATOR_SUBMODULES = ("components/Adafruit-GFX", "components/CalEPD",
                       "components/wamr_runtime/wasm-micro-runtime")


def fail(msg: str) -> "NoReturn":  # type: ignore[name-defined]
    """Print a clear error and exit non-zero (so CI and agents notice)."""
    print(f"error: {msg}", file=sys.stderr)
    sys.exit(1)


def run(cmd: list[str], problem: str, **kw) -> None:
    """Show and run a command; end with `problem` when it fails. The command's
    own output says what is wrong, so no Python traceback follows it."""
    print("   $", " ".join(cmd), flush=True)
    if subprocess.run(cmd, **kw).returncode != 0:
        fail(problem)


def find(tool: str, *fallbacks: Path) -> str:
    """Locate an executable on PATH, or at a known fallback path."""
    found = shutil.which(tool)
    if found:
        return found
    for fb in fallbacks:
        if fb.exists():
            return str(fb)
    fail(f"could not find {tool!r}. Run: python scripts/setup.py")


def _is_real_cargo(path: str) -> bool:
    """True only if `path --version` reports cargo itself, not a proxy wrapper.

    Some installs leave a `cargo` on PATH that is really a rustup proxy (e.g.
    Homebrew's `~/.cargo/bin/cargo` execs `rustup "$@"`, so it prints `rustup ...`
    and breaks every cargo call). Such a binary must be ignored.
    """
    try:
        out = subprocess.run([path, "--version"], capture_output=True,
                             text=True, timeout=20)
    except (OSError, subprocess.SubprocessError):
        return False
    return out.returncode == 0 and out.stdout.strip().lower().startswith("cargo")


def cargo(cwd: Path | None = None) -> str:
    """Real cargo binary of the toolchain rustup selects in `cwd` (a
    rust-toolchain.toml there or in a parent pins it)."""
    exe = "cargo.exe" if sys.platform == "win32" else "cargo"
    # Ask rustup first: it returns the real toolchain binary, never a proxy shim.
    if shutil.which("rustup"):
        try:
            out = subprocess.run(["rustup", "which", "cargo"], cwd=cwd,
                                 capture_output=True, text=True, check=True)
            p = out.stdout.strip()
            if p and Path(p).exists() and _is_real_cargo(p):
                return p
        except (OSError, subprocess.SubprocessError):
            pass
    # Otherwise accept a PATH cargo, but only if it verifies as real cargo.
    on_path = shutil.which("cargo")
    if on_path and _is_real_cargo(on_path):
        return on_path
    return find("cargo", Path.home() / ".cargo" / "bin" / exe)


def rust_env(cwd: Path | None = None) -> dict:
    """Environment for invoking cargo: put the toolchain's own bin dir on PATH so
    cargo can find its sibling rustc even when the ~/.cargo/bin shims are not set
    up (e.g. a Homebrew rustup). Works on every OS, no hardcoded paths."""
    env = os.environ.copy()
    cargo_dir = Path(cargo(cwd)).parent
    env["PATH"] = str(cargo_dir) + os.pathsep + env.get("PATH", "")
    if sys.platform == "darwin":
        # Same lookup the rustup proxy sets up: rust-lld and rust-objcopy load
        # @rpath/libLLVM.dylib from the toolchain's top-level lib/.
        fallback = env.get("DYLD_FALLBACK_LIBRARY_PATH") or os.pathsep.join(
            [str(Path.home() / "lib"), "/usr/local/lib", "/usr/lib"])
        env["DYLD_FALLBACK_LIBRARY_PATH"] = (
            str(cargo_dir.parent / "lib") + os.pathsep + fallback)
    return env


def wasm_opt() -> str:
    exe = "wasm-opt.exe" if sys.platform == "win32" else "wasm-opt"
    local = ROOT / ".tools" / f"binaryen-{BINARYEN_VERSION}" / "bin" / exe
    return find("wasm-opt", local)


def upload(args: list[str], pin: str | None, port: str | None) -> None:
    """Invoke the firmware's upload.py with the current Python (has pyserial)."""
    if not UPLOAD_PY.exists():
        fail("vendor submodules missing. Run: python scripts/setup.py")
    cmd = [sys.executable, str(UPLOAD_PY), *args]
    if port:
        cmd += ["--port", port]
    # The PIN goes through the environment: arguments show up in process lists.
    env = {**os.environ, "BADGE_PIN": pin} if pin else None
    run(cmd, "the badge tool reported an error, see the lines above", env=env)


# --------------------------------------------------------------------------- #
# Commands                                                                    #
# --------------------------------------------------------------------------- #
def cmd_new(a: argparse.Namespace) -> None:
    """Copy the test-ready starter so every new plugin ships with a test."""
    if not PLUGIN_NAME.fullmatch(a.name):
        fail(f"{a.name!r} is no valid plugin name: use lower-case letters, digits "
             "and _, start with a letter, at most 31 characters")
    dst = PLUGINS / a.name
    if dst.exists():
        fail(f"plugins/{a.name} already exists")
    if not STARTER.exists():
        fail("plugins/starter is missing (did the checkout complete?)")
    # Copy the starter WITHOUT build artefacts, so the new plugin starts clean.
    shutil.copytree(STARTER, dst,
                    ignore=shutil.ignore_patterns("target", "Cargo.lock", "*.wasm"))
    # Rename the crate - targeted, not a blind replace that could hit substrings.
    cargo_toml = dst / "Cargo.toml"
    cargo_toml.write_text(cargo_toml.read_text().replace('name = "starter"', f'name = "{a.name}"'))
    lib_rs = dst / "src" / "lib.rs"
    if lib_rs.exists():
        lib_rs.write_text(lib_rs.read_text().replace('"starter"', f'"{a.name}"'))
    # Update the manifest id and display name as structured JSON (keeps "Starter"
    # from leaking into the on-device name).
    meta_path = dst / "meta.json"
    meta = json.loads(meta_path.read_text())
    meta["id"] = a.name
    names = meta.get("i18n", {}).get("meta", {}).get("name")
    if isinstance(names, dict):
        for lang in names:
            names[lang] = a.name
    meta_path.write_text(json.dumps(meta, indent=2) + "\n")
    print(f"created plugins/{a.name}")
    print(f"  - code:     plugins/{a.name}/src/lib.rs")
    print(f"  - manifest: plugins/{a.name}/meta.json  (set the name, description, author, icon and capabilities)")
    print(f"  then build it with: badge build {a.name}")


def build_wasm(plugin_dir: Path, name: str) -> Path:
    """Compile a plugin directory to wasm, size-optimise it, return the artifact."""
    cargo_toml = plugin_dir / "Cargo.toml"
    if not cargo_toml.exists():
        fail(f"no Cargo.toml in {plugin_dir}")
    build = [cargo(plugin_dir), "build", "--release", "--target", WASM_TARGET,
             "--manifest-path", str(cargo_toml)]
    # Run inside the plugin directory: cargo reads the .cargo/config.toml there
    # or in a parent (the shadow stack size that keeps the initial linear
    # memory within the manifest's linear_memory_kb).
    run(build, f"{name} did not compile, see the lines above",
        env=rust_env(plugin_dir), cwd=plugin_dir)
    # A standalone plugin (no cargo workspace) puts its build output under its
    # own directory, next to its Cargo.toml - not the repo root. Vendored
    # examples share one workspace target dir at the vendor repo root.
    candidates = [
        plugin_dir / "target" / WASM_TARGET / "release" / f"{name}.wasm",
        plugin_dir / "target" / WASM_TARGET / "release" / f"{name.replace('-', '_')}.wasm",
        VENDOR_PLUGINS / "target" / WASM_TARGET / "release" / f"{name}.wasm",
    ]
    raw = next((c for c in candidates if c.exists()), None)
    if raw is None:
        fail(f"expected one of {[str(c) for c in candidates]} but none was produced")
    DIST.mkdir(exist_ok=True)
    out = DIST / f"{name}.wasm"
    opt = [wasm_opt(), *WASM_OPT_FLAGS, str(raw), "-o", str(out)]
    run(opt, "wasm-opt failed, see the lines above")
    print(f"built {out}")
    return out


def cmd_build(a: argparse.Namespace) -> Path:
    """Compile to wasm and size-optimise with wasm-opt; return the artifact.

    Accepts the same references as `emulate`: a plugin in plugins/ or one of
    the vendored example/plugin sets (e.g. `badge build canvas_demo`).
    """
    src_dir, _, _ = resolve_plugin(a.name)
    if src_dir is None:
        fail(f"{a.name} is a .wasm path - nothing to build")
    return build_wasm(src_dir, src_dir.name)


def cmd_test(a: argparse.Namespace) -> None:
    """Run the plugin's host-side unit tests (the TDD loop)."""
    src_dir, _, _ = resolve_plugin(a.name)
    if src_dir is None:
        fail(f"{a.name} is a .wasm path - nothing to test")
    run([cargo(src_dir), "test", "--manifest-path", str(src_dir / "Cargo.toml")],
        f"the tests of {src_dir.name} failed, see the lines above",
        env=rust_env(src_dir), cwd=src_dir)


def cmd_flash(a: argparse.Namespace) -> None:
    """Build, upload to the badge, optionally start and watch logs."""
    src_dir, wasm, meta = resolve_plugin(a.name)
    if src_dir is not None and (not a.no_build or not wasm.exists()):
        build_wasm(src_dir, src_dir.name)
    plugin_id = json.loads(meta.read_text(encoding="utf-8"))["id"]
    pin = a.pin or os.environ.get("BADGE_PIN")
    if a.start and not pin and sys.stdin.isatty():
        # Upload and start are two sessions: ask once for both.
        pin = getpass.getpass("Badge PIN (empty: no AUTH): ")
    args = ["--wasm", str(wasm), "--meta", str(meta)]
    lang = meta.with_name(f"{plugin_id}.lang.json")
    if lang.exists():
        args += ["--lang", str(lang)]
    upload(args, pin, a.port)
    if a.start:
        # --start is a separate upload.py invocation (its own argument group).
        upload(["--start", plugin_id], pin, a.port)
    # One clear completion line BEFORE the (blocking) monitor, so the job is
    # obviously finished even if the monitor is interrupted.
    done = "flashed and started" if a.start else "flashed"
    print(f"Plugin '{plugin_id}' {done}. Run 'badge monitor' to see its log.")
    if a.monitor:
        _monitor(a.port, seconds=None, until=None)


def _monitor(port: str | None, seconds: int | None, until: str | None) -> None:
    """Stream decoded serial lines until interrupted / timed out / matched."""
    try:
        import serial  # pyserial, installed in .venv by setup.py
        from serial.tools import list_ports
    except ImportError:
        fail("pyserial missing. Run: python scripts/setup.py "
             "(and use the .venv Python to run this command)")
    if not port:
        candidates = [p.device for p in list_ports.comports()
                      if "usbmodem" in p.device or "ACM" in p.device
                      or "USB" in p.device or p.device.upper().startswith("COM")]
        if not candidates:
            fail("no serial port found - is the badge connected? Pass --port to override.")
        port = candidates[0]
    print(f"monitoring {port} at {BAUD} baud (Ctrl-C to stop)")
    try:
        with serial.Serial(port, BAUD, timeout=1) as ser:
            import time
            # Let the line settle and drop any partial bytes already buffered, so
            # the first lines aren't garbled when attaching mid-transmission.
            time.sleep(0.2)
            ser.reset_input_buffer()
            start = time.monotonic()
            while True:
                line = ser.readline().decode(errors="replace").rstrip()
                if line:
                    print(line)
                if until and until in line:
                    return
                if seconds and (time.monotonic() - start) > seconds:
                    return
    except KeyboardInterrupt:
        print("\nstopped")
    except serial.SerialException as exc:
        fail(f"serial port busy or unavailable: {exc}. "
             "Close any other monitor (only one program can hold the port).")


def cmd_monitor(a: argparse.Namespace) -> None:
    _monitor(a.port, a.seconds, a.until)


# --------------------------------------------------------------------------- #
# Emulator                                                                    #
# --------------------------------------------------------------------------- #
def resolve_plugin(ref: str) -> tuple[Path | None, Path, Path]:
    """Resolve a plugin reference to (source_dir, wasm_path, meta_path).

    Accepts a plugin name (searched in plugins/, then the vendored example and
    plugin sets) or a direct path to a .wasm (meta.json expected next to it).
    source_dir is None for a direct .wasm reference.
    """
    as_path = Path(ref)
    if ref.endswith(".wasm"):
        if not as_path.exists():
            fail(f"{ref} does not exist")
        meta = as_path.with_name("meta.json")
        if not meta.exists():
            fail(f"no meta.json next to {ref}")
        return None, as_path, meta
    search = [PLUGINS / ref,
              VENDOR_PLUGINS / "examples" / ref,
              VENDOR_PLUGINS / "plugins" / ref]
    for cand in search:
        if (cand / "meta.json").exists():
            return cand, DIST / f"{ref}.wasm", cand / "meta.json"
    fail(f"no plugin {ref!r} found in plugins/ or vendor/cdc-badge-plugins "
         f"(searched: {', '.join(str(s) for s in search)})")


def build_emulator() -> None:
    """Fetch the firmware sources the emulator needs, then build it.

    CMake rebuilds only what changed, so an emulator of an older firmware does
    not stay in use after a submodule update.
    """
    cmake = shutil.which("cmake")
    if not cmake:
        fail("cmake not found. Run: python scripts/setup.py (it says what to install)")
    missing = [m for m in EMULATOR_SUBMODULES
               if not any((FIRMWARE / m).glob("*"))]
    if missing:
        print("fetching the firmware sources for the emulator (first run only)")
        run(["git", "-C", str(FIRMWARE), "submodule", "update", "--init", *missing],
            "could not fetch them, see the lines above")
    build = EMULATOR_DIR / "build"
    steps = [[cmake, "--build", str(build), "--parallel"]]
    if not (build / "CMakeCache.txt").exists():
        configure = [cmake, "-S", str(EMULATOR_DIR), "-B", str(build)]
        if sys.platform == "win32":
            # The firmware is GCC code, Visual C++ (the CMake default) refuses it.
            configure += ["-G", "Ninja", "-DCMAKE_C_COMPILER=gcc", "-DCMAKE_CXX_COMPILER=g++"]
        steps.insert(0, configure)
        print("building the emulator, the first time takes some minutes")
    for step in steps:
        result = subprocess.run(step, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, text=True, errors="replace")
        if result.returncode != 0:
            print(result.stdout, file=sys.stderr)
            fail("the emulator did not build, see the lines above and emulator/README.md")


def emulator_binary() -> Path:
    """The emulator binary: $CDC_EMULATOR if set, else the up-to-date CMake
    build (single- and multi-config layouts)."""
    override = os.environ.get("CDC_EMULATOR")
    if override:
        p = Path(override)
        if p.exists():
            return p
        fail(f"$CDC_EMULATOR points to {override}, which does not exist")
    build_emulator()
    exe = "cdc-badge-emulator" + (".exe" if sys.platform == "win32" else "")
    build = EMULATOR_DIR / "build"
    for cand in (build / exe, build / "Release" / exe, build / "Debug" / exe):
        if cand.exists():
            return cand
    fail(f"the emulator build left no {exe} in {build}")


def cmd_emulate(a: argparse.Namespace) -> None:
    """Build (unless --no-build) and run a plugin in the off-device emulator."""
    src_dir, wasm, meta = resolve_plugin(a.plugin)
    if src_dir is not None and (not a.no_build or not wasm.exists()):
        build_wasm(src_dir, src_dir.name)
    if not wasm.exists():
        fail(f"{wasm} does not exist (build failed or --no-build without artifact)")
    cmd = [str(emulator_binary()), "--wasm", str(wasm), "--meta", str(meta)]
    if a.headless:
        cmd.append("--headless")
    if a.keys:
        cmd += ["--keys", a.keys]
    if a.fail_prereq:
        cmd += ["--fail-prereq", a.fail_prereq]
    if a.cmd:
        cmd += ["--cmd", a.cmd]
    if a.msg_in:
        cmd += ["--msg-in", a.msg_in]
    if a.frames:
        cmd += ["--frames", a.frames]
    if a.snapshot:
        cmd += ["--snapshot", a.snapshot]
    if a.data:
        cmd += ["--data", a.data]
    if a.offline:
        cmd.append("--offline")
    if a.scanner:
        cmd.append("--scanner")
    if a.speech:
        cmd.append("--speech")
    if a.seconds is not None:
        cmd += ["--seconds", str(a.seconds)]
    if a.ticks is not None:
        cmd += ["--ticks", str(a.ticks)]
    print("   $", " ".join(cmd))
    sys.exit(subprocess.run(cmd).returncode)


def cmd_info(a: argparse.Namespace) -> None:
    upload(["--info", a.name], a.pin, a.port)


def cmd_list(a: argparse.Namespace) -> None:
    upload(["--list"], a.pin, a.port)


def cmd_start(a: argparse.Namespace) -> None:
    upload(["--start", a.name], a.pin, a.port)
    print(f"-> start requested for '{a.name}' (see the badge reply above). "
          f"Run 'badge monitor' to watch its log.")


def cmd_stop(a: argparse.Namespace) -> None:
    upload(["--stop"], a.pin, a.port)


def cmd_delete(a: argparse.Namespace) -> None:
    upload(["--delete", a.name], a.pin, a.port)


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="badge", description="CDC Badge plugin toolbelt")
    sub = p.add_subparsers(dest="cmd", required=True)

    def with_serial(sp: argparse.ArgumentParser) -> None:
        sp.add_argument("--port", help="serial port (auto-detected if omitted)")
        sp.add_argument("--pin", help="badge PIN; better set $BADGE_PIN or type it when asked")

    sp = sub.add_parser("new", help="create a new test-ready plugin")
    sp.add_argument("name")
    sp.set_defaults(func=cmd_new)

    sp = sub.add_parser("build", help="compile a plugin to an optimised .wasm")
    sp.add_argument("name")
    sp.set_defaults(func=cmd_build)

    sp = sub.add_parser("test", help="run a plugin's host-side unit tests")
    sp.add_argument("name")
    sp.set_defaults(func=cmd_test)

    sp = sub.add_parser("flash", help="build + upload a plugin to the badge")
    sp.add_argument("name", help="plugin name (plugins/, vendored examples) or a .wasm path")
    sp.add_argument("--start", action="store_true", help="start the plugin after upload")
    sp.add_argument("--monitor", action="store_true", help="stream logs after flashing")
    sp.add_argument("--no-build", action="store_true", help="upload the existing .wasm")
    with_serial(sp)
    sp.set_defaults(func=cmd_flash)

    sp = sub.add_parser("monitor", help="stream the badge serial log")
    sp.add_argument("--seconds", type=int, help="stop after N seconds (for scripts/agents)")
    sp.add_argument("--until", help="stop when a line contains this text")
    sp.add_argument("--port", help="serial port (auto-detected if omitted)")
    # Accepted and ignored: monitor never authenticates, but the docs/agents may
    # pass --pin alongside other commands, so don't crash on it.
    sp.add_argument("--pin", help=argparse.SUPPRESS)
    sp.set_defaults(func=cmd_monitor)

    sp = sub.add_parser("emulate", help="run a plugin in the off-device emulator")
    sp.add_argument("plugin", help="plugin name (plugins/, vendored examples) or a .wasm path")
    sp.add_argument("--no-build", action="store_true", help="use the existing .wasm")
    sp.add_argument("--headless", action="store_true", help="no window; PNG/hash output only")
    sp.add_argument("--keys", help="scripted keypad sequence, e.g. 1,2,Y,N "
                                   "(5! = long press, @name = EventBus event, "
                                   "C = close the plugin, scan:<text>, uart:<hex>, "
                                   "pin:<gpio>=<0|1|z>, wait:<ms>)")
    sp.add_argument("--fail-prereq", help="force a declared prerequisite to fail "
                                          "(tests the plugin's error path)")
    sp.add_argument("--cmd", help="plugin command channel payload (inline or @file)")
    sp.add_argument("--msg-in", help="inject an incoming message packet (JSON file)")
    sp.add_argument("--frames", help="directory for per-frame PNGs")
    sp.add_argument("--snapshot", help="compare frames against references in this directory")
    sp.add_argument("--data", help="base dir for NVS / vFAT sandbox / SE store")
    sp.add_argument("--offline", action="store_true", help="network calls fail; WiFi stays on")
    sp.add_argument("--scanner", action="store_true",
                    help="connect a simulated GM6x QR scanner to the plugin UART")
    sp.add_argument("--speech", action="store_true", help="print the speech output")
    sp.add_argument("--seconds", type=int, help="advance the virtual clock by N seconds")
    sp.add_argument("--ticks", type=int, help="advance the virtual clock by N 50 ms ticks")
    sp.set_defaults(func=cmd_emulate)

    for verb, fn in (("info", cmd_info), ("list", cmd_list), ("start", cmd_start),
                     ("stop", cmd_stop), ("delete", cmd_delete)):
        sp = sub.add_parser(verb)
        if verb in ("info", "start", "delete"):
            sp.add_argument("name")
        with_serial(sp)
        sp.set_defaults(func=fn)
    return p


def reexec_in_venv() -> None:
    """Re-run under the project's .venv Python so pyserial (flash/monitor) is
    available no matter which Python invoked us."""
    venv_dir = ROOT / ".venv"
    py = venv_dir / ("Scripts" if sys.platform == "win32" else "bin") \
        / ("python.exe" if sys.platform == "win32" else "python")
    try:
        in_venv = Path(sys.prefix).resolve() == venv_dir.resolve()
    except OSError:
        in_venv = False
    if py.exists() and not in_venv:
        os.execv(str(py), [str(py), *sys.argv])


def main() -> None:
    reexec_in_venv()
    args = build_parser().parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
