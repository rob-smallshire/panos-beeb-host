/* Probe: is the B+'s private RAM free under Panos, and does code running from &A000 in it reach the shadow screen?
 *
 * In shadow MODE 129 the screen is in shadow RAM, and main memory from &3000 to &7FFF is free. The CPU sees the
 * shadow RAM there only while it runs certain code: the MOS's VDU code, and, it is said, code in the top 4 KB of
 * the private RAM. This writes one pattern to &3000 from main memory and another from &A000, then reads &3000 back
 * both ways. The first row of the screen should show the second pattern. */

#include <panos.h>
#include <stdio.h>
#include <string.h>

#include "beebhost.h"
#include "shadow_private_code.c"

#define WRITE_SHADOW (SHADOW_PRIVATE_CODE_BASE + 0)
#define READ_SHADOW (SHADOW_PRIVATE_CODE_BASE + 3)

static int failures;

static void check(int good, const char *what) {
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    if (!good) {
        failures++;
    }
}

static int all(const unsigned char *bytes, unsigned length, int value) {
    unsigned i;
    for (i = 0; i < length; i++) {
        if (bytes[i] != value) {
            return 0;
        }
    }
    return 1;
}

static unsigned char private_ram[0x3000];

int main(void) {
    unsigned char p[BH_CALL_MAX];
    unsigned page, i, count;
    int x, y, carry;
    FILE *vdu;

    check(bh_open() == 0, "bh_open");

    check(bh_read_bank(BH_BANK_PRIVATE, 0x8000, private_ram, sizeof private_ram) == 0, "the private RAM read");
    printf("     bytes not zero in each page of the private RAM, &80 to &AF:\n");
    for (page = 0; page < 48; page++) {
        count = 0;
        for (i = 0; i < 256; i++) {
            count += private_ram[page * 256 + i] != 0;
        }
        printf("%s%3u", page % 16 == 0 ? "     " : " ", count);
        if (page % 16 == 15) {
            printf("\n");
        }
    }
    if (!all(private_ram + 0x2000, 256, 0)) {
        printf("     page &A0 holds something: not writing there\n");
        printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
        return failures != 0;
    }

    vdu = fopen("rawvdu:", "w");
    check(vdu != NULL, "rawvdu: open");
    fputc(22, vdu);
    fputc(129, vdu);
    fflush(vdu);
    check(bh_osbyte(0x87, 0, 0, &x, &y, &carry) == 0, "OSBYTE &87");
    printf("     mode %d after VDU 22,129\n", y);
    check(bh_osbyte(0x84, 0, 0, &x, &y, &carry) == 0, "OSBYTE &84");
    printf("     HIMEM &%04X\n", x | y << 8);

    check(bh_write_bank(BH_BANK_PRIVATE, SHADOW_PRIVATE_CODE_BASE, shadow_private_code, SHADOW_PRIVATE_CODE_LENGTH) == 0,
          "the private code written to &A000");

    memset(private_ram, 0xAA, 256);
    check(bh_write(0x3000, private_ram, 256) == 0, "&AA written at &3000-&30FF by the core, in main memory");
    p[0] = 0x55;
    check(bh_call_bank(BH_BANK_PRIVATE, WRITE_SHADOW, p, 1, 0) == 0, "&55 written at &3000 from &A000");

    check(bh_read(0x3000, p, 64) == 0, "read &3000 by the core, in main memory");
    printf("     through the core: &%02X &%02X ... &%02X\n", p[0], p[1], p[63]);
    check(all(p, 64, 0xAA), "main memory's &3000 holds &AA");
    check(bh_call_bank(BH_BANK_PRIVATE, READ_SHADOW, p, 0, 64) == 0, "read &3000 from &A000");
    printf("     from &A000: &%02X &%02X ... &%02X\n", p[0], p[1], p[63]);
    check(all(p, 64, 0x55), "code at &A000 sees the shadow screen's &55");
    printf("     by OSWORD 5: &%02X\n", bh_peek(0x3000));

    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
