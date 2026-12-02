#!/usr/bin/env python3
"""Build a verified data-only PGT1 game package; never embeds executable plugins.

The publication gate requires every extracted story string to have a translation.
This checks coverage, not literary quality: a Russian playthrough is also required.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

MAX_PACKAGE = 2 * 1024 * 1024
PREFIX = "https://raw.githubusercontent.com/Kapfilm/Paperio-Reader/game-store/game-store/packages/"


def build(story: bytes, locale: dict, *, require_complete=True) -> bytes:
    if len(story) < 64 or story[0] != 3:
        raise ValueError("First release supports Z-machine v3 stories")
    static = int.from_bytes(story[14:16], "big")
    high = int.from_bytes(story[4:6], "big")
    pc = int.from_bytes(story[6:8], "big")
    declared = int.from_bytes(story[26:28], "big") * 2
    if not 64 <= static <= high <= pc < len(story) or declared not in (0, len(story)):
        raise ValueError("Invalid story memory layout")
    if locale.get("schema") != 1 or locale.get("language") != "ru":
        raise ValueError("Russian schema-1 locale required")
    if locale.get("story_sha256") != hashlib.sha256(story).hexdigest():
        raise ValueError("Locale belongs to another story build")
    strings = locale.get("strings")
    if not isinstance(strings, dict) or not strings:
        raise ValueError("Translation table is empty")
    for address, text in strings.items():
        if not re.fullmatch(r"[0-9]+", address) or not 0 <= int(address) < len(story):
            raise ValueError(f"Invalid text address: {address}")
        elided = int(address) in locale.get("elisions", [])
        if not isinstance(text, str) or (not text.strip() and not elided) or "\x00" in text:
            raise ValueError(f"Empty/invalid translation at {address}")
    if require_complete:
        required = locale.get("required_addresses", [])
        if not required or any(str(a) not in strings for a in required):
            raise ValueError("Translation coverage is incomplete")
        if locale.get("reviewed") is not True:
            raise ValueError("Russian translation has not been reviewed")
    payload = json.dumps(locale, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    if len(story) > 524288 or len(payload) > 1024 * 1024:
        raise ValueError("Story or locale exceeds reader limit")
    result = b"PGT1" + struct.pack("<II", len(story), len(payload)) + story + payload
    if len(result) > MAX_PACKAGE:
        raise ValueError("Package exceeds reader limit")
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("story", type=Path)
    p.add_argument("locale", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("--id", default="zork1-ru")
    p.add_argument("--version", default="0.1.0-test")
    p.add_argument("--title", default="Зорк I: Великая подземная империя")
    p.add_argument("--description", default="Исследуйте подземный мир, находите сокровища и решайте загадки.")
    p.add_argument("--app-data", type=Path, help="External map, vocabulary and application metadata JSON")
    p.add_argument("--immutable", action="store_true", help="Versioned package filename")
    p.add_argument("--draft", action="store_true", help="Build local incomplete preview; do not publish")
    args = p.parse_args()
    if not re.fullmatch(r"[a-z0-9]+(?:-[a-z0-9]+)*", args.id) or len(args.id) > 40:
        p.error("Invalid package id")
    locale = json.loads(args.locale.read_text())
    if args.app_data:
        locale["app_data"] = json.loads(args.app_data.read_text())
    if args.immutable and not re.fullmatch(r"[0-9A-Za-z][0-9A-Za-z.-]{0,31}", args.version):
        p.error("Invalid version for immutable filename")
    package = build(args.story.read_bytes(), locale, require_complete=not args.draft)
    filename = f"{args.id}-{args.version}.pgt" if args.immutable else f"{args.id}.pgt"
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / filename).write_bytes(package)
    entry = dict(id=args.id, title=args.title, description=args.description, version=args.version,
                 language="ru", bytes=len(package), sha256=hashlib.sha256(package).hexdigest(),
                 url=PREFIX + filename)
    # Drafts cannot accidentally replace the live catalog.
    name = "catalog.draft.json" if args.draft else "catalog.json"
    (args.output / name).write_text(json.dumps(dict(schema=1, games=[entry]), ensure_ascii=False, indent=2) + "\n")
    print(f"Built {args.id}: {len(package)} bytes ({'local draft' if args.draft else 'reviewed package'})")


if __name__ == "__main__":
    main()
