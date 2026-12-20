#!/usr/bin/env python3
"""Progress meter for the native macOS client port.

Runs macOS clang in syntax-only mode over every source of a client .vcxproj (Release|x64), with the Win32 shim
folders on the include path, and prints how many files pass and the most common first errors. Nothing is built.

Usage:  scripts/macos/port-probe.py DboClient/Lib/NtlCore/NtlCore.vcxproj [--shim DIR ...] [--jobs N]
  --shim DIR   extra folder with stand-in Windows headers (searched after the repository's own shim)
"""
import argparse
import collections
import concurrent.futures
import os
import re
import subprocess
import xml.etree.ElementTree as ET
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
NS = "{http://schemas.microsoft.com/developer/msbuild/2003}"
CONFIG = "Release|x64"
MACOS_SHIM = REPO / "NtlLib/Shared/NtlPlatform/macos_shim"
SERVER_SHIM = REPO / "NtlLib/Shared/NtlPlatform/linux_shim"
DXVK_NATIVE = REPO / "third_party/dxvk/include/native"


def parse_project(vcxproj):
    root = ET.parse(vcxproj).getroot()
    base = vcxproj.parent
    sources, include_dirs, defines, pch_header = [], [], [], None
    # MSBuild turns CharacterSet=Unicode into UNICODE;_UNICODE and MultiByte into _MBCS.
    character_sets = [node.text for node in root.iter(NS + "CharacterSet")]
    defines.append("UNICODE;_UNICODE" if "Unicode" in character_sets else "_MBCS")
    for item in root.iter(NS + "ClCompile"):
        include = item.get("Include")
        if not include or not include.lower().endswith((".cpp", ".c", ".cc")):
            continue
        excluded = any(
            child.tag == NS + "ExcludedFromBuild" and CONFIG in (child.get("Condition") or "") and child.text == "true"
            for child in item
        )
        if not excluded:
            sources.append(base / include.replace("\\", "/"))
    def collect(group_root, this_directory):
        """Include directories, definitions and PCH of the Release|x64 item definitions of one MSBuild file."""
        nonlocal pch_header
        for group in group_root.iter(NS + "ItemDefinitionGroup"):
            condition = group.get("Condition")
            if condition is not None and CONFIG not in condition and not ("'Release'" in condition and "'x64'" in condition):
                continue
            for compile_node in group.iter(NS + "ClCompile"):
                for child in compile_node:
                    if child.tag == NS + "AdditionalIncludeDirectories" and child.text:
                        for part in child.text.split(";"):
                            part = part.strip().replace("\\", "/").replace("$(ProjectDir)", str(base) + "/")
                            part = part.replace("$(MSBuildThisFileDirectory)", str(this_directory) + "/")
                            part = part.replace("$(SolutionDir)", str(REPO / "DboClient") + "/")
                            if part and "%(" not in part and "$(" not in part:
                                include_dirs.append(part if os.path.isabs(part) else str(base / part))
                    elif child.tag == NS + "PreprocessorDefinitions" and child.text:
                        defines.extend(name for name in child.text.split(";") if name and "%(" not in name)
                    elif child.tag == NS + "PrecompiledHeaderFile" and child.text:
                        pch_header = child.text

    collect(root, base)
    for ancestor in [base] + list(base.parents):          # MSBuild imports Directory.Build.props from the project's folders upwards
        props = ancestor / "Directory.Build.props"
        if props.exists():
            collect(ET.parse(props).getroot(), ancestor)
            break
        if ancestor == REPO:
            break
    return sources, include_dirs, defines, pch_header


def resolve_case_insensitive(path):
    """The projects were written on Windows: find the real spelling of a path on a case-sensitive disk."""
    path = Path(path)
    if path.exists():
        return path
    parent = path.parent if path.parent.exists() else resolve_case_insensitive(path.parent)
    if parent and parent.exists():
        for entry in parent.iterdir():
            if entry.name.lower() == path.name.lower():
                return entry
    return None


TEMPORARY_ERROR = re.compile(r"^(?P<file>/[^:]+):(?P<line>\d+):(?P<column>\d+): error: non-const lvalue reference to type .* cannot bind to a temporary")


NO_MATCHING_CALL = re.compile(r"^(?P<file>/[^:]+):(?P<line>\d+):(?P<column>\d+): error: no matching (?:constructor|function|member function) ")
LVALUE_NOTE = re.compile(r"expects an lvalue for (?P<index>\d+)(?:st|nd|rd|th) argument")


