/* panos-beeb-host: put 6502 code and data in the BBC Micro host from a Panos program, and call it.
 *
 * The library installs a small core of 6502 code in the host, in page &0A. The core answers OSWORD &E0 to &E5
 * through the host's USERV, and passes other user OSWORDs on to whatever handled them before. Through it the
 * library reads and writes host memory 123 bytes a call, calls routines in the host with parameters, runs short
 * routines sent with the call itself, and runs OSBYTE on the host itself. bh_open installs it, or uses one that an
 * earlier program left; bh_close, which also runs at exit, puts USERV back.
 *
 * Addresses are the host's, 0 to &FFFF. Banks: &8000-&BFFF shows one of 16 sideways banks at a time, ROM or RAM;
 * on the B+ and the Master, private RAM can be laid over the bottom of it (12 KB to &AFFF on the B+, 4 KB to &8FFF
 * on the Master). A bank is given as the value written to ROMSEL, &FE30, to page it in: a bank number 0 to 15, or
 * BH_BANK_PRIVATE; or BH_BANK_NONE, to leave whatever is paged in. Code that runs in the host while a bank is paged
 * in by the library may be interrupted: the MOS pages ROMs in to offer interrupts to them, and pages the bank back.
 *
 * Functions that can fail return a negative BH_E... code; the others return what they say. The library uses zero
 * page &70 to &75 in the host, and &78 to &87 while it surveys the banks. Link with:
 *     link NAME bh,PanosLib:pcc,panos,c,pas
 */

#ifndef BEEBHOST_H
#define BEEBHOST_H

#define BH_EOS -1           /* Panos refused the OSWORD */
#define BH_ECORE -2         /* the core did not answer after it was installed */
#define BH_ELENGTH -3       /* more than BH_CALL_MAX bytes of parameters, or code too long to run */
#define BH_ENOTSTARTED -4   /* bh_vsync_first before bh_vsync_start */

/* Page 1. The Tube host puts an OSWORD's block at &0128, in page 1, below the 6502's stack, which grows down from
 * &01FF. An interrupt that pushes the stack below the block's end overwrites its last bytes. The core is entered with
 * interrupts off and leaves them so (seen in emulation on a Master 128), but a routine called through bh_call_bank
 * that turns them on while it still reads its block is exposed, and the Tube host's transfer of the block may be too
 * (thought to run with interrupts on; not yet seen). A vertical sync routine that turns interrupts on, as a game's
 * drawing does, nests interrupts in it, and the stack goes deep: Class Warfare's, with its music, took it to &0186 in
 * emulation. So a call's block stops at &0175: 5 bytes of header and BH_CALL_MAX bytes of parameters. It was 123
 * bytes, to &01A7, and the game's targets routine, reading its block with interrupts on, drew bullets from stack
 * bytes into its own code (Class Warfare's issue #1).
 *
 * bh_run's block is longer, to &01A7 at BH_RUN_MAX, for the bank survey (bh_ram_banks), whose results come back at
 * &0196 onwards: run it only while no such routine is running, before bh_vsync_start or after bh_vsync_stop. */
#define BH_CALL_MAX 73      /* the most parameter bytes a call can send or send back: its block ends at &0175 */
#define BH_RUN_MAX 126      /* the most bytes of code and its results that bh_run can send or send back */

#define BH_BANK_NONE (-1)       /* whatever is paged in */
#define BH_BANK_PRIVATE 0x80    /* the private RAM of the B+ or the Master */
#define BH_PRIVATE_RAM 0x10000  /* in what bh_ram_banks gives: there is private RAM */

/* Install the core in the host, if it is not there already, and point USERV at it. 0, or a BH_E... code. */
int bh_open(void);

/* Put USERV back as it was before bh_open. The core stays in the host's memory, harmless. */
void bh_close(void);

/* One byte of host memory, by OSWORD 5 and 6: slow, about 100 a second, and the core is not needed. Main memory
 * only: no bank is paged in for them. */
int bh_peek(unsigned address);
int bh_poke(unsigned address, int value);

/* Bytes of host memory, through the core, BH_CALL_MAX a call, with BANK paged in meanwhile. 0, or a BH_E... code. */
int bh_write_bank(int bank, unsigned address, const void *data, unsigned length);
int bh_read_bank(int bank, unsigned address, void *data, unsigned length);

