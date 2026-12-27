/* Sprites moving on their own: the host moves and redraws them at every vertical sync, towards targets that the
 * 32016 sends only once a tick. Eight tanks circle as in tests/sprites.c, but the 32016 sends their places 40 times
 * at one tick every 5 fields, then 20 times at one every 10, each target to be reached in the predicted number of
 * fields; the host's prediction should follow. Then 20 ticks at 50 frames a second, where 8 tanks don't fit and the
 * host defers some redraws; then at 25 a second with bullets flying through the tanks: 12 given targets each tick, then 24 fired. Checks that at 25 frames a second no frame was late or redraw deferred, that the host's clock
 * kept time (interrupts stayed on while it drew), that hiding the tanks leaves the arena as it was, and that
 * bs_stop puts EVNTV back. */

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
static struct bs_target targets[TANKS];

/* Tank i's place at its phase, circling anticlockwise round its own centre, facing the way it goes */
static void place(int i) {
    int k = (phase[i] >> 2) & 31;
    int cx = 40 + 80 * (i % 4), cy = 56 + 112 * (i / 4);
    targets[i].sprite = i;
    targets[i].x = cx - 6 + circle_cos[k];
    targets[i].y = cy - 6 - circle_sin[k];
    targets[i].picture = ((k + 2) / 4 + 2) % 8;
    targets[i].fields = 0;          /* as predicted */
    targets[i].hidden = 0;
    targets[i].jump = 0;
    targets[i].vanish = 0;
}

/* Bullets: streams across the arena, left to right and right to left, each row at its own speed, through the
 * tanks' circles; each comes round again from the far side */
#define BULLETS BS_BULLETS
#define TARGETED 12         /* bullets given targets each tick: 24 is too many for the host */
static struct bs_target bullets[BULLETS];
static struct bs_shot shots[BULLETS];
static int bullets_flying;
static unsigned bullet_time;

static int bullet_x(int b, unsigned time) {
    int speed = 1 + b % 3;
    int x = (int)((b * 37 + speed * (long)time) % (BS_BULLET_MAX_X + 1));
    return b % 2 ? BS_BULLET_MAX_X - x : x;
}

static void bullets_on(unsigned fields) {
    int b, x;
    for (b = 0; b < BULLETS; b++) {
        x = bullet_x(b, bullet_time + fields);
        bullets[b].sprite = b;
        bullets[b].y = 4 + b * 9;
        bullets[b].picture = 1 + b % 3;
        bullets[b].fields = fields;
        bullets[b].hidden = 0;
        bullets[b].vanish = 0;
        /* come round again: put it there at once */
        bullets[b].jump = b % 2 ? x > bullets[b].x : x < bullets[b].x;
        bullets[b].x = x;
    }
    bullet_time += fields;
}

/* Fired bullets: the same streams, but each fired once and left to fly; fired again from the far side when it comes
 * round. ALL to fire them all. */
static int fire_on(unsigned fields, int all) {
    int b, x, n = 0;
    for (b = 0; b < BULLETS; b++) {
        x = bullet_x(b, bullet_time + fields);
        if (all || (b % 2 ? x > bullets[b].x : x < bullets[b].x)) {
            shots[n].bullet = b;
            shots[n].x = x;
            shots[n].y = 4 + b * 9;
            shots[n].colour = 1 + b % 3;
            shots[n].dx = (b % 2 ? -16L : 16L) * (1 + b % 3);
            shots[n].dy = 0;
            n++;
        }
        bullets[b].x = x;
    }
    bullet_time += fields;
    return bs_fire(shots, n);
}

static unsigned fields_now(void) {
    struct bs_status status;
    bs_status(&status);
    return status.fields;
}

/* Run TICKS ticks, one every EVERY fields: each tick, the tanks' places that many fields on */
static void run(int ticks, int every) {
    int tick, i;
    unsigned next = fields_now();
    for (tick = 0; tick < ticks; tick++) {
        for (i = 0; i < TANKS; i++) {
            phase[i] += (1 + i % 4) * every;
            place(i);
        }
        if (bs_target(targets, TANKS, BS_TICK) < 0) {
            check(0, "bs_target");
            return;
        }
        if (bullets_flying == 1) {
            bullets_on(every);
            if (bs_bullets(bullets, TARGETED, 0) < 0) {
                check(0, "bs_bullets");
                return;
            }
        } else if (bullets_flying == 2 && fire_on(every, 0) < 0) {
            check(0, "bs_fire");
            return;
        }
        next += every;
        while ((int)(fields_now() - next) < 0) {
        }
    }
}

