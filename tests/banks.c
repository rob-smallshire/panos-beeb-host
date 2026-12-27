/* The banks: which are RAM, which hold ROMs, and whether writing and reading through the core reaches each RAM bank
 * on its own. Fills every free RAM bank, and the private RAM, with a pattern of its own, then reads them all back,
 * and checks that main memory's &8000 view, the ROM paged in, is as it was. Each bank is put back as it was found. */

#include <panos.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beebhost.h"

static int failures;

static void check(int good, const char *what) {
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    if (!good) {
        failures++;
    }
}

static long centiseconds(void) {
    unsigned char b[5];
    OSWord(1, b);
    return b[0] | (long)b[1] << 8 | (long)b[2] << 16;
}

#define PRIVATE 16          /* the private RAM's place in the arrays below */

static unsigned char buffer[0x4000];
static unsigned char before[256], after[256];

static void fill(int which, unsigned length) {
    unsigned i;
    for (i = 0; i < length; i++) {
        buffer[i] = (i * (which + 3) + which * 17 + (i >> 8)) & 0xff;
    }
}

static int matches(int which, unsigned length) {
    unsigned i;
    for (i = 0; i < length; i++) {
        if (buffer[i] != ((i * (which + 3) + which * 17 + (i >> 8)) & 0xff)) {
            return 0;
        }
    }
    return 1;
}

int main(void) {
    long banks, t0, t1;
    int bank, rom, x, y, carry, mos;
    int use[PRIVATE + 1];
    unsigned char *saved[PRIVATE + 1];
    unsigned length;
    char what[80];

    check(bh_open() == 0, "bh_open");
    check(bh_osbyte(0, 1, 0, &x, &y, &carry) == 0, "OSBYTE 0");
    mos = x;
    printf("     MOS version %d (2: B+; 3 or more: Master)\n", mos);

    check(bh_read(0x8000, before, sizeof before) == 0, "&8000 read, as paged in now");
    t0 = centiseconds();
    banks = bh_ram_banks();
    t1 = centiseconds();
    check(banks >= 0, "bh_ram_banks");
    printf("     surveyed in %ld cs; RAM banks:", t1 - t0);
    for (bank = 0; bank < 16; bank++) {
        if (banks & (1L << bank)) {
            printf(" %d", bank);
        }
    }
    printf("%s\n", banks & BH_PRIVATE_RAM ? "; private RAM" : "; no private RAM");
    check(bh_read(0x8000, after, sizeof after) == 0 && memcmp(before, after, sizeof before) == 0,
          "the survey left the bank paged in as it was");
    check(mos != 2 || (banks & BH_PRIVATE_RAM), "a B+ has private RAM");

    printf("     ROMs:");
    for (bank = 0; bank < 16; bank++) {
        rom = bh_bank_has_rom(bank);
        if (rom < 0) {
            check(0, "bh_bank_has_rom");
        }
        use[bank] = (banks & (1L << bank)) && rom == 0;
        if (rom > 0) {
            printf(" %d%s", bank, banks & (1L << bank) ? " (in RAM)" : "");
        }
    }
    printf("\n");
    use[PRIVATE] = (banks & BH_PRIVATE_RAM) != 0;

    for (bank = 0; bank <= PRIVATE; bank++) {
        if (!use[bank]) {
            continue;
        }
        length = bank == PRIVATE ? (mos == 2 ? 0x3000 : 0x1000) : 0x4000;
        saved[bank] = malloc(length);
        check(saved[bank] != NULL
              && bh_read_bank(bank == PRIVATE ? BH_BANK_PRIVATE : bank, 0x8000, saved[bank], length) == 0,
              "what it holds now kept");
        fill(bank, length);
        t0 = centiseconds();
        sprintf(what, "%s written", bank == PRIVATE ? "the private RAM" : "bank");
        check(bh_write_bank(bank == PRIVATE ? BH_BANK_PRIVATE : bank, 0x8000, buffer, length) == 0, what);
        t1 = centiseconds();
        printf("     %u bytes in %ld cs\n", length, t1 - t0);
    }
    for (bank = 0; bank <= PRIVATE; bank++) {
        if (!use[bank]) {
            continue;
        }
        length = bank == PRIVATE ? (mos == 2 ? 0x3000 : 0x1000) : 0x4000;
        memset(buffer, 0, length);
        check(bh_read_bank(bank == PRIVATE ? BH_BANK_PRIVATE : bank, 0x8000, buffer, length) == 0, "read back");
        if (bank == PRIVATE) {
            sprintf(what, "the private RAM holds its own pattern");
        } else {
            sprintf(what, "bank %d holds its own pattern", bank);
        }
        check(matches(bank, length), what);
    }
    check(bh_read(0x8000, after, sizeof after) == 0 && memcmp(before, after, sizeof before) == 0,
          "the bank paged in is as it was");
    for (bank = 0; bank <= PRIVATE; bank++) {
        if (use[bank]) {
            length = bank == PRIVATE ? (mos == 2 ? 0x3000 : 0x1000) : 0x4000;
            check(bh_write_bank(bank == PRIVATE ? BH_BANK_PRIVATE : bank, 0x8000, saved[bank], length) == 0,
                  "put back as it was");
        }
    }

    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
