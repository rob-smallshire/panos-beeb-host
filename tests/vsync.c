/* The vertical sync hook: a routine that counts, called at each vertical sync from main memory, then from the B+'s
 * private RAM, then not at all. Prints a line for each check, "ok" or "FAIL". */

#include <panos.h>
#include <stdio.h>

#include "beebhost.h"

#define EVNTV 0x0220
#define COUNT 0x8E          /* the count, in the user's zero page */

/* INC &8E: BNE done: INC &8F: .done RTS, which works at any address */
static const unsigned char count_code[] = { 0xE6, COUNT, 0xD0, 0x02, 0xE6, COUNT + 1, 0x60 };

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

/* How many times the routine is called in a second */
static int count_for_a_second(void) {
    long t0;
    bh_poke(COUNT, 0);
    bh_poke(COUNT + 1, 0);
    t0 = centiseconds();
    while (centiseconds() < t0 + 100) {
    }
    return bh_peek(COUNT) | bh_peek(COUNT + 1) << 8;
}

int main(void) {
    unsigned old_evntv;
    int count;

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

    bh_vsync_stop();
    check((bh_peek(EVNTV) | bh_peek(EVNTV + 1) << 8) == old_evntv, "bh_vsync_stop puts EVNTV back");
    count = count_for_a_second();
    check(count == 0, "and the routine is called no more");

    printf("ok: %d failures\n", failures);
    return failures != 0;
}
