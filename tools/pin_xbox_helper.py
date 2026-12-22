#!/usr/bin/env python3
"""Pins the published Xbox helper: its version, size and SHA-256 in src/store/xbox_account.hpp.

    python3 tools/pin_xbox_helper.py          the release asset of helpers/xbox/Cargo.toml's version
    python3 tools/pin_xbox_helper.py FILE     a local copy of that asset (nothing is downloaded)

The helper is published by the xbox-helper-v<version> tag (.github/workflows/xbox-helper.yml).
"""
import hashlib
import pathlib
import re
import sys
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADER = ROOT / "src/store/xbox_account.hpp"
GUIDE = ROOT / "docs/XBOX.md"
RELEASES = "https://github.com/uxandai/launchme/releases/download"
LIMIT = 128 * 1024 * 1024


def replace_once(text, pattern, value):
    text, count = re.subn(pattern, lambda match: match.group(1) + value + match.group(2), text)
    if count != 1:
        raise SystemExit(f"{HEADER}: expected one match of {pattern}, found {count}")
    return text


def main():
    cargo = (ROOT / "helpers/xbox/Cargo.toml").read_text(encoding="utf-8")
    version = re.search(r'^version = "([0-9.]+)"', cargo, re.M).group(1)
    if len(sys.argv) > 1:
        data = pathlib.Path(sys.argv[1]).read_bytes()
    else:
        url = f"{RELEASES}/xbox-helper-v{version}/launchme-xbox-{version}.exe"
        print("Downloading", url)
        with urllib.request.urlopen(url, timeout=60) as answer:
            data = answer.read(LIMIT + 1)
    if not data.startswith(b"MZ") or len(data) > LIMIT:
        raise SystemExit("Not a Windows program of a plausible size; nothing changed")

    digest = hashlib.sha256(data).hexdigest()
    text = HEADER.read_text(encoding="utf-8")
    text = replace_once(text, r'(helper_version = L")[0-9.]+(")', version)
    text = replace_once(text, r"(helper_bytes = )\d+(;)", str(len(data)))
    text = replace_once(text, r'(helper_digest = ")[0-9a-f]{64}(")', digest)
    HEADER.write_text(text, encoding="utf-8", newline="\n")
    guide = GUIDE.read_text(encoding="utf-8")
    GUIDE.write_text(re.sub(r"launchme-xbox-[0-9.]+\.exe", f"launchme-xbox-{version}.exe", guide), encoding="utf-8", newline="\n")
    print(f"Pinned launchme-xbox {version}: {len(data)} bytes, {digest}")


if __name__ == "__main__":
    main()
