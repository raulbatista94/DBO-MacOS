#!/usr/bin/env python3
"""Rewrite MSVC's `for each(T item in container)` as the standard range-for `for (T item : container)`.

`for each` is a Microsoft extension that clang does not know. The range-for is the same loop (item is
copied or referenced exactly as declared) and builds with MSVC too, so the Windows client keeps compiling.

    python3 scripts/macos/fix-for-each.py DboClient/Client DboClient/Lib        # rewrite
    python3 scripts/macos/fix-for-each.py --check DboClient/Client DboClient/Lib  # only count

Files keep their encoding and line endings (they are read and written as raw bytes through latin-1).
"""
import argparse
import re
import sys
from pathlib import Path

EXTENSIONS = {".cpp", ".h", ".hpp", ".inl", ".c"}
SKIP_DIRECTORIES = {"Tool", "Renderware", "Addin", "third_party"}
FOR_EACH = re.compile(r"\bfor\s+each\s*\(")


def matching_parenthesis(text, open_index):
    """Index of the `)` that closes the `(` at open_index, skipping string and character literals."""
    depth = 0
    index = open_index
    while index < len(text):
        character = text[index]
        if character in "\"'":
            quote = character
            index += 1
            while index < len(text) and text[index] != quote:
                index += 2 if text[index] == "\\" else 1
        elif character == "(":
            depth += 1
        elif character == ")":
            depth -= 1
            if depth == 0:
                return index
        index += 1
    return -1


def split_in_keyword(header):
    """Split `T item in container` at the first top-level ` in ` (outside <>, (), [])."""
    depth = 0
    for index, character in enumerate(header):
        if character in "(<[":
            depth += 1
        elif character in ")>]":
            depth -= 1
        elif depth == 0 and header[index:index + 4] in (" in ", "\tin ", "\nin ") or (depth == 0 and header[index:index + 4] == ")in "):
            return header[:index + (1 if header[index] == ")" else 0)], header[index + 4:]
    return None


def rewrite(text):
    count = 0
    position = 0
    pieces = []
    while True:
        match = FOR_EACH.search(text, position)
        if not match:
            pieces.append(text[position:])
            break
        open_index = match.end() - 1
        close_index = matching_parenthesis(text, open_index)
        parts = split_in_keyword(text[open_index + 1:close_index]) if close_index > 0 else None
        if not parts:
            pieces.append(text[position:match.end()])
            position = match.end()
            continue
        declaration, container = parts
        pieces.append(text[position:match.start()])
        pieces.append(f"for ({declaration.strip()} : {container.strip()})")
        position = close_index + 1
        count += 1
    return "".join(pieces), count


def source_files(roots):
    for root in roots:
        root = Path(root)
        candidates = [root] if root.is_file() else root.rglob("*")
        for path in candidates:
            if path.suffix.lower() in EXTENSIONS and not (SKIP_DIRECTORIES & set(path.parts)):
                yield path


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", nargs="+")
    parser.add_argument("--check", action="store_true", help="only report what would change")
    args = parser.parse_args()

    files_changed = total = 0
    for path in sorted(source_files(args.paths)):
        original = path.read_bytes().decode("latin-1")
        if "each" not in original:
            continue
        updated, count = rewrite(original)
        if count:
            files_changed += 1
            total += count
            if not args.check:
                path.write_bytes(updated.encode("latin-1"))
    print(f"{files_changed} files, {total} loops {'would be ' if args.check else ''}rewritten")
    return 0


if __name__ == "__main__":
    sys.exit(main())
