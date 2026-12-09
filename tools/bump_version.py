#!/usr/bin/env python3
"""Stamp this fork's product version: <upstream>.Modify<YYMMDD><NN>.

The date is the day the build is made and NN restarts at 01 every day, so a version tells at a
glance how old the build is and how many were made that day. The upstream version comes from
CMakeLists.txt, the daily counter from the version already stamped there.

The same stamp becomes the Android `versionCode`, because the desktop client decides whether the
companion app on the phone is out of date by comparing version codes alone: a build that kept the
old code would never be installed over the one already there.

Usage:
    python tools/bump_version.py           # stamp today's next version everywhere
    python tools/bump_version.py --show    # print the version without changing anything
"""

from __future__ import annotations

import argparse
import datetime
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CMAKE = ROOT / "CMakeLists.txt"
GRADLES = (ROOT / "android/server/build.gradle.kts", ROOT / "android/companion/build.gradle.kts")
MAIN_JAVA = ROOT / "android/server/src/main/java/com/gamescrcpy/server/Main.java"

UPSTREAM = re.compile(r"project\(GameScrcpy\s*\n\s*VERSION\s+([0-9]+(?:\.[0-9]+)*)")
STAMPED = re.compile(r"([0-9]+(?:\.[0-9]+)*)\.Modify([0-9]{6})([0-9]{2})")
CMAKE_VALUE = re.compile(r'(set\(GS_PRODUCT_VERSION ")([^"]*)(")')
GRADLE_VALUE = re.compile(r'(versionName = ")([^"]*)(")')
GRADLE_CODE = re.compile(r"(versionCode = )([0-9]+)")
JAVA_VALUE = re.compile(r'(SERVER_VERSION = ")([^"]*)(")')


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def write(path: Path, text: str) -> None:
    # Keep the line endings the files already use; only the version strings change.
    path.write_text(text, encoding="utf-8", newline="")


def current() -> tuple[str, str, int]:
    text = read(CMAKE)
    upstream = UPSTREAM.search(text)
    if upstream is None:
        sys.exit("CMakeLists.txt has no project(GameScrcpy VERSION ...) line")
    stamped = STAMPED.search(text)
    if stamped is None:
        return upstream.group(1), "", 0
    return stamped.group(1), stamped.group(2), int(stamped.group(3))


def next_version(today: datetime.date) -> str:
    upstream, day, number = current()
    stamp = today.strftime("%y%m%d")
    number = number + 1 if day == stamp else 1
    if number > 99:
        sys.exit(f"{stamp} already has 99 builds; the two-digit counter would overflow")
    return f"{upstream}.Modify{stamp}{number:02d}"


def version_code(version: str) -> str:
    # YYMMDDNN fits in the 2,100,000,000 Android allows, and it only ever grows, so a phone that
    # still holds an older companion accepts the new one and one that holds a newer one refuses.
    return str(int(version.rsplit("Modify", 1)[1]))


def stamp(version: str) -> list[str]:
    changed: list[str] = []
    text = read(CMAKE)
    updated = CMAKE_VALUE.sub(lambda m: f"{m.group(1)}{version}{m.group(3)}", text, count=1)
    if updated != text:
        write(CMAKE, updated)
        changed.append(str(CMAKE.relative_to(ROOT)))
    code = version_code(version)
    for path in GRADLES:
        text = read(path)
        updated = GRADLE_VALUE.sub(lambda m: f"{m.group(1)}{version}{m.group(3)}", text, count=1)
        updated = GRADLE_CODE.sub(lambda m: f"{m.group(1)}{code}", updated, count=1)
        if updated != text:
            write(path, updated)
            changed.append(str(path.relative_to(ROOT)))
    text = read(MAIN_JAVA)
    updated = JAVA_VALUE.sub(lambda m: f"{m.group(1)}{version}{m.group(3)}", text, count=1)
    if updated != text:
        write(MAIN_JAVA, updated)
        changed.append(str(MAIN_JAVA.relative_to(ROOT)))
    return changed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--show", action="store_true", help="print the next version without writing it")
    parser.add_argument("--date", help="stamp for this YYMMDD instead of today (for tests)")
    args = parser.parse_args()

    if args.date:
        try:
            today = datetime.datetime.strptime(args.date, "%y%m%d").date()
        except ValueError:
            sys.exit(f"--date {args.date} is not YYMMDD")
    else:
        today = datetime.date.today()

    version = next_version(today)
    if args.show:
        print(version)
        return 0
    for name in stamp(version):
        print(f"stamped {name}")
    print(version)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