static void report_bullets(const char *how, int count, const struct bs_status *before, const struct bs_status *after) {
    unsigned fields = after->fields - before->fields;
    long clock = after->clock - before->clock;
    char what[64];
    printf("     %d bullets %s: %u fields in %ld cs, %d frames late, %d redraws deferred, last frame %d units\n", count,
           how, fields, clock, (after->overruns - before->overruns) & 0xff, (after->deferred - before->deferred) & 0xff,
           after->field_time);
    sprintf(what, "%d bullets %s: no frame late", count, how);
    check(after->overruns == before->overruns, what);
    sprintf(what, "%d bullets %s: no redraw deferred", count, how);
    check(after->deferred == before->deferred, what);
    sprintf(what, "%d bullets %s: the host's clock kept time", count, how);
    check(clock >= 2 * (long)fields - 4 && clock <= 2 * (long)fields + 4, what);
}

int main(void) {
    static char turned[8][BS_SIZE][BS_SIZE + 1];
    const char *rows[BS_SIZE];
    char *into[BS_SIZE];
    struct bs_status before_status, after_status;
    int facing, row, i;
    unsigned evntv, fields;
    long t0, t1, before, after;

    check(bh_open() == 0, "bh_open");
    vdu = fopen("rawvdu:", "w");
    check(vdu != NULL, "rawvdu: open");
    draw_arena();
    check(bs_open() == 0, "bs_open");
    for (row = 0; row < BS_SIZE; row++) {
        strcpy(turned[0][row], east[row]);
        strcpy(turned[1][row], north_east[row]);
    }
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
        bs_picture(facing, rows);
    }
    for (i = 0; i < TANKS; i++) {
        bs_colours(i, i < 4 ? 1 + i % 3 : i % 3, i < 4 ? 0 : 3);
    }
    before = bs_checksum(ARENA_START, ARENA_END);

    evntv = bh_peek(0x220) | bh_peek(0x221) << 8;
    check(bs_start() == 0, "bs_start");
    check((bh_peek(0x220) | bh_peek(0x221) << 8) == 0x2502, "EVNTV points at the handler");
    fields = fields_now();
    t0 = centiseconds();
    while (fields_now() - fields < 50) {
    }
    t1 = centiseconds();
    printf("     50 fields counted in %ld cs\n", (t1 - t0));
    check((t1 - t0) >= 98 && (t1 - t0) <= 102, "the field count keeps time with the clock");
    bs_status(&before_status);
    printf("     with no sprites, a field's work: last %d, longest %d units\n", before_status.field_time,
           before_status.field_longest);

    for (i = 0; i < TANKS; i++) {
        phase[i] = i * 13;
        place(i);
    }
    check(bs_target(targets, TANKS, BS_TICK) == 0, "bs_target: the tanks placed");

    bs_status(&before_status);
    run(40, 5);             /* at 25 frames a second, the default */
    bs_status(&after_status);
    printf("     40 ticks of 5 fields: predicted %d.%02d fields, last %d\n", after_status.predicted / 16,
           after_status.predicted % 16 * 100 / 16, after_status.last_interval);
    check(after_status.predicted >= 5 * 16 - 4 && after_status.predicted <= 5 * 16 + 4, "the prediction is 5 fields");
    run(20, 10);
    bs_status(&after_status);
    printf("     then 20 ticks of 10 fields: predicted %d.%02d fields, last %d\n", after_status.predicted / 16,
           after_status.predicted % 16 * 100 / 16, after_status.last_interval);
    check(after_status.predicted >= 10 * 16 - 8 && after_status.predicted <= 10 * 16 + 8,
          "the prediction followed, to 10 fields");
    fields = after_status.fields - before_status.fields;
    printf("     %u fields in %ld cs; %d skipped, %d missed\n", fields, (after_status.clock - before_status.clock),
           (after_status.skipped - before_status.skipped) & 0xff, (after_status.overruns - before_status.overruns) & 0xff);
    check((after_status.clock - before_status.clock) >= 2 * (long)fields - 4
          && (after_status.clock - before_status.clock) <= 2 * (long)fields + 4,
          "the host's clock kept time while the host drew (interrupts on)");
    printf("     a field's work: last %d, longest %d units of 256 us (78 to a field); %d redraws deferred\n",
           after_status.field_time, after_status.field_longest, (after_status.deferred - before_status.deferred) & 0xff);
    check(after_status.skipped == before_status.skipped, "no field skipped");
    check(after_status.overruns == before_status.overruns, "no frame late");
    check(after_status.deferred == before_status.deferred, "no redraw deferred");

    /* At 50 frames a second, 8 tanks don't quite fit: the host defers some redraws, but keeps time */
    check(bs_rate(1) == 0, "bs_rate(1)");
    bs_status(&before_status);
    run(20, 5);
    bs_status(&after_status);
    fields = after_status.fields - before_status.fields;
    printf("     at 50 a second, %u fields in %ld cs: %d frames late, %d redraws deferred\n", fields, (after_status.clock - before_status.clock),
           (after_status.overruns - before_status.overruns) & 0xff,
           (after_status.deferred - before_status.deferred) & 0xff);
    check((after_status.clock - before_status.clock) >= 2 * (long)fields - 4
          && (after_status.clock - before_status.clock) <= 2 * (long)fields + 4, "and the host's clock kept time");
    check(bs_rate(2) == 0, "bs_rate(2)");

    /* With bullets flying through them, at 25 frames a second: first given targets each tick, then fired */
    bullets_on(0);
    check(bs_bullets(bullets, TARGETED, 0) == 0, "bs_bullets: the bullets placed");
    bullets_flying = 1;
    bs_status(&before_status);
    run(20, 10);            /* a call for 12 moving bullets takes about 40 ms */
    bs_status(&after_status);
    report_bullets("given targets", TARGETED, &before_status, &after_status);
    for (i = 0; i < TARGETED; i++) {
        bullets[i].hidden = 1;
    }
    check(bs_bullets(bullets, TARGETED, 0) == 0, "bs_bullets: those bullets hidden");

    check(bs_area(0, 0, BS_BULLET_MAX_X, ARENA_LINES - 2) == 0, "bs_area: the arena");
    check(fire_on(0, 1) == 0, "bs_fire: the bullets fired");
    bullets_flying = 2;
    bs_status(&before_status);
    run(40, 5);
    bs_status(&after_status);
    report_bullets("fired", BULLETS, &before_status, &after_status);
    bullets_flying = 0;
    for (i = 0; i < BULLETS; i++) {
        bullets[i].hidden = 1;
    }
    check(bs_bullets(bullets, BULLETS, 0) == 0, "bs_bullets: the bullets hidden");

    for (i = 0; i < TANKS; i++) {
        targets[i].hidden = 1;
    }
    check(bs_target(targets, TANKS, 0) == 0, "bs_target: the tanks hidden");
    fields = fields_now();
    while (fields_now() - fields < 10) {
    }
    after = bs_checksum(ARENA_START, ARENA_END);
    bs_status(&after_status);
    printf("     with the tanks hidden, a field's work: last %d units\n", after_status.field_time);
    printf("     arena checksum &%04lX before the tanks, &%04lX after\n", before, after);
    check(after == before, "the arena is as it was before the tanks");

    for (i = 0; i < TANKS; i++) {
        place(i);
        targets[i].jump = 1;
    }
    check(bs_target(targets, TANKS, 0) == 0, "bs_target: the tanks back");
    for (i = 0; i < BULLETS; i++) {
        bullets[i].hidden = 0;
        bullets[i].jump = 1;
    }
    check(bs_bullets(bullets, BULLETS, 0) == 0, "bs_bullets: the bullets back, for the picture");
    fields = fields_now();
    while (fields_now() - fields < 5) {
    }
    bs_stop();
    check((bh_peek(0x220) | bh_peek(0x221) << 8) == evntv, "bs_stop puts EVNTV back");

    printf("%s: %d failures\n", failures ? "FAIL" : "ok", failures);
    return failures != 0;
}
