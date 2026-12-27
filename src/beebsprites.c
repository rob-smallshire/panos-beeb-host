/* panos-beeb-host sprites: the 32016's side. See include/beebsprites.h, and host/sprites.asm for the host's. */

#include <string.h>

#include "beebsprites.h"
#include "sprites_code.h"

#define CODE SPRITES_CODE_BASE
#define CALL_INIT (CODE + 0)
#define CALL_UPDATE (CODE + 3)
#define CALL_COLOURS (CODE + 6)
#define CALL_FORGET (CODE + 9)
#define CALL_CHECKSUM (CODE + 12)
#define TABLES 15           /* where in the code the tables' addresses are */

#define FRAME_BYTES 96      /* the mask plane, then the select plane, 12 lines of 4 bytes each */
#define FRAMES_ADDRESS 0x8000
#define UPDATE_ENTRIES 30   /* the most entries an update call carries */
#define UPDATE_WAIT 0x80
#define UPDATE_RACE 0x40

#define SCREEN_START 0x0350 /* the MOS's VDU variable: the screen's top left */
#define SCREEN_LOW 0x3000   /* MODE 1's screen, &3000-&7FFF */
#define SCREEN_HIGH 0x8000

static int open_now;
static unsigned line_lo_address, line_hi_address, frame_lo_address, frame_hi_address;

/* What is drawn, as far as the library knows, for sorting updates */
static int drawn[BS_SPRITES];
static int drawn_y[BS_SPRITES];

static const unsigned char colour_bytes[4] = { 0x00, 0x0f, 0xf0, 0xff };

static unsigned table(int offset) {
    return sprites_code[offset] | sprites_code[offset + 1] << 8;
}

int bs_open(void) {
    long banks;
    int status;
    unsigned char none[1];

    if (open_now) {
        return 0;
    }
    banks = bh_ram_banks();
    if (banks < 0) {
        return (int)banks;
    }
    if (!(banks & BH_PRIVATE_RAM)) {
        return BS_ENOPRIVATE;
    }
    line_lo_address = table(TABLES);
    line_hi_address = table(TABLES + 2);
    frame_lo_address = table(TABLES + 4);
    frame_hi_address = table(TABLES + 6);
    status = bh_write_bank(BH_BANK_PRIVATE, CODE, sprites_code, SPRITES_CODE_LENGTH);
    if (status == 0) {
        status = bh_call_bank(BH_BANK_PRIVATE, CALL_INIT, none, 0, 0);
    }
    if (status == 0) {
        open_now = 1;
        status = bs_screen();
    }
    return status;
}

int bs_screen(void) {
    unsigned char low[256], high[256];
    unsigned start, address;
    int y, status;

    start = bh_peek(SCREEN_START) | bh_peek(SCREEN_START + 1) << 8;
    for (y = 0; y < 256; y++) {
        address = start + (y >> 3) * 640 + (y & 7);
        if (address >= SCREEN_HIGH) {
            address -= SCREEN_HIGH - SCREEN_LOW;
        }
        low[y] = address & 0xff;
        high[y] = address >> 8;
    }
    status = bh_write_bank(BH_BANK_PRIVATE, line_lo_address, low, 256);
    if (status == 0) {
        status = bh_write_bank(BH_BANK_PRIVATE, line_hi_address, high, 256);
    }
    if (status == 0) {
        status = bs_forget();
    }
    return status;
}

int bs_forget(void) {
    unsigned char none[1];
    memset(drawn, 0, sizeof drawn);
    return bh_call_bank(BH_BANK_PRIVATE, CALL_FORGET, none, 0, 0);
}

int bs_picture(int picture, const char *const rows[BS_SIZE]) {
    unsigned char frame[FRAME_BYTES];
    unsigned char address[2];
    int shift, row, column, pixel, frame_number, status;
    unsigned bit, at;
    char c;

    if (picture < 0 || picture >= BS_PICTURES) {
        return BS_ERANGE;
    }
    for (shift = 0; shift < 4; shift++) {
        memset(frame, 0, sizeof frame);
        for (row = 0; row < BS_SIZE; row++) {
            for (column = 0; column < BS_SIZE; column++) {
                c = rows[row][column];
                if (c != 'p' && c != 'o') {
                    continue;
                }
                pixel = column + shift;
                bit = 0x88 >> (pixel & 3);      /* MODE 1: a pixel's two bits are 4 apart */
                at = row * 4 + (pixel >> 2);
                frame[at] |= bit;
                if (c == 'p') {
                    frame[FRAME_BYTES / 2 + at] |= bit;
                }
            }
        }
        frame_number = picture * 4 + shift;
        at = FRAMES_ADDRESS + frame_number * FRAME_BYTES;
        status = bh_write_bank(BH_BANK_PRIVATE, at, frame, sizeof frame);
        if (status == 0) {
            address[0] = at & 0xff;
            address[1] = at >> 8;
            status = bh_write_bank(BH_BANK_PRIVATE, frame_lo_address + frame_number, address, 1);
        }
        if (status == 0) {
            status = bh_write_bank(BH_BANK_PRIVATE, frame_hi_address + frame_number, address + 1, 1);
        }
        if (status < 0) {
            return status;
        }
    }
    return 0;
}

