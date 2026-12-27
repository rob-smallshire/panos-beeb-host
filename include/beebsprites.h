/* panos-beeb-host sprites: 12 by 12 pixel two-tone sprites, drawn by the host on the shadow MODE 1 screen of a B+.
 *
 * The drawing code runs in the B+'s private RAM, which is the only place, besides the MOS, whose code reaches the
 * shadow screen; the frames go there too. Put the host in MODE 129 (VDU 22,129) before bs_open, and call
 * bs_screen again after anything that moves the screen: a change of mode, or text scrolling the whole screen (a
 * text window, VDU 28, scrolls in software and leaves the rest alone).
 *
 * A picture is drawn as 12 strings of 12 characters: '.' clear, 'p' the sprite's ink, 'o' its contrast ink. Each
 * picture is kept as 4 frames, shifted 0 to 3 pixels, so that a sprite can be at any x. A sprite's x and y are of
 * its top left pixel, x from 0 to BS_MAX_X, and y, the screen line from the top, from 0 to BS_MAX_Y.
 *
 * bs_update redraws the sprites it's given, each on its own: it puts back the screen under the sprite, then saves
 * the screen where it goes and draws it there. With BS_SYNC it first waits for the next vertical sync, then draws
 * each sprite when the video beam won't reach it meanwhile, so sprites never flicker. Sprites must not overlap.
 *
 * Or the host can move them on its own: after bs_start, each vertical sync it moves every sprite a step towards the
 * target bs_target last gave it, and redraws what changed, racing the beam as bs_update does. The 32016 then only
 * says where each sprite should be, and in how many fields, whenever it likes; the host's display goes on at 50
 * fields a second however slowly the 32016 sends. The host also counts the fields between ticks (bs_target calls
 * with BS_TICK) and predicts the next interval: a target given 0 fields takes that. Don't use bs_update while
 * started.
 *
 * Functions that can fail return a negative BH_E... or BS_E... code. */

#ifndef BEEBSPRITES_H
#define BEEBSPRITES_H

#include "beebhost.h"

#define BS_ENOPRIVATE -10   /* no private RAM: this isn't a B+ */
#define BS_ERANGE -11       /* a sprite, picture, colour or place out of range */

#define BS_SPRITES 16
#define BS_PICTURES 16
#define BS_SIZE 12
#define BS_MAX_X 307
#define BS_MAX_Y 244
#define BS_BULLETS 24
#define BS_BULLET_MAX_X 318   /* bullets are 2 by 2 pixels */
#define BS_BULLET_MAX_Y 254

#define BS_SYNC 1           /* bs_update: wait for vertical sync, and keep each redraw out of the beam's way */

struct bs_move {
    int sprite;             /* 0 to BS_SPRITES - 1 */
    int x, y;
    int picture;            /* 0 to BS_PICTURES - 1 */
    int hidden;             /* not zero to take the sprite off the screen */
};

#define BS_TICK 1           /* bs_target: these targets begin a new tick of the simulation */

struct bs_target {
    int sprite;             /* 0 to BS_SPRITES - 1 */
    int x, y;               /* where to be */
    int picture;            /* 0 to BS_PICTURES - 1, from the start of the move */
    int fields;             /* fields to get there in, 1 to 255; 0 for the number predicted */
    int hidden;             /* not zero to take the sprite off the screen */
    int jump;               /* not zero to put it there at once */
    int vanish;             /* not zero to take it off the screen when it gets there */
};

struct bs_status {
    unsigned fields;        /* vertical syncs counted, modulo 65536 */
    int skipped;            /* fields skipped because a call was drawing, modulo 256 */
    int overruns;           /* frames late because the last one's drawing went on, modulo 256 */
    int predicted;          /* the predicted fields between ticks, in sixteenths */
    int last_interval;      /* the fields between the last two ticks, at most 255 */
    int field_time;         /* how long the last frame's moving and drawing took, in 256 us units (78 a field) */
    int field_longest;      /* and the longest */
    int deferred;           /* redraws left to the next field for want of time, modulo 256 */
    long clock;             /* the host's clock, in centiseconds, at the moment of the counts (low 32 bits) */
};

