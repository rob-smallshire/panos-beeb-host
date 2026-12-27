/* Sprites: eight tanks, from Don't Dither!, driving in circles over stripes of the four colours on the shadow MODE 1
 * screen, drawn by the host. Times frames racing the beam, and without; then hides the tanks and checks that the
 * screen is exactly as it was before them. Leaves them on the screen, for the picture. */

#include <panos.h>
#include <stdio.h>
#include <string.h>

#include "beebsprites.h"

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

/* Don't Dither!'s tank (sprites/tank.spr there), facing east and north-east */
static const char *const east[BS_SIZE] = {
    ".ooooooooo..",
    ".oopopopoo..",
    ".opppppppo..",
    ".oppoooppo..",
    ".opopppoooo.",
    ".opopppppppo",
    ".opopppoooo.",
    ".oppoooppo..",
    ".opppppppo..",
    ".oopopopoo..",
    ".ooooooooo..",
    "............",
};
static const char *const north_east[BS_SIZE] = {
    ".....oo...oo",
    "....oooo.opo",
    "...oopppopo.",
    "..oooppopo..",
    ".ooppoopopo.",
    "ooopoppoppoo",
    "opppoppoppoo",
    ".opppoopooo.",
    "..opppppoo..",
    "...oppooo...",
    "....opoo....",
    ".....oo.....",
};

/* 24 * cos and 24 * sin of k/32 of a turn */
static const int circle_cos[32] = {
    24, 24, 22, 20, 17, 13, 9, 5, 0, -5, -9, -13, -17, -20, -22, -24,
    -24, -24, -22, -20, -17, -13, -9, -5, 0, 5, 9, 13, 17, 20, 22, 24,
};
static const int circle_sin[32] = {
    0, 5, 9, 13, 17, 20, 22, 24, 24, 24, 22, 20, 17, 13, 9, 5,
    0, -5, -9, -13, -17, -20, -22, -24, -24, -24, -22, -20, -17, -13, -9, -5,
};

#define TANKS 8
#define ARENA_LINES 224     /* above a text window of the bottom 4 rows */
#define ARENA_START 0x3000  /* its screen memory, with the screen unscrolled: 28 rows of 640 bytes */
#define ARENA_END (0x3000 + 28 * 640)

static FILE *vdu;

static void vdu_word(int value) {
    fputc(value & 0xff, vdu);
    fputc((value >> 8) & 0xff, vdu);
}

/* Stripes of the four colours, 80 pixels each, over the arena; text below */
static void draw_arena(void) {
    int stripe;
    fputc(22, vdu);
    fputc(129, vdu);
    for (stripe = 0; stripe < 4; stripe++) {
        fputc(18, vdu);                         /* GCOL 0, 128 + stripe */
        fputc(0, vdu);
        fputc(128 + stripe, vdu);
        fputc(24, vdu);                         /* a graphics window over the stripe... */
        vdu_word(stripe * 320);
        vdu_word(1024 - ARENA_LINES * 4);
        vdu_word(stripe * 320 + 319);
        vdu_word(1023);
        fputc(16, vdu);                         /* ...cleared to its colour */
    }
    fputc(28, vdu);                             /* the text window: rows 28 to 31 */
    fputc(0, vdu);
    fputc(31, vdu);
    fputc(39, vdu);
    fputc(28, vdu);
    fputc(12, vdu);
    fflush(vdu);
}

static int phase[TANKS];
static struct bs_move moves[TANKS];

/* Tank i circles anticlockwise round its own centre, at its own speed, facing the way it goes */
static void place(int i) {
    int k = (phase[i] >> 2) & 31;
    int cx = 40 + 80 * (i % 4), cy = 56 + 112 * (i / 4);
    moves[i].sprite = i;
    moves[i].x = cx - 6 + circle_cos[k];
    moves[i].y = cy - 6 - circle_sin[k];
    moves[i].picture = ((k + 2) / 4 + 2) % 8;   /* the direction of travel: a quarter turn on from the radius */
    moves[i].hidden = 0;
}

