/* Made by tools/assemble-host.py from host/core.asm: don't edit. */

#ifndef CORE_CODE_H
#define CORE_CODE_H

#define CORE_CODE_BASE 0x0a00
#define CORE_CODE_LENGTH 193

extern const unsigned char core_code[193];

#define BH_CORE_BASE CORE_CODE_BASE
#define BH_CORE_LENGTH CORE_CODE_LENGTH
#define BH_CORE_OLD_USERV 3        /* offset of the USERV that the core replaced */
#define BH_CORE_SIGNATURE 5        /* offset of 'B', 'H' and the version */
#define BH_CORE_VERSION 1
#define bh_core_code core_code

#endif
