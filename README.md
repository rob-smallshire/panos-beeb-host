# panos-beeb-host

A C library for Acorn Panos programs, on the BBC Micro's 32016 Second Processor, that puts 6502 code and data in
the BBC Micro host and calls it. A Panos program can then give the host's 6502 work of its own, such as drawing,
sound, or a faster way across the Tube than the operating system's calls.

The library installs a small core of 6502 code in the host. The core answers OSWORD &E0 to &E4 through the host's
USERV, and passes any other user OSWORD on to whatever handled it before. Through the core the library:

- reads and writes host memory, 124 bytes a call: about 27 KB/s at 6 MHz;
- calls 6502 routines in the host with up to 124 bytes of parameters each way;
- runs OSBYTE on the host itself, without the second processor's own answers.

It puts USERV back when the program ends.

```c
#include "beebhost.h"

bh_open();                                   /* install the core */
bh_osbyte(0x83, 0, 0, &x, &y, NULL);         /* the host's OSHWM: free memory starts there */
bh_write(0x2500, code, sizeof code);         /* put a routine there */
bh_call(0x2500, parameters, 8, 2);           /* and call it */
```

Link with `link NAME bh,PanosLib:pcc,panos,c,pas`. The interface is in [include/beebhost.h](include/beebhost.h).

This is early work. Next: a survey of what host memory is free (main memory, shadow RAM, the B+'s private RAM and
sideways RAM banks), allocating it, faster transfers, and a MicroPython module on top. The library is being shaped
by a demonstration: sprites drawn by 6502 code in the host, moved by a MicroPython program on the 32016.

## What is where

| | |
|---|---|
| `include/beebhost.h` | the interface |
| `src/` | the library; `core_code.c` is the 6502 core as data, made from `host/core.asm` |
| `host/` | the 6502 code, for BeebAsm |
| `tests/` | test programs, run on emulated Panos |
| `tools/assemble-host.py` | assembles `host/` with BeebAsm and writes it as C (`--check` fails if out of date) |
| `tools/panos-run.py` | compiles the library and tests with PCC, then links and runs each test on emulated Panos |
| `tools/fetch-pcc.sh` | downloads a release of PCC into `tools/pcc` |

## Building and testing

You need [PCC for Panos](https://github.com/rob-smallshire/panos-pcc-ns32k) (`tools/fetch-pcc.sh` fetches it),
[uv](https://docs.astral.sh/uv/) for Beebium, and [BeebAsm](https://github.com/stardot/beebasm) only to change the
6502 code.

```sh
uv sync
uv run python tools/panos-run.py           # every test, in emulation
uv run python tools/assemble-host.py       # after changing host/*.asm
```

## Licence

MIT: see [LICENSE](LICENSE).
