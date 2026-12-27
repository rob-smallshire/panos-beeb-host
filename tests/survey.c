/* A survey of the host under Panos, to plan where host code and data can go: HIMEM in the modes a game would use,
 * and which bytes of zero page and the low pages change while Panos talks to the host. Prints what it finds;
 * the checks are only that the calls work. */

#include <panos.h>
#include <stdio.h>

#include "beebhost.h"

static int failures;

static void check(int good, const char *what) {
    printf("%s %s\n", good ? "ok  " : "FAIL", what);
    if (!good) {
        failures++;
    }
}

static unsigned char before[0x1000], after[0x1000];

/* Which bytes of each page from &0000 to &0FFF differ, as ranges */
static void report_changes(void) {
    unsigned page, i, start;
    for (page = 0; page < 0x10; page++) {
        unsigned changed = 0, nonzero = 0;
        for (i = 0; i < 256; i++) {
            changed += before[page * 256 + i] != after[page * 256 + i];
            nonzero += after[page * 256 + i] != 0;
        }
        printf("     page &%02X: %3u bytes not zero, %3u changed", page, nonzero, changed);
        if (changed && page != 1) {
            printf(":");
            for (i = 0; i < 256; i++) {
                if (before[page * 256 + i] != after[page * 256 + i]) {
                    start = i;
                    while (i + 1 < 256 && before[page * 256 + i + 1] != after[page * 256 + i + 1]) {
                        i++;
                    }
                    if (start == i) {
                        printf(" &%02X", start);
                    } else {
                        printf(" &%02X-&%02X", start, i);
                    }
                }
            }
        }
        printf("\n");
    }
}

int main(void) {
    int x, y, carry;
    FILE *file;
    unsigned mode;

    check(bh_open() == 0, "bh_open");

    check(bh_osbyte(0x87, 0, 0, &x, &y, &carry) == 0, "OSBYTE &87: the mode");
    mode = y;
    printf("     mode %u\n", mode);
    check(bh_osbyte(0x83, 0, 0, &x, &y, &carry) == 0, "OSBYTE &83: OSHWM");
    printf("     OSHWM &%04X\n", x | y << 8);
    check(bh_osbyte(0x84, 0, 0, &x, &y, &carry) == 0, "OSBYTE &84: HIMEM now");
    printf("     HIMEM &%04X\n", x | y << 8);
    check(bh_osbyte(0x85, 1, 0, &x, &y, &carry) == 0, "OSBYTE &85: HIMEM for MODE 1");
    printf("     HIMEM for MODE 1: &%04X\n", x | y << 8);
    check(bh_osbyte(0x85, 129, 0, &x, &y, &carry) == 0, "OSBYTE &85: HIMEM for MODE 129 (shadow)");
    printf("     HIMEM for MODE 129: &%04X\n", x | y << 8);
    /* OSBYTE &EF: the B+'s shadow state; OSBYTE &FB: the paged ROM select */
    check(bh_osbyte(0xEF, 0, 0xFF, &x, &y, &carry) == 0, "OSBYTE &EF: shadow state");
    printf("     OSBYTE &EF gives X &%02X Y &%02X\n", x, y);
    check(bh_osbyte(0xFC, 0, 0xFF, &x, &y, &carry) == 0, "OSBYTE &FC: the current language ROM");
    printf("     OSBYTE &FC gives X &%02X\n", x);
    check(bh_osbyte(0xBB, 0, 0xFF, &x, &y, &carry) == 0, "OSBYTE &BB: the BASIC ROM");
    printf("     OSBYTE &BB gives X &%02X\n", x);

    check(bh_read(0, before, sizeof before) == 0, "read &0000-&0FFF");
    /* Some ordinary Panos traffic: a file written and read, and screen output */
    file = fopen("survey-tmp", "w");
    if (file) {
        fputs("hello\n", file);
        fclose(file);
    }
    file = fopen("survey-tmp", "r");
    if (file) {
        char line[16];
        fgets(line, sizeof line, file);
        fclose(file);
    }
    remove("survey-tmp");
    printf("     (a file written, read and deleted)\n");
    check(bh_read(0, after, sizeof after) == 0, "read &0000-&0FFF again");
    report_changes();

    bh_close();
    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
