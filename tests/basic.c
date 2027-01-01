/* The library's basic calls, against the host: install, OSBYTE, write and read, call and run, close and reopen. Prints a
 * line for each check, "ok" or "FAIL", and the speeds. */

#include <panos.h>
#include <stdio.h>
#include <string.h>

#include "beebhost.h"
#include "sum_code.c"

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

static unsigned char out[4096], in[4096];

int main(void) {
    unsigned old_userv, oshwm, himem, i, sum;
    int x, y, carry, status;
    long t0, t1;
    unsigned char parameters[BH_CALL_MAX];

    old_userv = bh_peek(0x200) | bh_peek(0x201) << 8;
    printf("USERV was &%04X\n", old_userv);

    t0 = centiseconds();
    status = bh_open();
    t1 = centiseconds();
    check(status == 0, "bh_open");
    printf("     installing took %ld cs\n", t1 - t0);
    check((bh_peek(0x200) | bh_peek(0x201) << 8) == 0x0A00, "USERV points at the core");

    check(bh_osbyte(0x83, 0, 0, &x, &y, &carry) == 0, "OSBYTE &83 in the host");
    oshwm = x | y << 8;
    check(bh_osbyte(0x84, 0, 0, &x, &y, &carry) == 0, "OSBYTE &84 in the host");
    himem = x | y << 8;
    printf("     host OSHWM &%04X, HIMEM &%04X\n", oshwm, himem);
    check(oshwm >= 0x0E00 && oshwm < himem && himem <= 0x8000, "OSHWM is below HIMEM");

    for (i = 0; i < sizeof out; i++) {
        out[i] = (i * 7 + 3) & 0xff;
    }
    t0 = centiseconds();
    status = bh_write(oshwm, out, sizeof out);
    t1 = centiseconds();
    check(status == 0, "bh_write 4 KB at OSHWM");
    printf("     4096 bytes written in %ld cs\n", t1 - t0);
    t0 = centiseconds();
    status = bh_read(oshwm, in, sizeof in);
    t1 = centiseconds();
    check(status == 0, "bh_read 4 KB");
    printf("     4096 bytes read in %ld cs\n", t1 - t0);
    check(memcmp(out, in, sizeof out) == 0, "what was read is what was written");
    check(bh_peek(oshwm + 1000) == out[1000], "bh_peek agrees");

    check(bh_write(oshwm + 0x1000, sum_code, SUM_CODE_LENGTH) == 0, "the sum routine written");
    sum = 0;
    for (i = 0; i < BH_CALL_MAX; i++) {
        parameters[i] = i;
        sum += i;
    }
    check(bh_call(oshwm + 0x1000, parameters, BH_CALL_MAX, 2) == 0, "bh_call");
    check((parameters[0] | parameters[1] << 8) == sum, "the routine's sum of its parameters");
    printf("     sum %u, expected %u\n", parameters[0] | parameters[1] << 8, sum);
    check(bh_call(oshwm + 0x1000, parameters, BH_CALL_MAX, 2) == 0, "a call of BH_CALL_MAX bytes");
    check(bh_call(oshwm + 0x1000, parameters, BH_CALL_MAX + 1, 2) == BH_ELENGTH, "too long a call is refused");

    /* LDY #2+7: LDA #&5A: STA (&70),Y: RTS, run in the block at +2, leaves &5A just after its 7 bytes */
    {
        static const unsigned char code[] = { 0xa0, 0x09, 0xa9, 0x5a, 0x91, 0x70, 0x60 };
        unsigned char result[1] = { 0 };
        check(bh_run(code, sizeof code, result, 1) == 0 && result[0] == 0x5a, "bh_run: code run in the block");
        check(bh_run(code, sizeof code, result, BH_RUN_MAX) == BH_ELENGTH, "too long a run is refused");
    }

    bh_close();
    check((bh_peek(0x200) | bh_peek(0x201) << 8) == old_userv, "bh_close puts USERV back");
    t0 = centiseconds();
    status = bh_open();
    t1 = centiseconds();
    check(status == 0, "bh_open again, with the core still in the host");
    printf("     reopening took %ld cs\n", t1 - t0);
    check(bh_read(oshwm, in, 16) == 0 && memcmp(out, in, 16) == 0, "it works after reopening");

    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