def nth_argument_start(line_text, call_start, index):
    """Start of the `index`-th (1-based) argument of the call whose name begins at call_start, or -1."""
    open_index = line_text.find("(", call_start)
    if open_index < 0:
        return -1
    depth = 0
    count = 1
    position = open_index + 1
    if index == 1:
        while position < len(line_text) and line_text[position] == " ":
            position += 1
        return position
    while position < len(line_text):
        character = line_text[position]
        if character in "\"'":
            quote = character
            position += 1
            while position < len(line_text) and line_text[position] != quote:
                position += 2 if line_text[position] == "\\" else 1
        elif character in "([{":
            depth += 1
        elif character in ")]}":
            if depth == 0:
                return -1
            depth -= 1
        elif character == "," and depth == 0:
            count += 1
            if count == index:
                position += 1
                while position < len(line_text) and line_text[position] == " ":
                    position += 1
                return position
        position += 1
    return -1


def argument_end(line_text, start):
    """Index just past the call argument that begins at `start`: up to the next top-level `,` or the closing `)`."""
    depth = 0
    index = start
    while index < len(line_text):
        character = line_text[index]
        if character in "\"'":
            quote = character
            index += 1
            while index < len(line_text) and line_text[index] != quote:
                index += 2 if line_text[index] == "\\" else 1
        elif character in "([{":
            depth += 1
        elif character in ")]}":
            if depth == 0:
                return index
            depth -= 1
        elif character == "," and depth == 0:
            return index
        index += 1
    return -1


