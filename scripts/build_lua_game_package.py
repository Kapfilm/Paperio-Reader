#!/usr/bin/env python3
"""Build a deterministic Paperio application package from its SD-side source.

PGA1 + little-endian uint32(API, source bytes, manifest bytes), UTF-8 Lua,
then canonical UTF-8 JSON. The application is source, not native machine code.
The firmware's bounded Lua runtime supplies only drawing, keys and private saves.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

REPO_ROOT = Path(__file__).resolve().parents[1]
PACKAGE_URL = "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/"
MAX_SOURCE = 128 * 1024
MAX_MANIFEST = 4096
MAX_PACKAGE = 256 * 1024


def build_package(app: Path) -> tuple[bytes, dict]:
    manifest = json.loads((app / "manifest.json").read_text(encoding="utf-8"))
    if not isinstance(manifest, dict):
        raise ValueError("manifest must be an object")
    game_id = manifest.get("id", "")
    if not isinstance(game_id, str) or not re.fullmatch(r"[a-z0-9](?:[a-z0-9-]{0,38}[a-z0-9])?", game_id):
        raise ValueError("invalid application id")
    if manifest.get("runtime") != "lua" or type(manifest.get("api")) is not int or manifest["api"] != 1:
        raise ValueError("only Lua API 1 is supported")
    if manifest.get("entry") != "main.lua":
        raise ValueError("entry must be main.lua")
    if manifest.get("language") not in ("ru", "en"):
        raise ValueError("unsupported language")
    for key, limit in (("title", 160), ("description", 768), ("version", 32)):
        value = manifest.get(key)
        if not isinstance(value, str) or not value or len(value.encode("utf-8")) > limit or "\0" in value:
            raise ValueError(f"invalid {key}")
    source = (app / "main.lua").read_bytes()
    source.decode("utf-8")  # Fail instead of shipping an invalid UTF-8 source file.
    if not source or len(source) > MAX_SOURCE or b"\0" in source or source.startswith(b"\x1bLua"):
        raise ValueError("application must contain bounded UTF-8 Lua source")
    encoded = json.dumps(manifest, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")
    if len(encoded) > MAX_MANIFEST:
        raise ValueError("manifest too large")
    package = struct.pack("<4sIII", b"PGA1", 1, len(source), len(encoded)) + source + encoded
    if len(package) > MAX_PACKAGE:
        raise ValueError("package too large")
    entry = {key: manifest[key] for key in ("id", "title", "description", "version", "language", "runtime")}
    entry.update(api=1, bytes=len(package), sha256=hashlib.sha256(package).hexdigest(), url=PACKAGE_URL + game_id + ".pga")
    if not re.fullmatch(r"[0-9A-Za-z][0-9A-Za-z.-]{0,31}", entry["version"]):
        raise ValueError("version must be safe for immutable package filenames")
    entry["url"] = PACKAGE_URL + game_id + "-" + entry["version"] + ".pga"
    return package, entry


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--app", type=Path, default=REPO_ROOT / "game-store/apps/yoga")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--catalog-entry", type=Path)
    args = parser.parse_args()
    package, entry = build_package(args.app)
    output = args.output or REPO_ROOT / "game-store/packages" / (entry["id"] + "-" + entry["version"] + ".pga")
    catalog = args.catalog_entry or args.app / "catalog-entry.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(package)
    catalog.write_text(json.dumps(entry, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"file": str(output), "bytes": entry["bytes"], "sha256": entry["sha256"]}, ensure_ascii=False))


if __name__ == "__main__":
    main()