/* Put the drawing code in the private RAM and set it up for the screen as it is now. 0, or a negative code. */
int bs_open(void);

/* Set up for the screen as it is now, and forget the sprites drawn: call after the screen has moved, or been
 * cleared. 0, or a negative code. */
int bs_screen(void);

/* Make PICTURE from ROWS, 12 strings of 12 of '.', 'p' and 'o'. 0, or a negative code. */
int bs_picture(int picture, const char *const rows[BS_SIZE]);

/* ROWS turned a quarter anticlockwise, into TURNED: 12 rows of at least 12 characters each. */
void bs_turn(char *const turned[BS_SIZE], const char *const rows[BS_SIZE]);

/* SPRITE's colours, 0 to 3: its ink, and its contrast ink. 0, or a negative code. */
int bs_colours(int sprite, int ink, int contrast);

/* Move, show or hide COUNT sprites, in one go. 0, or a negative code. */
int bs_update(const struct bs_move *moves, int count, int flags);

/* Start the host moving and drawing the sprites on its own at each vertical sync: installs a handler for the event
 * in main memory at &2500-&2527, and enables the event. bs_stop, which also runs at exit, undoes both, and leaves
 * the sprites where they are. 0, or a negative code. */
int bs_start(void);
void bs_stop(void);

/* Redraw the moving sprites every FIELDS vertical syncs: 1 (50 frames a second, time to redraw about 8 sprites),
 * 2 (25, about 14; the default) or 3. 0, or a negative code. */
int bs_rate(int fields);

/* Give COUNT sprites their targets. FLAGS: BS_TICK if they begin a tick of the simulation, which the host counts the
 * fields between: give it once a tick, on the first call if a tick takes more than one. 0, or a negative code. */
int bs_target(const struct bs_target *targets, int count, int flags);

/* Give COUNT bullets their targets, as bs_target does sprites: the same structure, with sprite the bullet's number,
 * 0 to BS_BULLETS - 1, and picture its colour, 0 to 3. A bullet is a dot of 2 by 2 pixels, x from 0 to
 * BS_BULLET_MAX_X and y from 0 to BS_BULLET_MAX_Y, drawn over the sprites, at about a seventh of the cost of one. At 25 frames a second the host has time for 8 moving sprites and about 12 bullets given targets; bullets
 * fired with bs_fire cost less. One
 * that flies until it hits something can be given its last target with vanish set. */
int bs_bullets(const struct bs_target *bullets, int count, int flags);

/* A shot: a bullet fired from (x, y), moving on by (dx, dy) sixteenths of a pixel each field, with no more said,
 * until bs_bullets gives it a target or hides it, or it leaves the area that bs_area sets. Cheap for the host:
 * a shot needs no division, and the bullet needs nothing more sent while it flies. */
struct bs_shot {
    int bullet;             /* 0 to BS_BULLETS - 1 */
    int x, y;
    int colour;             /* 0 to 3 */
    long dx, dy;            /* -32768 to 32767 sixteenths a field */
};

/* Fire COUNT bullets. 0, or a negative code. */
int bs_fire(const struct bs_shot *shots, int count);

/* Where bullets may fly, as the inclusive limits of their top left pixel; a bullet that leaves is hidden. The whole
 * screen to begin with. 0, or a negative code. */
int bs_area(int left, int top, int right, int bottom);

/* The host's counts. 0, or a negative code. */
int bs_status(struct bs_status *status);

/* Forget the sprites drawn, without drawing anything: as after clearing the screen. 0, or a negative code. */
int bs_forget(void);

/* The sum of the bytes of the screen from FIRST to just before END, modulo 65536: a way to tell that it is as it
 * was. Both are addresses in the screen, &3000 to &8000, rounded down to a page. A negative code if not. */
long bs_checksum(unsigned first, unsigned end);

#endif
