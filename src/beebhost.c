/* panos-beeb-host: installing the core in the host, and the calls through it. See include/beebhost.h. */

#include <panos.h>
#include <stdlib.h>
#include <string.h>

#include "beebhost.h"
#include "core_code.h"

#define USERV 0x0200

#define CALL_IDENTIFY 0xE0
#define CALL_WRITE 0xE1
#define CALL_READ 0xE2
#define CALL_CALL 0xE3
#define CALL_OSBYTE 0xE4

#define HEADER 4            /* the lengths and the address, before a call's own bytes */

static int open_now;
static int exit_registered;
static unsigned char block[HEADER + BH_CALL_MAX];

int bh_peek(unsigned address) {
    unsigned char b[5];
    b[0] = address & 0xff;
    b[1] = (address >> 8) & 0xff;
    b[2] = 0xff;            /* &FFFF: the host's memory, not the second processor's */
    b[3] = 0xff;
    b[4] = 0;
    if (OSWord(5, b) < 0) {
        return BH_EOS;
    }
    return b[4];
}

int bh_poke(unsigned address, int value) {
    unsigned char b[5];
    b[0] = address & 0xff;
    b[1] = (address >> 8) & 0xff;
    b[2] = 0xff;
    b[3] = 0xff;
    b[4] = value & 0xff;
    return OSWord(6, b) < 0 ? BH_EOS : 0;
}

/* An OSWORD to the core: SEND and RECEIVE count the whole block, lengths included */
static int core_call(unsigned number, unsigned send, unsigned receive) {
    block[0] = send;
    block[1] = receive;
    return OSWord(number, block) < 0 ? BH_EOS : 0;
}

static void set_address(unsigned address) {
    block[2] = address & 0xff;
    block[3] = (address >> 8) & 0xff;
}

/* Whether the core answers at BH_CORE_BASE, with this version */
static int core_answers(void) {
    memset(block, 0, 8);
    if (core_call(CALL_IDENTIFY, 2, 7) < 0) {
        return 0;
    }
    return block[2] == 'B' && block[3] == 'H' && block[4] == BH_CORE_VERSION
        && (block[5] | block[6] << 8) == BH_CORE_BASE;
}

/* Whether the bytes at BH_CORE_BASE are this version of the core, apart from the saved USERV */
static int core_in_place(void) {
    unsigned i;
    for (i = 0; i < BH_CORE_LENGTH; i++) {
        if (i == BH_CORE_OLD_USERV || i == BH_CORE_OLD_USERV + 1) {
            continue;
        }
        if (bh_peek(BH_CORE_BASE + i) != bh_core_code[i]) {
            return 0;
        }
    }
    return 1;
}

int bh_open(void) {
    int low, high;
    unsigned userv, old_userv, i;

    if (open_now) {
        return 0;
    }
    low = bh_peek(USERV);
    high = bh_peek(USERV + 1);
    if (low < 0 || high < 0) {
        return BH_EOS;
    }
    userv = low | high << 8;

    if (userv == BH_CORE_BASE && core_answers()) {
        /* A core left by an earlier program, still installed: it knows what it replaced */
    } else {
        if (userv == BH_CORE_BASE) {
            /* USERV points at a core that doesn't answer: keep what it had replaced, not a loop to itself */
            old_userv = bh_peek(BH_CORE_BASE + BH_CORE_OLD_USERV) | bh_peek(BH_CORE_BASE + BH_CORE_OLD_USERV + 1) << 8;
        } else {
            old_userv = userv;
        }
        if (!core_in_place()) {
            for (i = 0; i < BH_CORE_LENGTH; i++) {
                if (bh_poke(BH_CORE_BASE + i, bh_core_code[i]) < 0) {
                    return BH_EOS;
                }
            }
        }
        bh_poke(BH_CORE_BASE + BH_CORE_OLD_USERV, old_userv & 0xff);
        bh_poke(BH_CORE_BASE + BH_CORE_OLD_USERV + 1, old_userv >> 8);
        /* Only OSWORD &E0 and above, *CODE and *LINE use USERV, so nothing calls it between these two */
        bh_poke(USERV, BH_CORE_BASE & 0xff);
        bh_poke(USERV + 1, BH_CORE_BASE >> 8);
        if (!core_answers()) {
            bh_poke(USERV, old_userv & 0xff);
            bh_poke(USERV + 1, old_userv >> 8);
            return BH_ECORE;
        }
    }
    open_now = 1;
    if (!exit_registered) {
        atexit(bh_close);
        exit_registered = 1;
    }
    return 0;
}

void bh_close(void) {
    int low, high;
    if (!open_now) {
        return;
    }
    open_now = 0;
    low = bh_peek(BH_CORE_BASE + BH_CORE_OLD_USERV);
    high = bh_peek(BH_CORE_BASE + BH_CORE_OLD_USERV + 1);
    if (low >= 0 && high >= 0) {
        bh_poke(USERV, low);
        bh_poke(USERV + 1, high);
    }
}

int bh_write(unsigned address, const void *data, unsigned length) {
    const unsigned char *bytes = data;
    unsigned n;
    int status = bh_open();
    while (status == 0 && length > 0) {
        n = length < BH_CALL_MAX ? length : BH_CALL_MAX;
        set_address(address);
        memcpy(block + HEADER, bytes, n);
        status = core_call(CALL_WRITE, HEADER + n, 2);
        address += n;
        bytes += n;
        length -= n;
    }
    return status;
}

int bh_read(unsigned address, void *data, unsigned length) {
    unsigned char *bytes = data;
    unsigned n;
    int status = bh_open();
    while (status == 0 && length > 0) {
        n = length < BH_CALL_MAX ? length : BH_CALL_MAX;
        set_address(address);
        status = core_call(CALL_READ, HEADER, HEADER + n);
        if (status == 0) {
            memcpy(bytes, block + HEADER, n);
        }
        address += n;
        bytes += n;
        length -= n;
    }
    return status;
}

int bh_call(unsigned address, void *parameters, unsigned send, unsigned receive) {
    int status;
    if (send > BH_CALL_MAX || receive > BH_CALL_MAX) {
        return BH_ELENGTH;
    }
    status = bh_open();
    if (status < 0) {
        return status;
    }
    set_address(address);
    memcpy(block + HEADER, parameters, send);
    status = core_call(CALL_CALL, HEADER + send, HEADER + receive);
    if (status == 0) {
        memcpy(parameters, block + HEADER, receive);
    }
    return status;
}

int bh_osbyte(int a, int x, int y, int *x_out, int *y_out, int *carry_out) {
    int status = bh_open();
    if (status < 0) {
        return status;
    }
    block[2] = a & 0xff;
    block[3] = x & 0xff;
    block[4] = y & 0xff;
    status = core_call(CALL_OSBYTE, 5, 6);
    if (status == 0) {
        if (x_out) {
            *x_out = block[3];
        }
        if (y_out) {
            *y_out = block[4];
        }
        if (carry_out) {
            *carry_out = block[5] & 1;
        }
    }
    return status;
}
