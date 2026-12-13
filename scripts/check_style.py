#!/usr/bin/env python3
"""Checks first-party sources against the mechanical rules of the Strata code style.

Usage: python scripts/check_style.py

Prints every violation and exits with 1 when a file breaks one of these rules:

  * UTF-8 text with LF line endings, exactly one newline at the end, no trailing whitespace
  * C, C++, GLSL and CMake are indented with tabs; Python is indented with spaces
  * opening braces of types, functions and control statements are on their own line
  * headers start with "#pragma once"
  * engine source files include "stpch.h" first
  * no TODO, FIXME, HACK or XXX markers: unfinished work does not get committed
  * no identifiers that Windows headers define as macros, such as near, far and CreateWindow

Everything else (naming, structure, documentation) needs a reviewer.

Build trees, what tools keep in directories of their own, and the games that are made with
the editor in the directory Games of the repository are no sources of Strata, and are left
alone.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SKIPPED_DIRECTORIES = {".git", ".tools", ".vs", ".vscode", ".idea", "__pycache__", "out", "Testing"}
# Skipped in the root of the repository only, where .gitignore leaves them out as well.
SKIPPED_ROOT_DIRECTORIES = {"Games"}
CODE_EXTENSIONS = (".h", ".cpp", ".c", ".glsl", ".vert", ".frag")
CMAKE_EXTENSIONS = (".cmake",)
PYTHON_EXTENSIONS = (".py", ".pyi")

BRACE_ON_SAME_LINE = (
    # Control statements
    re.compile(r"^(if|for|while|switch|else|do|try|catch)\b.*\{$"),
    # Types
    re.compile(r"^(class|struct|union|enum)\b.*\{$"),
    # Functions and lambdas
    re.compile(r"\)\s*(const\s*)?(noexcept\s*)?(override\s*)?(->\s*[\w:<>&*\s]+)?\{$"),
)
MARKER = re.compile(r"\b(TODO|FIXME|HACK|XXX)\b")
# Names that <Windows.h> defines as macros, which reaches many files through Vulkan. Code
# that is compiled is checked; comments and literals may use the words.
WINDOWS_MACRO = re.compile(r"\b(near|far|CreateWindow|GetObject|LoadImage|GetEnvironmentVariable)\b")
RAW_STRING_START = re.compile(r'R"([^ ()\\\t\n]{0,16})\(')


def blank(text):
    """Returns the text with everything but its line breaks turned into spaces."""
    return re.sub(r"[^\n]", " ", text)


def strip_comments_and_literals(text):
    """Returns C or C++ source with its comments and its string and character literals
    blanked out, raw strings included, keeping every line where it was."""
    parts = []
    i = 0
    length = len(text)
    while i < length:
        raw_string = RAW_STRING_START.match(text, i) if text[i] == "R" else None
        if raw_string and i > 0 and (text[i - 1].isalnum() or text[i - 1] == "_") and text[i - 1] not in "LuU8":
            raw_string = None

        if text.startswith("//", i):
            end = text.find("\n", i)
            end = length if end < 0 else end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = length if end < 0 else end + 2
        elif raw_string:
            closing = ")" + raw_string.group(1) + '"'
            end = text.find(closing, raw_string.end())
            end = length if end < 0 else end + len(closing)
        elif text[i] == '"' or (text[i] == "'" and (i == 0 or not text[i - 1].isalnum())):
            # A quote right after a digit separates digits instead, as in 1'000.
            quote = text[i]
            end = i + 1
            while end < length and text[end] != quote and text[end] != "\n":
                end += 2 if text[end] == "\\" else 1
            end = min(end + 1, length)
        else:
            parts.append(text[i])
            i += 1
            continue
        parts.append(blank(text[i:end]))
        i = end
    return "".join(parts)


def is_skipped_directory(parent, name):
    if parent == ROOT and name in SKIPPED_ROOT_DIRECTORIES:
        return True
    return name in SKIPPED_DIRECTORIES or name == "build" or name.startswith("build-")


def collect_files():
    files = []
    for directory, subdirectories, names in os.walk(ROOT):
        subdirectories[:] = [name for name in subdirectories if not is_skipped_directory(directory, name)]
        for name in names:
            if name.endswith(CODE_EXTENSIONS + CMAKE_EXTENSIONS + PYTHON_EXTENSIONS) or name == "CMakeLists.txt":
                files.append(os.path.join(directory, name))
    return sorted(files)


def check_file(path):
    """Returns the violations found in one file as (line number, message) pairs."""
    relative = os.path.relpath(path, ROOT).replace(os.sep, "/")
    with open(path, "rb") as file:
        raw = file.read()

    problems = []
    if b"\r" in raw:
        problems.append((0, "has CRLF line endings"))
    if raw and not raw.endswith(b"\n"):
        problems.append((0, "does not end with a newline"))
    if raw.endswith(b"\n\n"):
        problems.append((0, "ends with blank lines"))

    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError:
        problems.append((0, "is not valid UTF-8"))
        return problems

    lines = text.split("\n")
    is_code = relative.endswith(CODE_EXTENSIONS)
    is_python = relative.endswith(PYTHON_EXTENSIONS)
    uses_tabs = is_code or relative.endswith(CMAKE_EXTENSIONS) or relative.endswith("CMakeLists.txt")

    for number, line in enumerate(lines, 1):
        stripped = line.strip()
        if line != line.rstrip():
            problems.append((number, "trailing whitespace"))

        indentation = line[: len(line) - len(line.lstrip())]
        if uses_tabs and " " in indentation and not stripped.startswith("*"):
            problems.append((number, "indented with spaces instead of tabs"))
        if is_python and "\t" in indentation:
            problems.append((number, "indented with tabs instead of spaces"))

        if is_code:
            if any(pattern.search(stripped) for pattern in BRACE_ON_SAME_LINE):
                problems.append((number, "opening brace belongs on its own line"))
            if MARKER.search(stripped):
                problems.append((number, "leftover %s marker" % MARKER.search(stripped).group(1)))

    if is_code:
        for number, line in enumerate(strip_comments_and_literals(text).split("\n"), 1):
            match = WINDOWS_MACRO.search(line)
            if match:
                problems.append((number, '"%s" is a macro of the Windows headers, which cannot name anything' % match.group(1)))

    if relative.endswith(".h") and not text.startswith("#pragma once\n"):
        problems.append((1, 'header does not start with "#pragma once"'))

    if relative.startswith("Strata/src/") and relative.endswith(".cpp"):
        first = next((line for line in lines if line.strip()), "")
        if first != '#include "stpch.h"':
            problems.append((1, 'the first line is not #include "stpch.h"'))

    return problems


def main():
    files = collect_files()
    count = 0
    for path in files:
        relative = os.path.relpath(path, ROOT).replace(os.sep, "/")
        for number, message in check_file(path):
            location = "%s:%d" % (relative, number) if number else relative
            print("%s: %s" % (location, message))
            count += 1

    if count:
        print("%d style violation(s) in %d files checked" % (count, len(files)))
        return 1

    print("Code style OK (%d files checked)" % len(files))
    return 0


if __name__ == "__main__":
    sys.exit(main())
