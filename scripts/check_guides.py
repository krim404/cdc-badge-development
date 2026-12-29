#!/usr/bin/env python3
"""Check the guides against the vendored SDK and firmware.

    python scripts/check_guides.py

The guides name functions, constants, return types, files and version numbers
of the submodules under vendor/. This script reports every one that does not
exist there (any more), so run it after a submodule update. CI runs it too.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SKILL = ROOT / ".claude" / "skills" / "cdc-badge-plugin-dev"
VENDOR_PLUGINS = ROOT / "vendor" / "cdc-badge-plugins"
SDK = VENDOR_PLUGINS / "sdk" / "cdc-badge-plugin" / "src"
HOST_API = VENDOR_PLUGINS / "sdk" / "host_api.h"
GUIDES = [ROOT / name for name in ("README.md", "EASY.md", "AGENTS.md", "code-quality.md",
                                   "knowledge/index.md", "emulator/README.md")]

ITEM = re.compile(r"\b(?:fn|const|struct|enum|static|type|trait|mod|macro_rules!)\s+(?!fn\b)([A-Za-z_]\w*)")
REEXPORT = re.compile(r"pub use [\w:]*\{([^}]*)\}|pub use [\w:]*::(\w+);", re.S)
FUNCTION = re.compile(r"pub (?:const )?fn (\w+)(?:<[^>]*>)?\s*\([^)]*\)\s*(?:->\s*([^{;]+?))?\s*(?:where[^{]*)?\{", re.S)
REFERENCE = re.compile(r"\b([a-z]\w*)::([A-Za-z]\w*)\b(?!\*)")
DOCUMENTED = re.compile(r"^(\w+)::(?:(\w+)::)?(\w+)\((?:[^()]|\([^()]*\))*\)\s*->\s*([^;{]+);")
HOST_CALL = re.compile(r"\bhost_[a-z0-9_]*[a-z0-9]\b(?![*_{])")
VENDOR_PATH = re.compile(r"vendor/cdc-badge-(?:os|plugins)/[\w./-]*\w|(?<![\w/])examples/\w+")
API_LEVEL = re.compile(r"(?:host API|level|host_api_level_min\"?:?)\s*[`\"(]*(\d+\.\d+\.\d+)")


def sdk_items(source: str) -> set[str]:
    items = set(ITEM.findall(source))
    for group, single in REEXPORT.findall(source):
        items.update(re.findall(r"\w+", group or single))
    return items


def normalized(rust_type: str) -> str:
    return re.sub(r"\s+|\b(?:crate|alloc|super|string|vec|\w+(?=::[A-Z]))::", "", rust_type)


def host_api_level(header: str) -> str:
    return ".".join(re.search(rf"HOST_API_LEVEL_{part}\s+(\d+)", header)[1]
                    for part in ("MAJOR", "MINOR", "PATCH"))


def problems() -> list[str]:
    sources = {path.stem: path.read_text(encoding="utf-8") for path in SDK.glob("*.rs")}
    items = {module: sdk_items(source) for module, source in sources.items()}
    returns: dict[tuple[str, str], set[str]] = {}
    for module, source in sources.items():
        for name, result in FUNCTION.findall(source):
            returns.setdefault((module, name), set()).add(normalized(result or "()"))
    header = HOST_API.read_text(encoding="utf-8")
    level = host_api_level(header)

    found = []
    for guide in [*GUIDES, *sorted(SKILL.rglob("*.md"))]:
        for number, line in enumerate(guide.read_text(encoding="utf-8").splitlines(), 1):
            def report(text: str) -> None:
                found.append(f"{guide.relative_to(ROOT)}:{number}: {text}")

            for module, name in REFERENCE.findall(line):
                if module in items and name not in items[module] and not name.endswith("_"):
                    report(f"{module}::{name} is not in the SDK")
            documented = DOCUMENTED.match(line)
            if documented:
                module, owner, name, result = documented.groups()
                known = {result.replace("Self", owner or "Self")
                         for result in returns.get((module, name), ())}
                if known and normalized(result) not in known:
                    report(f"{module}::{name} returns {' or '.join(sorted(known))}, not {result}")
            for call in HOST_CALL.findall(line):
                if call not in header and call != "host_api" and not call.startswith("host__api"):
                    report(f"{call} is not in host_api.h")
            for path in VENDOR_PATH.findall(line):
                if not (ROOT / path).exists() and not (VENDOR_PLUGINS / path).exists():
                    report(f"{path} does not exist")
            for named in API_LEVEL.findall(line):
                if named != level:
                    report(f"names host API {named}, the submodules have {level}")
    return found


def main() -> None:
    found = problems()
    print("\n".join(found) or "the guides match the submodules")
    sys.exit(1 if found else 0)


if __name__ == "__main__":
    main()