static void step(void) {
    int i;
    for (i = 0; i < TANKS; i++) {
        phase[i] += 1 + i % 4;
        place(i);
    }
}

int main(void) {
    static char turned[8][BS_SIZE][BS_SIZE + 1];
    const char *rows[BS_SIZE];
    char *into[BS_SIZE];
    int facing, row, i, frame, status;
    long t0, t1, before, after;

    check(bh_open() == 0, "bh_open");
    vdu = fopen("rawvdu:", "w");
    check(vdu != NULL, "rawvdu: open");
    draw_arena();

    t0 = centiseconds();
    status = bs_open();
    t1 = centiseconds();
    check(status == 0, "bs_open");
    printf("     opened in %ld cs\n", t1 - t0);

    /* The eight facings, anticlockwise from east: each a quarter turn on from the one two before */
    for (row = 0; row < BS_SIZE; row++) {
        strcpy(turned[0][row], east[row]);
        strcpy(turned[1][row], north_east[row]);
    }
    t0 = centiseconds();
    for (facing = 0; facing < 8; facing++) {
        if (facing >= 2) {
            for (row = 0; row < BS_SIZE; row++) {
                rows[row] = turned[facing - 2][row];
                into[row] = turned[facing][row];
            }
            bs_turn(into, rows);
        }
        for (row = 0; row < BS_SIZE; row++) {
            rows[row] = turned[facing][row];
        }
        if (bs_picture(facing, rows) < 0) {
            check(0, "bs_picture");
        }
    }
    t1 = centiseconds();
    printf("     8 pictures, 32 frames, in %ld cs\n", t1 - t0);
    for (i = 0; i < TANKS; i++) {
        bs_colours(i, i < 4 ? 1 + i % 3 : i % 3, i < 4 ? 0 : 3);
    }

    before = bs_checksum(ARENA_START, ARENA_END);
    check(before >= 0, "bs_checksum");

    for (i = 0; i < TANKS; i++) {
        phase[i] = i * 13;
        place(i);
    }
    check(bs_update(moves, TANKS, BS_SYNC) == 0, "bs_update: the tanks drawn");

    t0 = centiseconds();
    for (frame = 0; frame < 200; frame++) {
        step();
        if (bs_update(moves, TANKS, BS_SYNC) < 0) {
            check(0, "bs_update");
            break;
        }
    }
    t1 = centiseconds();
    printf("     200 frames of %d racing the beam: %ld cs, %ld.%ld a second\n", TANKS, t1 - t0,
           20000L / (t1 - t0), (200000L / (t1 - t0)) % 10);

    t0 = centiseconds();
    for (frame = 0; frame < 200; frame++) {
        step();
        if (bs_update(moves, TANKS, 0) < 0) {
            check(0, "bs_update");
            break;
        }
    }
    t1 = centiseconds();
    printf("     200 frames of %d, not waiting: %ld cs, %ld.%ld a second\n", TANKS, t1 - t0,
           20000L / (t1 - t0), (200000L / (t1 - t0)) % 10);

    for (i = 0; i < TANKS; i++) {
        moves[i].hidden = 1;
    }
    check(bs_update(moves, TANKS, BS_SYNC) == 0, "bs_update: the tanks hidden");

    /* The cost of the calls alone: the same updates, of hidden sprites, which draw nothing */
    t0 = centiseconds();
    for (frame = 0; frame < 200; frame++) {
        bs_update(moves, TANKS, 0);
    }
    t1 = centiseconds();
    printf("     200 updates of %d drawing nothing: %ld cs\n", TANKS, t1 - t0);
    after = bs_checksum(ARENA_START, ARENA_END);
    printf("     arena checksum &%04lX before the tanks, &%04lX after\n", before, after);
    check(after == before, "the arena is as it was before the tanks");

    for (i = 0; i < TANKS; i++) {
        place(i);
    }
    check(bs_update(moves, TANKS, BS_SYNC) == 0, "bs_update: the tanks shown again");

    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