void bs_turn(char *const turned[BS_SIZE], const char *const rows[BS_SIZE]) {
    int row, column;
    for (row = 0; row < BS_SIZE; row++) {
        for (column = 0; column < BS_SIZE; column++) {
            turned[row][column] = rows[column][BS_SIZE - 1 - row];
        }
    }
}

int bs_colours(int sprite, int ink, int contrast) {
    unsigned char p[3];
    if (sprite < 0 || sprite >= BS_SPRITES || ink < 0 || ink > 3 || contrast < 0 || contrast > 3) {
        return BS_ERANGE;
    }
    p[0] = sprite;
    p[1] = colour_bytes[ink];
    p[2] = colour_bytes[contrast];
    return bh_call_bank(BH_BANK_PRIVATE, CALL_COLOURS, p, 3, 0);
}

/* The lowest line a move's redraw reaches, old or new: the order to redraw in */
static int lowest(const struct bs_move *move) {
    int y = move->hidden ? 0 : move->y;
    if (drawn[move->sprite] && drawn_y[move->sprite] > y) {
        y = drawn_y[move->sprite];
    }
    return y;
}

int bs_update(const struct bs_move *moves, int count, int flags) {
    const struct bs_move *order[BS_SPRITES];
    const struct bs_move *move;
    unsigned char p[1 + UPDATE_ENTRIES * 4];
    int i, j, n, key, first, status;

    if (count < 0 || count > BS_SPRITES) {
        return BS_ERANGE;
    }
    for (i = 0; i < count; i++) {
        move = &moves[i];
        if (move->sprite < 0 || move->sprite >= BS_SPRITES || move->picture < 0 || move->picture >= BS_PICTURES
            || (!move->hidden && (move->x < 0 || move->x > BS_MAX_X || move->y < 0 || move->y > BS_MAX_Y))) {
            return BS_ERANGE;
        }
        /* Insertion sort, by the lowest line reached */
        key = lowest(move);
        for (j = i; j > 0 && lowest(order[j - 1]) > key; j--) {
            order[j] = order[j - 1];
        }
        order[j] = move;
    }
    first = 1;
    for (i = 0; i < count || first; i += n) {
        n = count - i < UPDATE_ENTRIES ? count - i : UPDATE_ENTRIES;
        p[0] = n | ((flags & BS_SYNC) ? UPDATE_RACE | (first ? UPDATE_WAIT : 0) : 0);
        for (j = 0; j < n; j++) {
            move = order[i + j];
            p[1 + j * 4] = move->sprite | (move->hidden ? 0x40 : 0) | (move->x & 0x100 ? 0x80 : 0);
            p[2 + j * 4] = move->x & 0xff;
            p[3 + j * 4] = move->hidden ? drawn_y[move->sprite] : move->y;    /* keeps the region to what's drawn */
            p[4 + j * 4] = move->picture * 4 + (move->x & 3);
        }
        status = bh_call_bank(BH_BANK_PRIVATE, CALL_UPDATE, p, 1 + n * 4, 0);
        if (status < 0) {
            return status;
        }
        for (j = 0; j < n; j++) {
            move = order[i + j];
            if (move->hidden) {
                drawn[move->sprite] = 0;
            } else {
                drawn[move->sprite] = 1;
                drawn_y[move->sprite] = move->y;
            }
        }
        first = 0;
    }
    return 0;
}

long bs_checksum(unsigned first, unsigned end) {
    unsigned char p[2];
    int status;
    if (first < SCREEN_LOW || end > SCREEN_HIGH || first >= end) {
        return BS_ERANGE;
    }
    p[0] = first >> 8;
    p[1] = end >> 8;
    status = bh_call_bank(BH_BANK_PRIVATE, CALL_CHECKSUM, p, 2, 2);
    if (status < 0) {
        return status;
    }
    return p[0] | (long)p[1] << 8;
}
