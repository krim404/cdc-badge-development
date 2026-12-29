#!/usr/bin/env python3
"""Run the whole vendored plugin example set headlessly (T066, SC-007/SC-003).

PASS criteria per plugin: the emulator process exits on its own with a defined
exit code and never crashes (no signal, no timeout), and no plugin call traps.
A plugin that *chooses*
to abort in plugin_init because a declared capability is unavailable
off-device is a correct, honest run - the emulator kept its contract.

With --all the plugins of the vendored plugin set run too: opened, driven by a
few keys, closed, reopened, locked and unlocked. They take longer to build.

Usage: python emulator/tests/run_examples.py [--all] [--offline]
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BADGE = ROOT / "tools" / "badge.py"

# name -> scripted input that exercises it a little.
EXAMPLES = {
    "hello_world": ["--keys", "Y", "--seconds", "1"],
    "canvas_demo": ["--keys", "Y,Y,Y,Y,N", "--seconds", "1"],
    "battery_widget": ["--seconds", "2"],
    "sci_calc": ["--keys", "1,2,3", "--seconds", "1"],
    "mini_messenger": ["--keys", "Y", "--seconds", "1"],
    "grove_blink": ["--seconds", "1"],   # virtual GPIO pins: writes are logged
    "gpio_mqtt": ["--seconds", "1"],     # virtual GPIO pins: writes are logged
    "news_feed": ["--offline", "--seconds", "2"],  # offline: deterministic error path
    "print_counter": ["--offline", "--seconds", "1"],
}

# Keys, close and reopen, lock and unlock.
TOUR = "wait:500,Y,wait:300,2,8,6,5,wait:300,3,N,1,Y,N,N,C,wait:200,Y,wait:500,L,wait:300,U"
PLUGINS = {
    name: ["--offline", "--keys", TOUR, "--seconds", "2"]
    for name in ("badge_finder", "ble_scanner", "congress", "grove_led",
                 "home_assistant", "llm_chat", "matrix", "name_badge", "snake",
                 "ssh", "thermo_printer", "wallet", "webserver")
}
# The probe starts by itself after some seconds and calls every SDK function.
PLUGINS["sdk_probe"] = ["--keys", "wait:6000"]
PLUGINS["qr_totp"] = ["--scanner", "--keys",
                      "wait:2000,scan:https://example.org/,C,scan:hello,wait:1000,"
                      "L,scan:world,wait:1000,Y,wait:1000"]


def main() -> int:
    extra = [arg for arg in sys.argv[1:] if arg != "--all"]
    plugins = {**EXAMPLES, **PLUGINS} if "--all" in sys.argv[1:] else EXAMPLES
    failures: list[str] = []
    for name, args in plugins.items():
        cmd = [sys.executable, str(BADGE), "emulate", name, "--headless",
               "--data", str(ROOT / "build" / f"emu-example-{name}"), *args, *extra]
        print(f"=== {name} ===", flush=True)
        try:
            proc = subprocess.run(cmd, timeout=900, stderr=subprocess.PIPE, text=True,
                                  errors="replace")
        except subprocess.TimeoutExpired:
            failures.append(f"{name}: TIMEOUT (emulator hung)")
            continue
        sys.stderr.write(proc.stderr)
        if " trapped: " in proc.stderr:
            failures.append(f"{name}: a plugin call trapped")
        elif proc.returncode < 0:
            failures.append(f"{name}: CRASHED with signal {-proc.returncode}")
        elif proc.returncode not in (0, 2, 3, 4):
            failures.append(f"{name}: unexpected exit code {proc.returncode}")
        else:
            print(f"    ok (exit {proc.returncode})")
    if failures:
        print("\nFAILURES:")
        for failure in failures:
            print(f"  - {failure}")
        return 1
    print(f"\nall {len(plugins)} plugins ran without an emulator crash")
    return 0


if __name__ == "__main__":
    sys.exit(main())
