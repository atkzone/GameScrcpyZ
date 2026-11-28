#!/usr/bin/env python3
"""Every interface string reaches the translation file (PLAN 4.13, UI-012).

check_source_rules.py already holds two of the three halves: no entry of a .ts file is left
unfinished, and the strings handed to qsTr are English. The third half is this one: a qsTr
call whose source never made it into the .ts file at all. That call is silently untranslated
while the build stays green, and it only shows up when someone runs update_translations --
which needs a Qt install this project does not require to build the core modules.

A source is matched by (context, source), the way the runtime looks it up: the context of a
QML file is its base name, and a C++ call states its own ("Commands", "Keys", ...).

Usage: check_translations.py [--root DIR] | --self-test
"""

from __future__ import annotations

import argparse
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

SKIP_PARTS = ("build/", "third_party/", "legacy/", "deps/", "third_party_ref/", ".git/")

QML_CALL = re.compile(r'\bqsTr\(\s*((?:"(?:[^"\\]|\\.)*"\s*\+?\s*)+)\)')
CPP_TRANSLATE = re.compile(
    r'(?:QCoreApplication::)?translate\(\s*"((?:[^"\\]|\\.)*)"\s*,\s*((?:"(?:[^"\\]|\\.)*"\s*\+?\s*)+)\)')
CPP_NOOP = re.compile(
    r'GS_TRANSLATE_NOOP\(\s*"((?:[^"\\]|\\.)*)"\s*,\s*((?:"(?:[^"\\]|\\.)*"\s*\+?\s*)+)\)')
LITERAL = re.compile(r'"((?:[^"\\]|\\.)*)"')

UNESCAPE = {"\\": "\\", '"': '"', "'": "'", "n": "\n", "t": "\t", "r": "\r"}


def unescape(text: str) -> str:
    """A C++ or QML literal as the characters the .ts file stores."""
    out = []
    index = 0
    while index < len(text):
        char = text[index]
        if char == "\\" and index + 1 < len(text):
            marker = text[index + 1]
            if marker in UNESCAPE:
                out.append(UNESCAPE[marker])
                index += 2
                continue
            # \u2191 and \xE9 become the characters they stand for, which is what a .ts file holds.
            width = {"u": 4, "x": 2}.get(marker.lower())
            digits = text[index + 2:index + 2 + width] if width else ""
            if width and len(digits) == width and all(c in "0123456789abcdefABCDEF" for c in digits):
                out.append(chr(int(digits, 16)))
                index += 2 + width
                continue
            out.append("\\" + marker)
            index += 2
            continue
        out.append(char)
        index += 1
    return "".join(out)


def joined(literals: str) -> str:
    return "".join(unescape(piece) for piece in LITERAL.findall(literals))


def read_ts(path: Path) -> set[tuple[str, str]]:
    pairs: set[tuple[str, str]] = set()
    tree = ET.parse(path)
    for context in tree.getroot().findall("context"):
        name = context.findtext("name", default="").strip()
        for message in context.findall("message"):
            source = message.findtext("source", default="")
            # A plural message keeps its forms in <numerusform>; the source is still the key.
            pairs.add((name, source))
    return pairs


def relative_name(path: Path, root: Path) -> str:
    return path.relative_to(root).as_posix()


def skipped(path: Path, root: Path) -> bool:
    name = "/" + relative_name(path, root)
    return any(part in name for part in SKIP_PARTS)


def calls_in(path: Path, root: Path) -> list[tuple[str, str, int]]:
    """(context, source, line) for every string this file asks to have translated."""
    text = path.read_text(encoding="utf-8", errors="replace")
    found: list[tuple[str, str, int]] = []
    if path.suffix == ".qml":
        # Qt takes the base name of the file as the context of its qsTr calls.
        context = path.stem
        for match in QML_CALL.finditer(text):
            source = joined(match.group(1))
            if source:
                found.append((context, source, text.count("\n", 0, match.start()) + 1))
        return found
    for macro, group in ((CPP_TRANSLATE, (1, 2)), (CPP_NOOP, (1, 2))):
        for match in macro.finditer(text):
            context = unescape(match.group(group[0]))
            source = joined(match.group(group[1]))
            if context and source:
                found.append((context, source, text.count("\n", 0, match.start()) + 1))
    return found


