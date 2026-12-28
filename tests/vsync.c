/* The vertical sync hook: a routine that counts, called at each vertical sync from main memory, then from the B+'s
 * private RAM; another before it, from main memory, then from a sideways RAM bank while the first is in private RAM;
 * then neither. Prints a line for each check, "ok" or "FAIL". */

#include <panos.h>
#include <stdio.h>

#include "beebhost.h"

#define EVNTV 0x0220
#define COUNT 0x8E          /* the count, in the user's zero page */
#define FIRST_COUNT 0x8C    /* the first routine's */

/* INC &8E: BNE done: INC &8F: .done RTS, which works at any address */
static const unsigned char count_code[] = { 0xE6, COUNT, 0xD0, 0x02, 0xE6, COUNT + 1, 0x60 };
/* The same, counting at &8C: the first routine */
static const unsigned char first_code[] = { 0xE6, FIRST_COUNT, 0xD0, 0x02, 0xE6, FIRST_COUNT + 1, 0x60 };

static int failures;

static void check(int good, const char *what) {
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    if (!good) {
        failures++;
    }
}

/* The host's clock, in centiseconds */
static long centiseconds(void) {
    unsigned char b[5];
    OSWord(1, b);
    return b[0] | (long)b[1] << 8 | (long)b[2] << 16;
}

static int first_count;

/* How many times the routine is called in a second; and the first routine, into first_count */
static int count_for_a_second(void) {
    long t0;
    bh_poke(COUNT, 0);
    bh_poke(COUNT + 1, 0);
    bh_poke(FIRST_COUNT, 0);
    bh_poke(FIRST_COUNT + 1, 0);
    t0 = centiseconds();
    while (centiseconds() < t0 + 100) {
    }
    first_count = bh_peek(FIRST_COUNT) | bh_peek(FIRST_COUNT + 1) << 8;
    return bh_peek(COUNT) | bh_peek(COUNT + 1) << 8;
}

/* The highest sideways bank that is RAM and holds no ROM, or -1 */
static int free_bank(void) {
    long banks = bh_ram_banks();
    int bank;
    for (bank = 15; bank >= 0 && banks >= 0; bank--) {
        if ((banks & (1L << bank)) && bh_bank_has_rom(bank) == 0) {
            return bank;
        }
    }
    return -1;
}

int main(void) {
    unsigned old_evntv;
    int count, bank;

    check(bh_open() == 0, "bh_open");
    old_evntv = bh_peek(EVNTV) | bh_peek(EVNTV + 1) << 8;

    check(bh_write(0x1000, count_code, sizeof count_code) == 0, "the routine at &1000");
    check(bh_vsync_start(BH_BANK_NONE, 0x1000) == 0, "bh_vsync_start in main memory");
    count = count_for_a_second();
    printf("     %d calls in a second\n", count);
    check(count >= 48 && count <= 52, "called 50 times a second");

    if (bh_ram_banks() & BH_PRIVATE_RAM) {
        check(bh_write_bank(BH_BANK_PRIVATE, 0xA000, count_code, sizeof count_code) == 0,
              "the routine at &A000 in private RAM");
        check(bh_vsync_start(BH_BANK_PRIVATE, 0xA000) == 0, "bh_vsync_start in private RAM");
        count = count_for_a_second();
        printf("     %d calls in a second\n", count);
        check(count >= 48 && count <= 52, "called 50 times a second");
    }

    check(bh_write(0x1010, first_code, sizeof first_code) == 0, "the first routine at &1010");
    check(bh_vsync_first(BH_BANK_NONE, 0x1010) == 0, "bh_vsync_first in main memory");
    count = count_for_a_second();
    printf("     %d and %d calls in a second\n", first_count, count);
    check(first_count >= 48 && first_count <= 52 && count >= 48 && count <= 52, "both called 50 times a second");

    bank = free_bank();
    if (bank >= 0 && (bh_ram_banks() & BH_PRIVATE_RAM)) {
        printf("     sideways RAM bank %d\n", bank);
        check(bh_write_bank(bank, 0x8000, first_code, sizeof first_code) == 0, "the first routine at &8000 in it");
        check(bh_vsync_first(bank, 0x8000) == 0, "bh_vsync_first in a sideways bank, the other in private RAM");
        count = count_for_a_second();
        printf("     %d and %d calls in a second\n", first_count, count);
        check(first_count >= 48 && first_count <= 52 && count >= 48 && count <= 52, "both called 50 times a second");
    }
    check(bh_vsync_first(BH_BANK_NONE, 0) == 0, "bh_vsync_first(0): nothing first");
    count = count_for_a_second();
    check(first_count == 0 && count >= 48 && count <= 52, "the first no more, the other still");

    bh_vsync_stop();
    check((bh_peek(EVNTV) | bh_peek(EVNTV + 1) << 8) == old_evntv, "bh_vsync_stop puts EVNTV back");
    count = count_for_a_second();
    check(count == 0, "and the routine is called no more");
    check(bh_vsync_first(BH_BANK_NONE, 0x1010) == BH_ENOTSTARTED, "bh_vsync_first refused when stopped");

    printf("ok: %d failures\n", failures);
    return failures != 0;
}
