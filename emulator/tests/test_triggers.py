#!/usr/bin/env python3
"""Plugin triggers, plugin UART, pin watch and speech output (trigger_probe).

A closed plugin starts by a frame or a pin edge on the unlocked badge; on the
locked badge the event waits behind the firmware's alert until Y unlocks, and
N drops it. The running plugin gets later frames and edges directly.

Usage: test_triggers.py <emulator-binary>
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = Path(__file__).resolve().parent / "fixtures" / "trigger_probe"
# The scan "hi" framed with the first head byte of the manifest.
FRAME = "rx 03 00 02 68 69"
# The alert takes Y only after it was readable for a moment.
READ_ALERT = "wait:1000"


def build_probe() -> Path:
    """Build the fixture with the badge CLI's own build helper."""
    sys.path.insert(0, str(ROOT / "tools"))
    import badge  # noqa: E402  (the repo's CLI, reused as a library)

    return badge.build_wasm(FIXTURE, "trigger_probe")


def run(binary: str, wasm: Path, keys: str, *args: str) -> tuple[str, list[str]]:
    """Run scripted keys. Returns stdout and the lines the plugin logged."""
    with tempfile.TemporaryDirectory() as data:
        proc = subprocess.run(
            [binary, "--wasm", str(wasm), "--meta", str(FIXTURE / "meta.json"),
             "--headless", "--data", data, "--keys", keys, *args],
            capture_output=True, text=True, timeout=120)
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        raise SystemExit(f"emulator exited {proc.returncode}")
    mark = "plg:trigger_probe: trigger_probe: "
    logged = [line.split(mark)[1] for line in proc.stderr.splitlines() if mark in line]
    return proc.stdout, logged


def check(name: str, got: list[str], want: list[str]) -> None:
    assert got == want, f"{name}: expected {want}, got {got}"
    print(f"{name} ok")


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: test_triggers.py <emulator-binary>")
        return 2
    binary = sys.argv[1]
    wasm = build_probe()

    def logged(keys: str) -> list[str]:
        return run(binary, wasm, keys)[1]

    check("open plugin reads the line", logged("scan:hi"), [FRAME])
    check("scan starts the closed plugin", logged("C,scan:hi"), [FRAME])
    check("raw bytes start the closed plugin", logged("C,uart:0400017A"), ["rx 04 00 01 7A"])
    check("unframed bytes start nothing", logged("C,uart:6869"), [])
    check("scan waits for the unlock", logged("L,scan:hi"), [])
    check("Y on the alert starts the plugin", logged(f"L,scan:hi,{READ_ALERT},Y"), [FRAME])
    check("N on the alert drops the scan", logged(f"L,scan:hi,{READ_ALERT},N,U"), [])
    check("open plugin sees both edges", logged("pin:2=0,pin:2=1"),
          ["pin 0 started=false", "pin 1 started=false"])
    check("pin starts the closed plugin", logged("C,pin:2=0,pin:2=z"),
          ["pin 0 started=true", "pin 1 started=false"])
    check("pin waits for the unlock", logged(f"L,pin:2=0,pin:2=z,{READ_ALERT},Y"), ["pin 0 started=true"])

    out, _ = run(binary, wasm, "1", "--speech")
    assert "> Plugin Trigger Probe: probe ready" in out, f"announcement missing: {out!r}"
    assert "waiting" in out, f"list description missing: {out!r}"
    print("speech ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