def check_tree(root: Path) -> list[str]:
    ts = root / "src/app/i18n/gamescrcpy_zh_CN.ts"
    if not ts.is_file():
        return [f"missing translation file: {ts}"]
    known = read_ts(ts)
    problems: list[str] = []
    for pattern in ("src/**/*.qml", "src/**/*.cpp", "src/**/*.h"):
        for path in sorted(root.glob(pattern)):
            if skipped(path, root):
                continue
            for context, source, line in calls_in(path, root):
                if (context, source) not in known:
                    where = f"{relative_name(path, root)}:{line}"
                    problems.append(f"{where}: {context}: {source!r} is not in gamescrcpy_zh_CN.ts")
    return problems


def self_test() -> int:
    import tempfile

    failures = 0

    def expect(name: str, got: int, wanted: int) -> None:
        nonlocal failures
        if got != wanted:
            print(f"self-test: {name}: expected {wanted}, got {got}")
            failures += 1

    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root / "src/app/i18n").mkdir(parents=True)
        (root / "src/app/qml").mkdir(parents=True)
        (root / "src/app/i18n/gamescrcpy_zh_CN.ts").write_text(
            '<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE TS>\n<TS version="2.1" language="zh_CN">\n'
            '<context><name>PageA</name>\n'
            '<message><source>Present</source><translation>在</translation></message>\n'
            '<message><source>Split line</source><translation>拆开</translation></message>\n'
            '<message><source>It&apos;s here</source><translation>它在这</translation></message>\n'
            '<message><source>, </source><translation>、</translation></message>\n'
            '</context>\n'
            '<context><name>Commands</name>\n'
            '<message><source>Hello</source><translation>你好</translation></message>\n'
            '</context>\n</TS>\n',
            encoding="utf-8")
        page = root / "src/app/qml/PageA.qml"
        page.write_text(
            'Item {\n'
            '    text: qsTr("Present")\n'
            '    text: qsTr("Split " + "line")\n'
            '    text: qsTr("It\'s here")\n'
            '    text: names.join(qsTr(", "))\n'
            '}\n', encoding="utf-8")
        calls = calls_in(page, root)
        expect("reads four calls", len(calls), 4)
        expect("all four are known", len(check_tree(root)), 0)

        page.write_text('Item {\n    text: qsTr("Never registered")\n}\n', encoding="utf-8")
        expect("an unregistered string is reported", len(check_tree(root)), 1)

        cpp = root / "src/app/Commands.cpp"
        cpp.write_text(
            'const char* a = GS_TRANSLATE_NOOP("Commands", "Hello");\n'
            'const char* b = GS_TRANSLATE_NOOP("Commands", "Not there");\n'
            'const char* c = QCoreApplication::translate("Keys", "Space");\n', encoding="utf-8")
        expect("a C++ call with an unknown source or context is reported", len(check_tree(root)), 3)

        # An escaped quote is one character in the .ts file, not two.
        page.write_text('Item {\n    text: qsTr("It\'s here")\n}\n', encoding="utf-8")
        cpp.unlink()
        expect("an escape matches the stored source", len(check_tree(root)), 0)

        # A qsTr that builds its text from a variable cannot be checked and is passed over.
        page.write_text('Item {\n    text: qsTr(title)\n}\n', encoding="utf-8")
        expect("a computed source is passed over", len(check_tree(root)), 0)

    print("self-test:", "FAILED" if failures else "ok", "(9 cases)")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parent.parent)
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    problems = check_tree(args.root.resolve())
    for problem in problems:
        print(problem)
    print(f"translations: {len(problems)} missing")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
