#!/usr/bin/env python3
"""Alarm and PLUGIN CMD tests (alarm_probe fixture).

PLUGIN CMD: a command reaches plugin_on_cmd; the console prints each reply
line framed with "| " and then the status line, like the badge's serial
`PLUGIN CMD`.

Alarm: the alarm the plugin sets rings with the firmware alarm view over the
plugin, and Y stops it, which brings back the plugin's own frame.

Usage: test_alarm_cmd.py <emulator-binary>
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FIXTURE = Path(__file__).resolve().parent / "fixtures" / "alarm_probe"
# Scripted steps advance the clock by 50 ms each: wait past the ring time
# (2 s after start) with neutral events, then press Y.
WAIT_STEPS = 50


def build_alarm_probe() -> Path:
    """Build the fixture with the badge CLI's own build helper."""
    sys.path.insert(0, str(ROOT / "tools"))
    import badge  # noqa: E402  (the repo's CLI, reused as a library)

    return badge.build_wasm(FIXTURE, "alarm_probe")


def run(binary: str, wasm: Path, work: Path, *args: str) -> tuple[str, str, list[str]]:
    frames_dir = work / "frames"
    proc = subprocess.run(
        [binary, "--wasm", str(wasm), "--meta", str(FIXTURE / "meta.json"),
         "--headless", "--frames", str(frames_dir), "--data", str(work / "data"),
         *args],
        capture_output=True, text=True, timeout=120)
    if proc.returncode != 0:
        sys.stderr.write(proc.stderr)
        raise SystemExit(f"emulator exited {proc.returncode}")
    manifest = frames_dir / "frames.txt"
    hashes = [line.split()[1] for line in manifest.read_text().splitlines()]
    return proc.stdout, proc.stderr, hashes


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: test_alarm_cmd.py <emulator-binary>")
        return 2
    binary = sys.argv[1]
    wasm = build_alarm_probe()

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)

        out, err, hashes = run(binary, wasm, work / "cmd", "--cmd", "count",
                               "--seconds", "3")
        assert out.splitlines() == ["| alarms=1", "OK"], f"reply: {out!r}"
        assert "Alarm 1 rings" in err, "alarm did not ring"
        assert len(hashes) == 2 and hashes[1] != hashes[0], \
            f"alarm view missing: {hashes}"
        print("cmd ok: framed reply and status line; alarm rang on screen")

        keys = ",".join(["@display_refresh:0"] * WAIT_STEPS + ["Y"])
        _, _, hashes = run(binary, wasm, work / "stop", "--keys", keys)
        assert len(hashes) == 3 and hashes[2] == hashes[0] != hashes[1], \
            f"Y did not stop the alarm: {hashes}"
        print("alarm ok: Y stopped the ringing alarm")

    return 0


if __name__ == "__main__":
    sys.exit(main())