/* The same, with no bank paged in */
int bh_write(unsigned address, const void *data, unsigned length);
int bh_read(unsigned address, void *data, unsigned length);

/* Call the 6502 routine at ADDRESS in the host, with BANK paged in. It starts with X and Y pointing at a block
 * whose +5 onwards holds the SEND bytes of PARAMETERS, and ends with RTS; then the first RECEIVE bytes of the
 * block from +5 come back into PARAMETERS. SEND and RECEIVE are at most BH_CALL_MAX. The core keeps the block's
 * address at &70 and &71 too, and the routine mustn't change &75. 0, or a BH_E... code. */
int bh_call_bank(int bank, unsigned address, void *parameters, unsigned send, unsigned receive);

/* The same, with no bank paged in */
int bh_call(unsigned address, void *parameters, unsigned send, unsigned receive);

/* Run LENGTH bytes of 6502 CODE in the host without putting it anywhere: the core runs it in the OSWORD's own block,
 * with X and Y, and &70 and &71, pointing at the block, whose +2 is the code's first byte. The code must work at any
 * address, and ends with RTS. It can leave RECEIVE bytes in the block after itself, at +2 + LENGTH, which come back
 * into RESULTS. LENGTH + RECEIVE is at most BH_RUN_MAX. 0, or a BH_E... code. */
int bh_run(const void *code, unsigned length, void *results, unsigned receive);

/* OSBYTE A, X, Y in the host, as host code would call it, without the second processor's own answers. Gives X,
 * Y and the carry flag through the pointers, any of which may be null. 0, or a BH_E... code. */
int bh_osbyte(int a, int x, int y, int *x_out, int *y_out, int *carry_out);

/* Set the two-byte vector at ADDRESS, such as EVNTV at &0220, to VALUE, with interrupts off between the bytes so
 * that nothing calls it half made. 0, or a BH_E... code. */
int bh_set_vector(unsigned address, unsigned value);

/* Call ROUTINE in the host at each vertical sync, 50 times a second, with BANK paged in meanwhile (BH_BANK_NONE if
 * the routine is in main memory). The routine is called from the MOS's vertical sync event, with interrupts off and
 * A, X, Y and the paged bank saved; it ends with RTS. It may enable interrupts, to let the clock and the like go on
 * while it works, but then it must cope with being called again before it returns. A handler for the event goes
 * in the host at &2500-&254A for now, and stays until bh_vsync_stop, which also runs at exit; calling this again
 * changes the routine. 0, or a BH_E... code. */
int bh_vsync_start(int bank, unsigned routine);

/* Also call ROUTINE in the host at each vertical sync, with BANK paged in meanwhile, before the routine
 * bh_vsync_start gave, which then gets its own bank paged in: so that, for one, code in a sideways RAM bank and code
 * in the B+'s private RAM, both at &8000, can each have their turn. ROUTINE 0 calls nothing first again. It is
 * called with interrupts off, as the other is, and must not enable them: it must be done before the other begins.
 * After bh_vsync_start, which leaves nothing first; until bh_vsync_stop. 0, BH_ENOTSTARTED, or a BH_E... code. */
int bh_vsync_first(int bank, unsigned routine);

/* Stop calling the routine at each vertical sync, and put back what handled the event before. */
void bh_vsync_stop(void);

/* Which banks are RAM: bit N for sideways bank N, and BH_PRIVATE_RAM if there is private RAM. It tries a byte in
 * each bank, &8FFE, and puts it back, with interrupts off meanwhile; then, in each bank that passed, writes that
 * byte inverted, reads it back and puts it back, so that an empty socket, which reads whatever was last on the bus
 * (on the Master, the video's last fetch), isn't taken for RAM. A bank seen again as another (on a machine that
 * decodes fewer than 16 banks) counts once, as the highest. RAM that holds a ROM's image counts too, and so does
 * RAM that something else is using; bh_bank_has_rom tells of the first. A BH_E... code if it can't tell. */
long bh_ram_banks(void);

/* Whether BANK holds a sideways ROM, or a ROM's image: whether it has a ROM's copyright string, "\0(C" at the
 * offset its byte 7 gives. 1 or 0, or a BH_E... code. */
int bh_bank_has_rom(int bank);

#endif
