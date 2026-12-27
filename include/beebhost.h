/* panos-beeb-host: put 6502 code and data in the BBC Micro host from a Panos program, and call it.
 *
 * The library installs a small core of 6502 code in the host. The core answers OSWORD &E0 to &E4 through the
 * host's USERV, and passes other user OSWORDs on to whatever handled them before. Through it the library reads and
 * writes host memory 124 bytes a call, calls routines in the host with parameters, and runs OSBYTE on the host
 * itself. bh_open installs it, or uses one that an earlier program left; bh_close, which also runs at exit, puts
 * USERV back.
 *
 * Addresses are the host's, 0 to &FFFF. Functions that can fail return a negative BH_E... code; the others return
 * what they say. Link with: link NAME bh,PanosLib:pcc,panos,c,pas
 */

#ifndef BEEBHOST_H
#define BEEBHOST_H

#define BH_EOS -1           /* Panos refused the OSWORD */
#define BH_ECORE -2         /* the core did not answer after it was installed */
#define BH_ELENGTH -3       /* more than BH_CALL_MAX bytes of parameters */

#define BH_CALL_MAX 124     /* the most parameter bytes a call can send or send back */

/* Install the core in the host, if it is not there already, and point USERV at it. 0, or a BH_E... code. */
int bh_open(void);

/* Put USERV back as it was before bh_open. The core stays in the host's memory, harmless. */
void bh_close(void);

/* One byte of host memory, by OSWORD 5 and 6: slow, about 100 a second, and the core is not needed. */
int bh_peek(unsigned address);
int bh_poke(unsigned address, int value);

/* Bytes of host memory, through the core, 124 a call. 0, or a BH_E... code. */
int bh_write(unsigned address, const void *data, unsigned length);
int bh_read(unsigned address, void *data, unsigned length);

/* Call the 6502 routine at ADDRESS in the host. It starts with X and Y pointing at a block whose +4 onwards holds
 * the SEND bytes of PARAMETERS, and ends with RTS; then the first RECEIVE bytes of the block from +4 come back into
 * PARAMETERS. SEND and RECEIVE are at most BH_CALL_MAX. 0, or a BH_E... code. */
int bh_call(unsigned address, void *parameters, unsigned send, unsigned receive);

/* OSBYTE A, X, Y in the host, as host code would call it, without the second processor's own answers. Gives X,
 * Y and the carry flag through the pointers, any of which may be null. 0, or a BH_E... code. */
int bh_osbyte(int a, int x, int y, int *x_out, int *y_out, int *carry_out);

#endif
