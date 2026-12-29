/* panos-beeb-host: installing the core in the host, and the calls through it. See include/beebhost.h. */

#include <panos.h>
#include <stdlib.h>
#include <string.h>

#include "beebhost.h"
#include "core_code.h"
#include "survey_code.h"
#include "vsync_code.h"

#define USERV 0x0200

#define CALL_IDENTIFY 0xE0
#define CALL_WRITE 0xE1
#define CALL_READ 0xE2
#define CALL_CALL 0xE3
#define CALL_OSBYTE 0xE4
#define CALL_RUN 0xE5

#define HEADER 5            /* the lengths, the address and the bank, before a call's own bytes */
#define RUN_HEADER 2        /* the lengths, before the code that bh_run sends */

#define SURVEY_RESULTS 18   /* what the survey sends back: see host/survey.asm */
#define SURVEY_PRIVATE 16
#define SURVEY_BANK_0 17
#define SURVEY_TEST 0x8ffe  /* the byte it tries in each bank */

static int open_now;
static int exit_registered;
static unsigned char block[128];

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

static void set_address(int bank, unsigned address) {
    block[2] = address & 0xff;
    block[3] = (address >> 8) & 0xff;
    block[4] = bank & 0xff;     /* BH_BANK_NONE is &FF */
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

int bh_write_bank(int bank, unsigned address, const void *data, unsigned length) {
    const unsigned char *bytes = data;
    unsigned n;
    int status = bh_open();
    while (status == 0 && length > 0) {
        n = length < BH_CALL_MAX ? length : BH_CALL_MAX;
        set_address(bank, address);
        memcpy(block + HEADER, bytes, n);
        status = core_call(CALL_WRITE, HEADER + n, 2);
        address += n;
        bytes += n;
        length -= n;
    }
    return status;
}

int bh_read_bank(int bank, unsigned address, void *data, unsigned length) {
    unsigned char *bytes = data;
    unsigned n;
    int status = bh_open();
    while (status == 0 && length > 0) {
        n = length < BH_CALL_MAX ? length : BH_CALL_MAX;
        set_address(bank, address);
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

int bh_write(unsigned address, const void *data, unsigned length) {
    return bh_write_bank(BH_BANK_NONE, address, data, length);
}

int bh_read(unsigned address, void *data, unsigned length) {
    return bh_read_bank(BH_BANK_NONE, address, data, length);
}

int bh_call_bank(int bank, unsigned address, void *parameters, unsigned send, unsigned receive) {
    int status;
    if (send > BH_CALL_MAX || receive > BH_CALL_MAX) {
        return BH_ELENGTH;
    }
    status = bh_open();
    if (status < 0) {
        return status;
    }
    set_address(bank, address);
    memcpy(block + HEADER, parameters, send);
    status = core_call(CALL_CALL, HEADER + send, HEADER + receive);
    if (status == 0) {
        memcpy(parameters, block + HEADER, receive);
    }
    return status;
}

int bh_call(unsigned address, void *parameters, unsigned send, unsigned receive) {
    return bh_call_bank(BH_BANK_NONE, address, parameters, send, receive);
}

int bh_run(const void *code, unsigned length, void *results, unsigned receive) {
    int status;
    if (length + receive > BH_RUN_MAX) {
        return BH_ELENGTH;
    }
    status = bh_open();
    if (status < 0) {
        return status;
    }
    memcpy(block + RUN_HEADER, code, length);
    status = core_call(CALL_RUN, RUN_HEADER + length, RUN_HEADER + length + receive);
    if (status == 0) {
        memcpy(results, block + RUN_HEADER + length, receive);
    }
    return status;
}

int bh_set_vector(unsigned address, unsigned value) {
    unsigned char code[14];
    code[0] = 0x08;                     /* PHP */
    code[1] = 0x78;                     /* SEI */
    code[2] = 0xa9;                     /* LDA #low */
    code[3] = value & 0xff;
    code[4] = 0x8d;                     /* STA address */
    code[5] = address & 0xff;
    code[6] = (address >> 8) & 0xff;
    code[7] = 0xa9;                     /* LDA #high */
    code[8] = (value >> 8) & 0xff;
    code[9] = 0x8d;                     /* STA address + 1 */
    code[10] = (address + 1) & 0xff;
    code[11] = ((address + 1) >> 8) & 0xff;
    code[12] = 0x28;                    /* PLP */
    code[13] = 0x60;                    /* RTS */
    return bh_run(code, sizeof code, code, 0);
}

/* Whether BANK keeps a byte written at the survey's TEST: its byte there inverted, read back, and put back. The
 * survey alone can be fooled by a bank that nothing drives: an empty socket reads whatever was last on the data bus,
 * which on the Master is the video's last fetch, and over a blank screen bank 0 reads back its own number, 0. 1 or
 * 0, or a BH_E... code. */
static int bank_keeps(int bank) {
    unsigned char was, inverse, back;
    int status = bh_read_bank(bank, SURVEY_TEST, &was, 1);
    if (status == 0) {
        inverse = was ^ 0xff;
        status = bh_write_bank(bank, SURVEY_TEST, &inverse, 1);
    }
    if (status == 0) {
        status = bh_read_bank(bank, SURVEY_TEST, &back, 1);
    }
    if (status == 0) {
        status = bh_write_bank(bank, SURVEY_TEST, &was, 1);
    }
    return status < 0 ? status : back == inverse;
}

long bh_ram_banks(void) {
    unsigned char results[SURVEY_RESULTS];
    long banks = 0;
    int bank, status;
    status = bh_run(survey_code, SURVEY_CODE_LENGTH, results, SURVEY_RESULTS);
    if (status < 0) {
        return status;
    }
    for (bank = 0; bank < 16; bank++) {
        if (results[bank] == bank) {
            status = bank_keeps(bank);
            if (status < 0) {
                return status;
            }
            if (status) {
                banks |= 1L << bank;
            }
        }
    }
    if (results[SURVEY_PRIVATE] == (results[SURVEY_BANK_0] ^ 0xff)) {
        banks |= BH_PRIVATE_RAM;
    }
    return banks;
}

int bh_bank_has_rom(int bank) {
    unsigned char header[8], copyright[4];
    int status = bh_read_bank(bank, 0x8000, header, sizeof header);
    if (status == 0) {
        status = bh_read_bank(bank, 0x8000 + header[7], copyright, sizeof copyright);
    }
    if (status < 0) {
        return status;
    }
    return copyright[0] == 0 && copyright[1] == '(' && copyright[2] == 'C' && copyright[3] == ')';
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

/* The vertical sync hook: host/vsync.asm, at VSYNC_CODE_BASE */
#define EVNTV 0x0220
#define VSYNC_EVENT 4
#define VSYNC_ROUTINE 2     /* offsets in host/vsync.asm: the EVNTV it replaced is at 0 */
#define VSYNC_BANK 4
#define VSYNC_FIRST 5
#define VSYNC_HANDLER 8
#define VSYNC_NO_BANK 0xFF

static int vsync_now, vsync_exit_registered, vsync_event_was_enabled;

int bh_vsync_start(int bank, unsigned routine) {
    unsigned char code[VSYNC_CODE_LENGTH];
    unsigned evntv;
    int x, status;

    status = bh_open();
    if (status < 0) {
        return status;
    }
    if (vsync_now) {
        /* Change the routine: the handler is in place, so point it somewhere harmless between the bytes */
        unsigned char change[3];
        change[0] = routine & 0xff;
        change[1] = routine >> 8;
        change[2] = bank == BH_BANK_NONE ? VSYNC_NO_BANK : bank;
        status = bh_set_vector(EVNTV, bh_peek(VSYNC_CODE_BASE) | bh_peek(VSYNC_CODE_BASE + 1) << 8);
        if (status == 0) {
            status = bh_write(VSYNC_CODE_BASE + VSYNC_ROUTINE, change, sizeof change);
        }
        if (status == 0) {
            status = bh_set_vector(EVNTV, VSYNC_CODE_BASE + VSYNC_HANDLER);
        }
        return status;
    }
    evntv = bh_peek(EVNTV) | bh_peek(EVNTV + 1) << 8;
    if (evntv == VSYNC_CODE_BASE + VSYNC_HANDLER) {
        /* Left by a program that didn't stop: it knows what it replaced */
        evntv = bh_peek(VSYNC_CODE_BASE) | bh_peek(VSYNC_CODE_BASE + 1) << 8;
        status = bh_set_vector(EVNTV, evntv);
        if (status < 0) {
            return status;
        }
    }
    memcpy(code, vsync_code, sizeof code);
    code[0] = evntv & 0xff;
    code[1] = evntv >> 8;
    code[VSYNC_ROUTINE] = routine & 0xff;
    code[VSYNC_ROUTINE + 1] = routine >> 8;
    code[VSYNC_BANK] = bank == BH_BANK_NONE ? VSYNC_NO_BANK : bank;
    status = bh_write(VSYNC_CODE_BASE, code, sizeof code);
    if (status == 0) {
        status = bh_set_vector(EVNTV, VSYNC_CODE_BASE + VSYNC_HANDLER);
    }
    if (status == 0) {
        status = bh_osbyte(14, VSYNC_EVENT, 0, &x, NULL, NULL);     /* enable the event; X says if it was */
        vsync_event_was_enabled = x != 0;
    }
    if (status < 0) {
        return status;
    }
    vsync_now = 1;
    if (!vsync_exit_registered) {
        atexit(bh_vsync_stop);
        vsync_exit_registered = 1;
    }
    return 0;
}

int bh_vsync_first(int bank, unsigned routine) {
    unsigned char change[3];
    int status;

    if (!vsync_now) {
        return BH_ENOTSTARTED;
    }
    /* The handler is in place, so point EVNTV past it while the three bytes change */
    change[0] = routine & 0xff;
    change[1] = routine >> 8;
    change[2] = bank == BH_BANK_NONE ? VSYNC_NO_BANK : bank;
    status = bh_set_vector(EVNTV, bh_peek(VSYNC_CODE_BASE) | bh_peek(VSYNC_CODE_BASE + 1) << 8);
    if (status == 0) {
        status = bh_write(VSYNC_CODE_BASE + VSYNC_FIRST, change, sizeof change);
    }
    if (status == 0) {
        status = bh_set_vector(EVNTV, VSYNC_CODE_BASE + VSYNC_HANDLER);
    }
    return status;
}

void bh_vsync_stop(void) {
    if (!vsync_now) {
        return;
    }
    vsync_now = 0;
    if (!vsync_event_was_enabled) {
        bh_osbyte(13, VSYNC_EVENT, 0, NULL, NULL, NULL);
    }
    bh_set_vector(EVNTV, bh_peek(VSYNC_CODE_BASE) | bh_peek(VSYNC_CODE_BASE + 1) << 8);
}
