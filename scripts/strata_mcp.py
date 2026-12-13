#!/usr/bin/env python3
"""Serves the Strata editor to an AI agent through the Model Context Protocol.

Usage: python scripts/strata_mcp.py [--window] [--dry-run] [options of the editor]

Runs StrataEditor --mcp, which reads the messages of the agent from the standard input and
writes its responses to the standard output, one JSON-RPC message a line. Claude Code starts
this script through .mcp.json at the root of the repository, and ends the editor with the
session, whatever the editor has not saved by then.

The editor is the executable that the environment variable STRATA_EDITOR names, or else the
StrataEditor below build/bin/<configuration>/ that was built last. It runs headless unless
--window asks for its window, which the user can watch and use meanwhile. The other
arguments go to the editor, such as --project Game.stproj. --dry-run prints the command line
of that editor as a JSON array instead of running it.

Windows does not let a build replace a program that runs. An editor of the build therefore
runs as a copy next to it there, StrataEditor-mcp-<time of the build>.exe, and the build can
link the editor again while a session uses it. The session keeps the editor it started
with until its server is started again, with /mcp in Claude Code. An editor that
STRATA_EDITOR names runs where it is.

Exits with the exit code of the editor, or with 2 when there is no editor to run.
"""

import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

BUILD_DIRECTORY = Path(__file__).resolve().parent.parent / "build"
EDITOR_NAME = "StrataEditor.exe" if os.name == "nt" else "StrataEditor"
COPY_PREFIX = "StrataEditor-mcp-"


def find_editor():
    """Returns the path of the editor to run, and whether it is one of the build rather than
    one that the environment names. Raises LookupError, which says why, when there is none."""
    named = os.environ.get("STRATA_EDITOR")
    if named:
        if not Path(named).is_file():
            raise LookupError(f"STRATA_EDITOR names '{named}', which is no file.")
        return Path(named), False

    built = [path for path in (BUILD_DIRECTORY / "bin").glob("*/" + EDITOR_NAME) if path.is_file()]
    if not built:
        raise LookupError(
            f"No editor has been built below '{BUILD_DIRECTORY / 'bin'}': build the target StrataEditor, "
            "or have STRATA_EDITOR name the editor to run."
        )
    return max(built, key=lambda path: path.stat().st_mtime), True


def copy_for_session(editor):
    """Returns a copy of an editor next to it, where it finds what the editor runs with, for
    a session to run in its place. The copies of other builds are removed, but for those that
    sessions still run. Raises OSError when the editor cannot be copied."""
    copy = editor.with_name(f"{COPY_PREFIX}{editor.stat().st_mtime_ns:x}{editor.suffix}")
    for other in editor.parent.glob(COPY_PREFIX + "*"):
        # What begins with the name of the copy is the copy, or one that another session is
        # making of the same build.
        if not other.name.startswith(copy.name):
            try:
                other.unlink()
            except OSError:
                pass

    if not copy.is_file():
        # Under another name first: a copy that has its name is a whole one.
        partial = copy.with_name(f"{copy.name}.{os.getpid()}.tmp")
        try:
            shutil.copyfile(editor, partial)
            os.replace(partial, copy)
        except OSError:
            partial.unlink(missing_ok=True)
            # Another session may have made the same copy meanwhile, which it runs.
            if not copy.is_file():
                raise
    return copy


def run(command):
    """Runs the editor with the standard input and output of this process, and returns its
    exit code."""
    if os.name != "nt":
        # The editor takes the place of this process.
        os.execv(command[0], command)

    # Windows has no such thing: this process waits for the editor, which it gives its
    # standard streams by name. Left to inherit them, only a console program would: the
    # editor of the configuration Dist is none, would read the end of its input at once and
    # close without a word. Ctrl+C reaches the editor as well, whose exit code is the one to
    # give back.
    process = subprocess.Popen(command, stdin=sys.stdin, stdout=sys.stdout, stderr=sys.stderr)
    while True:
        try:
            return process.wait()
        except KeyboardInterrupt:
            continue


def main(arguments):
    headless = True
    dry_run = False
    passed = []
    for argument in arguments:
        if argument == "--window":
            headless = False
        elif argument == "--dry-run":
            dry_run = True
        else:
            passed.append(argument)

    try:
        editor, built = find_editor()
    except LookupError as error:
        print(f"strata_mcp: {error}", file=sys.stderr)
        return 2

    options = ["--mcp"] + (["--headless"] if headless else []) + passed
    if dry_run:
        print(json.dumps([str(editor)] + options))
        return 0

    if built and os.name == "nt":
        try:
            editor = copy_for_session(editor)
        except OSError as error:
            print(
                f"strata_mcp: The editor '{editor}' runs where it is, and cannot be built again meanwhile: "
                f"it could not be copied: {error}",
                file=sys.stderr,
            )

    try:
        return run([str(editor)] + options)
    except OSError as error:
        print(f"strata_mcp: The editor '{editor}' could not be started: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
