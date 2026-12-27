/* Made by tools/assemble-host.py from host/core.asm: don't edit. */

#ifndef BH_CORE_CODE_H
#define BH_CORE_CODE_H

#define BH_CORE_BASE 0x0a00        /* where the core is assembled to run */
#define BH_CORE_LENGTH 193
#define BH_CORE_OLD_USERV 3        /* offset of the USERV that the core replaced */
#define BH_CORE_SIGNATURE 5        /* offset of 'B', 'H' and the version */
#define BH_CORE_VERSION 1

extern const unsigned char bh_core_code[193];

#endif
