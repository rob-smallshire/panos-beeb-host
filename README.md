# panos-beeb-host

A C library for Acorn Panos programs, on the BBC Micro's 32016 Second Processor, that puts 6502 code and data in
the BBC Micro host and calls it. A Panos program can then give the host's 6502 work of its own, such as drawing,
sound, or a faster way across the Tube than the operating system's calls.

The library installs a small core of 6502 code in the host, in page &0A. The core answers OSWORD &E0 to &E5
through the host's USERV, and passes any other user OSWORD on to whatever handled it before. Through the core the
library:

- reads and writes host memory, 73 bytes a call: about 24 KB/s at 6 MHz;
- does the same in a sideways RAM bank, or the private RAM of the B+, paged in for the call and out after;
- calls 6502 routines in the host, in main memory or in a bank, with up to 73 bytes of parameters each way (the block must keep clear of the
  stack in page 1: see `BH_CALL_MAX` in [include/beebhost.h](include/beebhost.h));
- runs short routines sent with the call itself, without putting them anywhere in the host;
- finds which banks are RAM, and which hold ROMs;
- runs OSBYTE on the host itself, without the second processor's own answers;
- calls a routine in the host at each vertical sync, 50 times a second, from main memory or a bank, and another
  before it from another bank (a sideways RAM bank's, say, before the private RAM's).

It puts USERV, and the event vector, back when the program ends.

```c
#include "beebhost.h"

bh_open();                                   /* install the core */
bh_osbyte(0x83, 0, 0, &x, &y, NULL);         /* the host's OSHWM: free memory starts there */
bh_write(0x2500, code, sizeof code);         /* put a routine there */
bh_call(0x2500, parameters, 8, 2);           /* and call it */

if (bh_ram_banks() & BH_PRIVATE_RAM) {       /* a B+: 12 KB of private RAM at &8000-&AFFF */
    bh_write_bank(BH_BANK_PRIVATE, 0xA000, more_code, sizeof more_code);
    bh_call_bank(BH_BANK_PRIVATE, 0xA000, parameters, 8, 0);
    bh_vsync_start(BH_BANK_PRIVATE, 0xA000);  /* and call it at each vertical sync */
}
```

Link on Panos with `link NAME bh,PanosLib:pcc,panos,c,pas`, or on the machine you compile on with PCC 0.6.0's
`panos-pcc --link NAME.aof -l bh.lib`, which needs Acorn's libraries (see `panos-pcc --help`). The interface is in [include/beebhost.h](include/beebhost.h).

This is early work, tested in emulation on a B+, a B+ 128K, a Master 128 and a Model B with the Integra-B, and on a
real Master 128 as part of Class Warfare. Next: allocating host memory, faster
transfers, and other models of BBC Micro. [Class Warfare](https://github.com/rob-smallshire/class-warfare), a game
whose sprites are drawn by the host while MicroPython on the 32016 runs the game, is built on it.

## What is where

| | |
|---|---|
| `include/beebhost.h` | the interface |
| `src/` | the library; `core_code.c` is the 6502 core as data, made from `host/core.asm` |
| `host/` | the 6502 code, for BeebAsm |
| `tests/` | test programs, run on emulated Panos |
| `tools/assemble-host.py` | assembles `host/` with BeebAsm and writes it as C (`--check` fails if out of date) |
| `tools/panos-run.py` | compiles the library and tests with PCC, links each with `panos-pcc --link`, and runs it on emulated Panos |
| `tools/fetch-pcc.sh` | downloads a release of PCC into `tools/pcc` |

Both tools take `--project DIRPATH`, to do the same for another project built on the library and laid out as this
one is, with its own `host`, `include`, `src` and `tests`: its `src` joins the library's in the tests' links.

## Building and testing

You need [PCC for Panos](https://github.com/rob-smallshire/panos-pcc-ns32k) (`tools/fetch-pcc.sh` fetches it),
[uv](https://docs.astral.sh/uv/) for Beebium, and [BeebAsm](https://github.com/stardot/beebasm) only to change the
6502 code.

```sh
uv sync
uv run python tools/panos-run.py           # every test, in emulation, on a B+
uv run python tools/panos-run.py --model model-b-plus-128k    # on a B+ 128K, with sideways RAM
uv run python tools/assemble-host.py       # after changing host/*.asm
```

## Licence

MIT: see [LICENSE](LICENSE).
