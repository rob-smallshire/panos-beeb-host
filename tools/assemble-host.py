#!/usr/bin/env python3
"""Assemble the host's 6502 code with BeebAsm and write it as C, for the library and the tests to carry.

    uv run python tools/assemble-host.py [--check] [--project DIRPATH]

Each host/NAME.asm and tests/NAME.asm is assembled on its own, and each file it SAVEs, NAME.bin, becomes
NAME_code.c and NAME_code.h beside it: an array NAME_code of its bytes, NAME_CODE_LENGTH, and NAME_CODE_BASE, where
it was assembled to run. host/core.asm is assembled with BASE set to the core's address. The C files are
committed, so that building the library needs only PCC; run this after changing the 6502 code. --check fails if
any is out of date. --project does the same for another project built on this library, laid out as this one is.
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT_DIRPATH = Path(__file__).resolve().parent.parent
CORE_BASE = 0x0A00

# What the library needs to know about the core, besides its bytes
CORE_DEFINES = """#define BH_CORE_BASE CORE_CODE_BASE
#define BH_CORE_LENGTH CORE_CODE_LENGTH
#define BH_CORE_OLD_USERV 3        /* offset of the USERV that the core replaced */
#define BH_CORE_SIGNATURE 5        /* offset of 'B', 'H' and the version */
#define BH_CORE_VERSION {version}
#define bh_core_code core_code
"""


def core_version():
    """The VERSION that host/core.asm sets, which the core answers with"""
    match = re.search(r"^VERSION = (\d+)", (ROOT_DIRPATH / "host" / "core.asm").read_text(), re.MULTILINE)
    return int(match.group(1))


def assemble(asm_filepath):
    """{name: (bytes, base)} for each file the source SAVEs"""
    with tempfile.TemporaryDirectory() as work_dirname:
        result = subprocess.run(["beebasm", "-D", f"BASE={CORE_BASE}", "-v", "-i", str(asm_filepath)],
                                cwd=work_dirname, check=True, capture_output=True, text=True)
        outputs = {}
        for bin_filepath in sorted(Path(work_dirname).glob("*.bin")):
            # beebasm -v lists each SAVE as: Saving file 'NAME.bin'; the base is the first address it assembled
            outputs[bin_filepath.stem] = (bin_filepath.read_bytes(), base_of(result.stdout, bin_filepath.name))
        return outputs


def base_of(listing, filename):
    """The address of the first byte that the listing shows before it saves FILENAME"""
    end = listing.find(f"Saving file '{filename}'")
    match = re.search(r"^\s*([0-9A-F]{4})\s+[0-9A-F]{2}", listing[:end], re.MULTILINE)
    if not match:
        sys.exit(f"assemble-host: can't tell where {filename} starts")
    return int(match.group(1), 16)


def as_c(name, code, base, asm_relpath):
    macro = name.upper()
    rows = ["    " + ", ".join(f"0x{byte:02x}" for byte in code[start:start + 12]) + ","
            for start in range(0, len(code), 12)]
    note = f"/* Made by tools/assemble-host.py from {asm_relpath}: don't edit. */\n\n"
    source = (note + f'#include "{name}_code.h"\n\n'
              f"const unsigned char {name}_code[{len(code)}] = {{\n" + "\n".join(rows) + "\n};\n")
    header = (note + f"#ifndef {macro}_CODE_H\n#define {macro}_CODE_H\n\n"
              f"#define {macro}_CODE_BASE 0x{base:04x}\n"
              f"#define {macro}_CODE_LENGTH {len(code)}\n\n"
              f"extern const unsigned char {name}_code[{len(code)}];\n\n"
              + (CORE_DEFINES.format(version=core_version()) + "\n" if name == "core" else "") + "#endif\n")
    return source, header


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="fail if the C files are out of date")
    parser.add_argument("--project", type=Path, default=ROOT_DIRPATH, help="another project built on this library")
    arguments = parser.parse_args()

    project_dirpath = arguments.project.resolve()
    outputs = {}
    for asm_filepath in sorted([*project_dirpath.glob("host/*.asm"), *project_dirpath.glob("tests/*.asm")]):
        # The library's code goes in src/, a test's beside it
        out_dirpath = project_dirpath / "src" if asm_filepath.parent.name == "host" else asm_filepath.parent
        for name, (code, base) in assemble(asm_filepath).items():
            if name == "core" and code[5:7] != b"BH":
                sys.exit("assemble-host: the core has no signature at +5")
            source, header = as_c(name, code, base, asm_filepath.relative_to(project_dirpath))
            outputs[out_dirpath / f"{name}_code.c"] = source
            outputs[out_dirpath / f"{name}_code.h"] = header
            print(f"assemble-host: {name}: {len(code)} bytes at &{base:04X}")
    if arguments.check:
        stale = [path for path, text in outputs.items() if not path.exists() or path.read_text() != text]
        if stale:
            sys.exit("assemble-host: out of date: " + ", ".join(str(p.relative_to(project_dirpath)) for p in stale))
        return
    for path, text in outputs.items():
        path.write_text(text)


if __name__ == "__main__":
    main()