def fix_temporary_bindings(error_lines):
    """MSVC lets a temporary bind to a `T&`; the standard does not. Rewrite each reported spot:
    `T& name = expr;` becomes a copy `T name = expr;` and an argument `expr` becomes `NtlAsLvalue(expr)`
    (NtlLib/Shared/NtlPlatform/NtlLvalue.h: the temporary lives to the end of the full expression, as with MSVC)."""
    spots = collections.defaultdict(set)
    pending = None
    for line in error_lines:
        found = TEMPORARY_ERROR.match(line)
        if found:
            spots[found.group("file")].add((int(found.group("line")), int(found.group("column")), 0))
            pending = None
            continue
        call = NO_MATCHING_CALL.match(line)
        if call:
            pending = (call.group("file"), int(call.group("line")), int(call.group("column")))
            continue
        note = LVALUE_NOTE.search(line)
        if note and pending:
            spots[pending[0]].add((pending[1], pending[2], int(note.group("index"))))   # the Nth argument of that call
            pending = None

    fixed = skipped = 0
    for file_name, positions in spots.items():
        raw = Path(file_name).read_bytes().decode("latin-1")
        lines = raw.split("\n")
        for line_number, column, argument_index in sorted(positions, reverse=True):
            text = lines[line_number - 1]
            carriage = "\r" if text.endswith("\r") else ""
            body = text[:-1] if carriage else text
            position = column - 1
            if argument_index:
                position = nth_argument_start(body, position, argument_index)
                if position < 0:
                    skipped += 1
                    print(f"  skipped {file_name}:{line_number}:{column} (argument {argument_index})")
                    continue
            if not argument_index and re.match(r"\w+\s*=", body[position:]) and re.search(r"&\s*$", body[:position]):
                body = re.sub(r"&(\s*)$", r"\1", body[:position]) + body[position:]       # `T& name = expr` -> `T name = expr`
            else:
                end = argument_end(body, position)
                if end < 0 or body[position:end].strip().startswith("NtlAsLvalue("):
                    skipped += 1
                    print(f"  skipped {file_name}:{line_number}:{column}")
                    continue
                argument = body[position:end]
                trailing = argument[len(argument.rstrip()):]
                body = body[:position] + "NtlAsLvalue(" + argument.rstrip() + ")" + trailing + body[end:]
            lines[line_number - 1] = body + carriage
            fixed += 1
        Path(file_name).write_bytes("\n".join(lines).encode("latin-1"))
    print(f"fixed {fixed} temporary bindings in {len(spots)} files, skipped {skipped}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("vcxproj", nargs="+")
    parser.add_argument("--shim", action="append", default=[])
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--identifiers", action="store_true", help="count the undeclared identifiers / unknown types over all failing files (first 20 errors each)")
    parser.add_argument("--only", action="append", default=[], metavar="FILE", help="probe only the sources with this file name and print their full error output")
    parser.add_argument("--errors", metavar="REGEX", help="print every error line matching REGEX (file:line), up to 20 errors per file")
    parser.add_argument("--fix-temporaries", action="store_true", help="rewrite the spots that bind a temporary to a non-const reference (MSVC allows it); run again until none are left")
    parser.add_argument("-v", "--verbose", action="store_true", help="print the first error of every failing file")
    args = parser.parse_args()

    identifiers = collections.Counter()

    def probe_project(project):
        vcxproj = (REPO / project).resolve()
        sources, include_dirs, defines, pch_header = parse_project(vcxproj)
        sources = [found for found in map(resolve_case_insensitive, sources) if found]
        if args.only:
            sources = [source for source in sources if source.name in args.only]

        include_args = ["-isystem", str(MACOS_SHIM), "-isystem", "/opt/homebrew/include", "-isystem", str(SERVER_SHIM), "-I", str(REPO / "NtlLib/Shared/NtlPlatform")]
        if DXVK_NATIVE.exists():  # Direct3D 9 / D3DX headers and COM base types (third_party/dxvk, see docs/MACOS-NATIVE-PORT.md)
            include_args += ["-isystem", str(DXVK_NATIVE / "directx"), "-idirafter", str(DXVK_NATIVE / "windows")]
        for shim_dir in args.shim:
            include_args += ["-idirafter", shim_dir]
        for directory in include_dirs:
            include_args += ["-I", directory]
        define_args = ["-D" + name for entry in defines + ["NDEBUG", "WIN64", "_WIN64"] for name in entry.split(";")]
        force_args = ["-include", pch_header] if pch_header else []

        def check(source):
            is_c = source.suffix == ".c"
            command = ["clang" if is_c else "clang++", "-fsyntax-only", "-w", "-Wno-address-of-temporary", "-std=gnu11" if is_c else "-std=gnu++17",
                       "-ferror-limit=20" if (args.identifiers or args.errors or args.fix_temporaries) else "-ferror-limit=3", "-fms-extensions", "-fdelayed-template-parsing", *force_args, *include_args, *define_args, str(source)]
            result = subprocess.run(command, capture_output=True, text=True, cwd=vcxproj.parent)
            if args.only and result.returncode != 0:
                print("\n".join(result.stderr.splitlines()[:60]))
            return source, result.returncode, [line for line in result.stderr.splitlines() if "error:" in line or "expects an lvalue for" in line]

        with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
            outcomes = list(pool.map(check, sources))

        failed = [(source, errors) for source, code, errors in outcomes if code != 0]
        print(f"{vcxproj.stem}: {len(outcomes) - len(failed)}/{len(outcomes)} files pass (pch: {pch_header})")
        reasons, missing = collections.Counter(), collections.Counter()
        for source, errors in failed:
            first = errors[0] if errors else "(no error line)"
            found = re.search(r"'([^']+)' file not found", first)
            if found:
                missing[found.group(1)] += 1
            match = re.search(r"error: (.*)", first)
            reasons[re.sub(r"'[^']*'", "'X'", match.group(1)) if match else first] += 1
        if args.verbose:
            for source, errors in failed:
                print(f"  {source.name}: {(errors[0] if errors else '(no error line)').split('error:')[-1].strip()[:140]}")
        for reason, count in reasons.most_common(12):
            print(f"  {count:4d}  {reason[:110]}")
        if missing:
            print("  missing headers: " + ", ".join(f"{name} ({count})" for name, count in missing.most_common(15)))
        if args.fix_temporaries:
            fix_temporary_bindings([line for source, errors in failed for line in errors])
        if args.errors:
            for source, errors in failed:
                for line in errors:
                    if re.search(args.errors, line):
                        print("  " + line.replace(str(REPO) + "/", ""))
        for source, errors in failed:
            for line in errors:
                found = re.search(r"undeclared identifier '([^']+)'|unknown type name '([^']+)'", line)
                if found:
                    identifiers[found.group(1) or found.group(2)] += 1



    for project in args.vcxproj:
        probe_project(project)
    if args.identifiers:
        print("undeclared (all projects): " + ", ".join(f"{name} ({count})" for name, count in identifiers.most_common(80)))


if __name__ == "__main__":
    main()
