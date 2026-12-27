#!/usr/bin/env python3
"""Assemble the host's 6502 code with BeebAsm and write it as C, for the library to carry.

    uv run python tools/assemble-host.py [--check]

Writes src/core_code.c and src/core_code.h from host/core.asm. They are committed, so that building the library
needs only PCC; run this after changing the 6502 code. --check fails if they are out of date.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT_DIRPATH = Path(__file__).resolve().parent.parent
CORE_BASE = 0x0A00


def assemble(asm_filepath, base):
    with tempfile.TemporaryDirectory() as work_dirname:
        subprocess.run(["beebasm", "-D", f"BASE={base}", "-i", str(asm_filepath)], cwd=work_dirname, check=True,
                       capture_output=True)
        return (Path(work_dirname) / "core.bin").read_bytes()


def as_c(code, base):
    rows = []
    for start in range(0, len(code), 12):
        rows.append("    " + ", ".join(f"0x{byte:02x}" for byte in code[start:start + 12]) + ",")
    source = (
        "/* Made by tools/assemble-host.py from host/core.asm: don't edit. */\n\n"
        '#include "core_code.h"\n\n'
        f"const unsigned char bh_core_code[{len(code)}] = {{\n" + "\n".join(rows) + "\n};\n"
    )
    header = (
        "/* Made by tools/assemble-host.py from host/core.asm: don't edit. */\n\n"
        "#ifndef BH_CORE_CODE_H\n#define BH_CORE_CODE_H\n\n"
        f"#define BH_CORE_BASE 0x{base:04x}        /* where the core is assembled to run */\n"
        f"#define BH_CORE_LENGTH {len(code)}\n"
        "#define BH_CORE_OLD_USERV 3        /* offset of the USERV that the core replaced */\n"
        "#define BH_CORE_SIGNATURE 5        /* offset of 'B', 'H' and the version */\n"
        "#define BH_CORE_VERSION 1\n\n"
        f"extern const unsigned char bh_core_code[{len(code)}];\n\n"
        "#endif\n"
    )
    return source, header


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="fail if the C files are out of date")
    arguments = parser.parse_args()

    code = assemble(ROOT_DIRPATH / "host" / "core.asm", CORE_BASE)
    if code[5:7] != b"BH":
        sys.exit("assemble-host: the core has no signature at +5")
    source, header = as_c(code, CORE_BASE)
    outputs = {ROOT_DIRPATH / "src" / "core_code.c": source, ROOT_DIRPATH / "src" / "core_code.h": header}
    if arguments.check:
        stale = [path for path, text in outputs.items() if not path.exists() or path.read_text() != text]
        if stale:
            sys.exit("assemble-host: out of date: " + ", ".join(str(p.relative_to(ROOT_DIRPATH)) for p in stale))
        return
    for path, text in outputs.items():
        path.write_text(text)
    print(f"assemble-host: the core is {len(code)} bytes at &{CORE_BASE:04X}")


if __name__ == "__main__":
    main()
