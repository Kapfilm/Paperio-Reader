#!/usr/bin/env python3
"""Join reviewed source translations to extracted Z-machine string addresses.

Input strings JSON is [{address,en},...]. English is retained in a separate audit
file, never replaced by guessed translations. Unknown strings block publication.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re


def source_text(text):
    # ZIL source line wrapping becomes spaces; | is an explicit game newline.
    return re.sub(r"[ \t]*\n[ \t]*", " ", text).replace("|", "\n")


def key(text):
    return re.sub(r"\s+", " ", text).strip()


def assemble(story, extracted, directory):
    translations = {}
    conflicts = []
    for name in ("1actions-a.json", "1actions-b.json", "1dungeon.json", "gverbs.json", "gparser.json", "other.json", "extra.json", "translations.json"):
        path = directory / name
        if not path.exists():
            continue
        for row in json.loads(path.read_text()):
            en, ru = (row["en"], row["ru"]) if row.get("binary") else (source_text(row["en"]), source_text(row["ru"]))
            if not ru and en.strip() and row.get("elide") is not True:
                raise ValueError(f"Missing translation {row['id']}")
            k = key(en)
            if k in translations and translations[k] != ru:
                conflicts.append(dict(en=en, first=translations[k], other=ru, id=row["id"]))
            else:
                translations[k] = ru
    override_path = directory / "overrides.json"
    if override_path.exists():
        for en, ru in json.loads(override_path.read_text()).items():
            translations[key(en)] = ru
    strings, missing, audit, elisions = {}, [], [], []
    for row in extracted:
        addr = int(row["address"])
        en = row.get("en", row.get("text", ""))
        if not re.search(r"[a-zA-Z]", en):
            # Pure punctuation/spacing needs no language substitution.
            continue
        k = key(en)
        ru = translations.get(k)
        if ru is None:
            missing.append(dict(id=f"binary:{addr}", address=addr, en=en, ru=""))
            continue
        # Preserve the compiled boundary whitespace, not source formatting.
        lead = en[:len(en) - len(en.lstrip())]
        trail = en[len(en.rstrip()):]
        strings[str(addr)] = lead + ru.strip() + trail
        if not strings[str(addr)].strip():
            elisions.append(addr)
        audit.append(dict(address=addr, en=en, ru=strings[str(addr)]))
    locale = dict(schema=1, language="ru", story_sha256=hashlib.sha256(story).hexdigest(),
                  reviewed=False, required_addresses=[int(row["address"]) for row in extracted
                                                       if re.search(r"[a-zA-Z]", row.get("en", row.get("text", "")))],
                  strings=strings, elisions=elisions,
                  commands=json.loads((directory / "commands.json").read_text()))
    return locale, missing, conflicts, audit


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("story", type=Path)
    p.add_argument("extracted", type=Path)
    p.add_argument("directory", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    extracted = json.loads(args.extracted.read_text())
    if isinstance(extracted, dict):
        extracted = extracted.get("strings", extracted.get("entries", []))
    locale, missing, conflicts, audit = assemble(args.story.read_bytes(), extracted, args.directory)
    args.output.mkdir(parents=True, exist_ok=True)
    for name, value in (("locale.draft.json", locale), ("missing.json", missing),
                        ("conflicts.json", conflicts), ("audit.json", audit)):
        (args.output / name).write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n")
    print(f"Mapped {len(locale['strings'])}, missing {len(missing)}, source conflicts {len(conflicts)}")


if __name__ == "__main__":
    main()
