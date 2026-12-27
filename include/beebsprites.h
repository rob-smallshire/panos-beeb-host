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
 * Functions that can fail return a negative BH_E... or BS_E... code. */

#ifndef BEEBSPRITES_H
#define BEEBSPRITES_H

#include "beebhost.h"

#define BS_ENOPRIVATE -10   /* no private RAM: this isn't a B+ */
#define BS_ERANGE -11       /* a sprite, picture, colour or place out of range */

#define BS_SPRITES 32
#define BS_PICTURES 21
#define BS_SIZE 12
#define BS_MAX_X 307
#define BS_MAX_Y 244

#define BS_SYNC 1           /* bs_update: wait for vertical sync, and keep each redraw out of the beam's way */

struct bs_move {
    int sprite;             /* 0 to BS_SPRITES - 1 */
    int x, y;
    int picture;            /* 0 to BS_PICTURES - 1 */
    int hidden;             /* not zero to take the sprite off the screen */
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

/* Forget the sprites drawn, without drawing anything: as after clearing the screen. 0, or a negative code. */
int bs_forget(void);

/* The sum of the bytes of the screen from FIRST to just before END, modulo 65536: a way to tell that it is as it
 * was. Both are addresses in the screen, &3000 to &8000, rounded down to a page. A negative code if not. */
long bs_checksum(unsigned first, unsigned end);

#endif
