#!/usr/bin/env python3
"""List the texts the app shows (`t!("…")` in src/) and check each language has them.

    python3 app-gpui/i18n-catalog.py            # rewrite assets/locales/en.json; drop texts no longer used from each language
    python3 app-gpui/i18n-catalog.py --check    # fail when en.json is stale or a language lacks or has extra texts
    python3 app-gpui/i18n-catalog.py --missing CODE   # print, as JSON, the texts CODE has no translation for

The English text is the key. en.json maps each text to itself; <code>.json maps it to the translation.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
SOURCES = ROOT / "src"
LOCALES = ROOT / "assets" / "locales"
LANGUAGES = [
    "zh-CN", "es", "hi", "ar", "pt-BR", "bn", "ru", "ja", "pa", "de",
    "jv", "ko", "fr", "te", "vi", "tr", "ur", "it", "mr",
]  # fmt: skip
CALL = re.compile(r"(?<![A-Za-z0-9_])tn?!\(\s*\"")
ESCAPES = {"n": "\n", "t": "\t", "r": "\r", "0": "\0", "\\": "\\", '"': '"', "'": "'"}


def literal(source: str, start: int) -> str:
    """The Rust string literal whose first character (after the quote) is at `start`."""
    out = []
    i = start
    while source[i] != '"':
        char = source[i]
        if char != "\\":
            out.append(char)
            i += 1
            continue
        escape = source[i + 1]
        if escape == "\n":  # a line continuation: the newline and the next line's indentation are skipped
            i += 2
            while source[i] in " \t\n\r":
                i += 1
        elif escape == "u":
            close = source.index("}", i)
            out.append(chr(int(source[i + 3 : close], 16)))
            i = close + 1
        elif escape == "x":
            out.append(chr(int(source[i + 2 : i + 4], 16)))
            i += 4
        else:
            out.append(ESCAPES[escape])
            i += 2
    return "".join(out)


def texts() -> list[str]:
    found = set()
    for path in sorted(SOURCES.rglob("*.rs")):
        # comments are not shown: a line comment's text is blanked, keeping every offset
        source = "\n".join(
            "" if line.lstrip().startswith("//") else line
            for line in path.read_text(encoding="utf-8").split("\n")
        )
        for match in CALL.finditer(source):
            found.add(literal(source, match.end()))
    return sorted(found)


def load(code: str) -> dict[str, str]:
    path = LOCALES / f"{code}.json"
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else {}


def dump(code: str, catalog: dict[str, str]) -> str:
    return json.dumps(dict(sorted(catalog.items())), ensure_ascii=False, indent=1) + "\n"


def main() -> int:
    used = texts()
    english = {text: text for text in used}
    if len(sys.argv) == 3 and sys.argv[1] == "--missing":
        catalog = load(sys.argv[2])
        print(json.dumps([text for text in used if not catalog.get(text)], ensure_ascii=False, indent=1))
        return 0
    if "--check" in sys.argv[1:]:
        problems = []
        if load("en") != english:
            problems.append("assets/locales/en.json is stale: run app-gpui/i18n-catalog.py")
        for code in LANGUAGES:
            catalog = load(code)
            missing = [text for text in used if not catalog.get(text)]
            extra = [text for text in catalog if text not in english]
            if missing:
                problems.append(f"{code}: {len(missing)} texts without a translation, e.g. {missing[0]!r}")
            if extra:
                problems.append(f"{code}: {len(extra)} texts the app no longer shows, e.g. {extra[0]!r}")
        for problem in problems:
            print(problem, file=sys.stderr)
        if not problems:
            print(f"{len(used)} texts, {len(LANGUAGES)} languages: all translated")
        return 1 if problems else 0
    (LOCALES / "en.json").write_text(dump("en", english), encoding="utf-8")
    for code in LANGUAGES:
        catalog = {text: translation for text, translation in load(code).items() if text in english}
        (LOCALES / f"{code}.json").write_text(dump(code, catalog), encoding="utf-8")
    print(f"{len(used)} texts")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
