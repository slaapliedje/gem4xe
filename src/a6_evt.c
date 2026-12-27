/* a6_evt.c -- step 4e of docs/6502.md: the input poll and the event loop
 * on a stock 6502, on one process.  Called by src/a6_aes.c once the
 * screen step 4c draws is up and the gate says go; banked.
 *
 * The interrupt handlers are in (src/sys6502/irq6502.s and .c, step 4d;
 * src/a6_tree.c's a6_aes_up installs them before ev_init), the pointer is the CX80 trak-ball through the VDI's pointer layer, and
 * then an application's loop: evnt_multi for a key, a click and a
 * message, every event it answers filed in a6_log, and the two messages
 * an application must act on acted on -- MN_SELECTED (the title put back,
 * menu_tnormal's call) and WM_CLOSED (the window closed).  Everything
 * between -- the poll, the control manager dropping a menu and tracking
 * it, the close box, the double-click count, the turn proc_yield offers
 * and nobody takes -- is the AES's own code, as on the 65C816.
 *
 * And what every application does that the AES does not: the pointer on
 * and an arrow, as src/aes/shel.c's sh_main gives each program (there is
 * no shell here); and WM_REDRAW answered -- the AES draws a window's frame
 * and the application its inside, here a white one, a piece of the
 * window's rectangle list at a time.  Without it a window's inside keeps
 * whatever was on the screen before: what a closed window left over it.
 *
 * a6_log: A6_LOG records of A6_REC words, the n-th at n % A6_LOG, n in
 * a6_nlog (build/a6.map): what ev_multi answered, the pointer, its
 * buttons and the shift state, the key, the clicks, and the message's
 * words 0, 3 and 4.  $0607 is 'L' once the loop runs; $060A is 1 while
 * it closes a window and 2 when it has.
 *
 * AND A SECOND PROCESS (step 4f): a6_acc, an accessory built in, with a
 * process record, a queue and a context of its own (src/sys6502/
 * ctx6502.c), started as src/aes/shel.c's sh_ldacc starts one -- the
 * first turn runs it until it parks in its first evnt_multi.  It waits on
 * a message and a timer: every tick it counts (a6_acc_ticks), so turns
 * are reaching it while the application sits in its own wait; a key P to
 * the application sends it A6_PING, and it answers A6_PONG with the ping's
 * number and the pid the AES says is running (rlr) -- 1, its own.  $060B
 * is 'P' once it has parked.
 *
 * AND A PROGRAM IN A BANK OF ITS OWN (step 5a), when $060C is 1 at the
 * go: read from the disk (step 5b), D1:P6PROG.G6A, into the first
 * program slot -- far bank 1, piece 0 (src/sys6502/farmem6502.c) -- and,
 * if its header says it is one (src/app/crt6502.s), started as a process
 * as a6_acc is, its entry the resident veneer gate6502.s keeps for it.
 * It calls the system only through the gate.  $060C is 'R' once its
 * first turn is over, 'H' if the slot held no program; $060D is the
 * read's CIO status (1: all of it) and $060E-F how many bytes came.
 */
#include "portab.h"
#include "aes/aes.h"
#include "sys/irq.h"
#include "vdi/pointer.h"
#include "aes/proc.h"
#include "sys/farmem.h"
#include "sys/cio.h"
#include "sys/gemdos.h"             /* gemdos_home */
#include "sys/dos.h"                /* dos.kind: prog_get's straight read */
#include "sys6502/keep6502.h"

#define STATUS ((volatile unsigned char *)0x0600)

#define A6_LOG  8
#define A6_REC  10
SECTION("page5") WORD a6_log[A6_LOG][A6_REC];  /* resident: the gate reads it;
                                         * page 5 (tools/bsp6502/a6.scm) */
uint16_t a6_nlog;

#define A6_PING 0x4136                  /* the application to a6_acc */
#define A6_PONG 0x4137                  /* ...and its answer */
#define A6_TICK 100                     /* a6_acc's timer, ms */
#define KEY_P   0x70                    /* the application's 'p' */
uint16_t a6_acc_ticks, a6_acc_pings;    /* resident: the gate reads them */
WORD     a6_acc_got[4];                 /* the last ping: 0, 1, 3, its pid */
static SECTION("zwin") WORD acc_queue[ACC_MSGS * 8];
static WORD a6_pings;                   /* pings the application sent */
static SECTION("page5") WORD prog_queue[ACC_MSGS * 8];   /* the program's (step 5a) */
extern uint8_t p6_ven[];                /* src/sys6502/gate6502.s */
uint32_t p6_slot;                       /* its bank's far address: gates */

/* The message, with msg[1] the sender's pid as appl_write fills it. */
static void send(PROC *to, WORD type, WORD w3, WORD w4)
{
    WORD m[8];

    m[0] = type;
    m[1] = proc_pid(rlr);
    m[2] = 0;
    m[3] = w3;
    m[4] = w4;
    m[5] = m[6] = m[7] = 0;
    mq_put(to, m);
}

/* The second process: its whole life is this loop.  Its address is taken,
 * so bankasm.py gives it a resident veneer, which is what ctx_make's
 * entry must be: the first switch jumps there with any bank in. */
static int16_t a6_acc(void)
{
    static const MOBLK none = { 0, 0, 0, 0, 0 };
    WORD msg[8], rets[6], which;

    for (;;) {
        which = ev_multi(MU_MESAG | MU_TIMER, &none, &none, A6_TICK, 0, msg, rets);
        if (which & MU_TIMER)
            a6_acc_ticks++;
        if ((which & MU_MESAG) && msg[0] == A6_PING) {
            a6_acc_pings++;
            a6_acc_got[0] = msg[0];
            a6_acc_got[1] = msg[1];
            a6_acc_got[2] = msg[3];
            a6_acc_got[3] = proc_pid(rlr);
            send(proc_of(msg[1]), A6_PONG, msg[3], proc_pid(rlr));
        }
    }
}

/* sh_ldacc's start, less the file: a record, a context, the first turn. */
static void acc_start(void)
{
    PROC *p = proc_new(acc_queue, ACC_MSGS);

    if (!p)
        return;
    if (!ctx_make(&p->p_ctx, (uint32_t)(uint16_t)a6_acc)) {
        proc_drop(p);
        return;
    }
    proc_name(p, "A6ACC");
    ctx_switch(&p->p_ctx);              /* runs until it parks */
    p->p_stat = P_LIVE;
    STATUS[11] = 'P';
}

/* The program read into banks of its own.  A .G6A of format 1 is one
 * bank's bytes from $4000, header first (tools/bsp6502/mkxex6502.py
 * --g6a); format 2 (step 5c-1) is a header, the pieces that go into the
 * RAM under the OS ROM, and n banks, which may be packed (--pack: the
 * header's flags byte, then each bank read into its top and unpacked in
 * place, docs/6502.md "Disk").  Each bank is a far_alloc_piece
 * block, the program's owner's -- taken from the heap as the 65C816
 * takes a program's memory, so a machine with more banks runs more
 * programs and none is set aside.  The file goes a piece at a time
 * through a buffer outside the window -- where CIO and a DOS that banks
 * may write it (src/sys6502/cio6502.s) -- and on into the bank, or under
 * the ROM, which the system runs with out (src/a6_tree.c): a bank-0 far
 * address is near, and far_put writes it as it is.  CIO_OK when the
 * whole file came and fitted; the blocks are given back if not.
 *
 * ONE PROGRAM OF SEVERAL BANKS AT A TIME: the RAM under the ROM is one,
 * and nothing yet keeps a second program's copy of it.  Its link block
 * at $C000 (src/app/crt6502m.s) gets the bank of each of its banks and
 * the addresses its _pcall needs. */
/* in this bank, as src/sys/cio.c, their reader, is: resident memory has
 * not the bytes.  In src/a6_tree.c, which has no zeroed bank data: within
 * one file cc6502 will not put both kinds in a bank's section. */
#define P6_FILELEN 14
extern const char a6_file1[P6_FILELEN], a6_file2[P6_FILELEN];
#define p6_file  a6_file1
#define p6_file2 a6_file2
#define P6_MAX  0x4000u                 /* one bank */
#define P6_NOMEM 0xC8                   /* no bank free: a6's own status */
#define P6_BADF  0xC9                   /* not a .G6A */
#define G6_BANKS 15                     /* the link block's g6_banks */
#define G6_LINK  0xC000u
SECTION("bounce") uint8_t p6_buf[256];  /* src/sys6502/keep6502.c too */
extern uint8_t cio_bank;                /* src/sys6502/cio6502.s */
/* a bank's packed bytes, read into its top, unpacked from its start
 * (src/sys6502/far6502.s): 0, or 1 if they were bad */
extern uint8_t g6z_far(uint32_t piece, uint16_t packed, uint16_t count);
extern uint8_t b6_cur, b6_kind, b6_portb[];
extern void ax_sw(void);                /* src/sys6502/bank6502.s */
extern const uint8_t b6_far_base;       /* src/sys6502/farmem6502.c */
/* the program's banks, for the gate to read (test-p6m): in page 5, as
 * A6's other records are -- HiRam has not 61 bytes */
SECTION("page5") uint8_t p6_nbanks;
SECTION("page5") uint32_t p6_banks[G6_BANKS];

/* THE READER IS IN BANK gdos, with GEMDOS's own reading: bank far, the
 * rest of this file's, has no room for it since the banks were packed. */
BANK_TEXT("gdos")

/* n bytes of the file to dst, far or under the ROM.
 *
 * A FAR PIECE IS READ STRAIGHT INTO ITS BANK, up to 16 KB a call: CIO maps
 * it in the window for the call (cio_bank, src/sys6502/cio6502.s) and puts
 * gem4xe's back after.  Through the 256-byte buffer, each call was the OS's
 * and the DOS's byte at a time -- a request that size never lets a DOS 2
 * style DOS burst a sector -- and the desktop's 92 KB took 22 s to load
 * with the disk itself instant; read straight in, 9.7 s from A6 to the desk
 * drawn (docs/6502.md, speed 3).  NOT under SpartaDOS: SpartaDOS X can keep
 * its buffers in a PORTB bank of its own and map it into the same window,
 * and 3.x is left with it.  A RAM disk in extended memory (MyDOS's, DOS
 * 2.5's) is a bank A6 owns already, which is a conflict without this.  The
 * pieces under the ROM still come through the buffer: CIO has the ROM in. */
static uint8_t prog_get(int16_t io, uint32_t dst, uint16_t n)
{
    uint16_t k, got;
    uint8_t st;

    while (n) {
        if (dst >= 0x10000ul
            && dos.kind != DOS_SDX && dos.kind != DOS_SPARTA) {
            uint16_t off = (uint16_t)dst & 0x3FFFu;

            k = (uint16_t)(0x4000u - off);
            if (k > n)
                k = n;
            got = 0;
            cio_bank = b6_kind == 'A'      /* an Axlon: the bank's number */
                ? far_piece(dst)
                : (uint8_t)(b6_portb[far_piece(dst)] | 1);
            st = cio_read(io, (void *)(0x4000u + off), k, &got);
            cio_bank = 0;
            if (got != k)
                return st == CIO_OK ? CIO_E_EOF : st;
            if (st != CIO_OK && st != CIO_OK_EOF && st != CIO_E_EOF)
                return st;
            dst += got;
            n = (uint16_t)(n - got);
            continue;
        }
        k = n > sizeof p6_buf ? (uint16_t)sizeof p6_buf : n;
        got = 0;
        st = cio_read(io, p6_buf, k, &got);
        if (got != k)
            return st == CIO_OK ? CIO_E_EOF : st;
        if (st != CIO_OK && st != CIO_OK_EOF && st != CIO_E_EOF)
            return st;
        far_put(dst, p6_buf, got);
        dst += got;
        n = (uint16_t)(n - got);
    }
    return CIO_OK;
}

/* a piece under the ROM may go where gemappm6502.scm puts one, no more */
static uint8_t g6_room(uint16_t a, uint16_t n)
{
    uint16_t e = (uint16_t)(a + n - 1);

    if (!n || e < a)
        return 0;
    return (uint8_t)((a >= 0xC020u && e <= 0xCFFFu) || (a >= 0xD800u && e <= 0xFDFFu));
}

static uint8_t prog_read(int16_t io, uint8_t own)
{
    uint8_t keep = far_owner, st, n, np, k, packed;
    uint16_t lens[G6_BANKS], outs[G6_BANKS], at[2], len[2];
    uint32_t slot;
    uint16_t got, total;

    /* the header, or a format 1 program's first six bytes */
    got = 0;
    st = cio_read(io, p6_buf, 6, &got);
    if (got != 6 || p6_buf[0] != 'G' || p6_buf[1] != '6')
        return P6_BADF;
    far_owner = own;
    if (p6_buf[2] == 1) {               /* one bank: the bytes from $4000 */
        slot = far_alloc_piece();
        far_owner = keep;
        if (!slot)
            return P6_NOMEM;
        p6_banks[0] = slot;
        p6_nbanks = 1;
        far_put(slot, p6_buf, 6);
        total = 6;
        do {
            got = 0;
            st = cio_read(io, p6_buf, sizeof p6_buf, &got);
            if (got > P6_MAX - total)
                return CIO_E_TRUNC;     /* more than a bank */
            far_put(slot + total, p6_buf, got);
            total = (uint16_t)(total + got);
        } while (st == CIO_OK);
        STATUS[14] = (unsigned char)total;
        STATUS[15] = (unsigned char)(total >> 8);
        return st == CIO_E_EOF ? CIO_OK : st;
    }
    far_owner = keep;
    n = p6_buf[3];
    np = p6_buf[4];
    packed = p6_buf[5];
    if (p6_buf[2] != 2 || !n || n > G6_BANKS || np > 2 || packed > 1)
        return P6_BADF;
    got = 0;
    k = (uint8_t)(np * 4u + n * (packed ? 4u : 2u));
    st = cio_read(io, p6_buf + 6, k, &got);
    if (got != k)
        return P6_BADF;
    keep6(KEEP_HDR, (uint8_t)(k + 6));
    for (k = 0; k < np; k++) {
        uint8_t *q = p6_buf + 6 + k * 4;

        at[k] = (uint16_t)(q[0] | (q[1] << 8));
        len[k] = (uint16_t)(q[2] | (q[3] << 8));
        if (!g6_room(at[k], len[k]))
            return P6_BADF;
    }
    for (k = 0; k < n; k++) {
        uint8_t *q = p6_buf + 6 + np * 4 + k * 2;

        lens[k] = (uint16_t)(q[0] | (q[1] << 8));
        outs[k] = lens[k];
        if (packed) {
            q += n * 2;
            outs[k] = (uint16_t)(q[0] | (q[1] << 8));
        }
        if (lens[k] > P6_MAX || outs[k] > P6_MAX || lens[k] > outs[k])
            return P6_BADF;
    }
    far_owner = own;
    for (k = 0; k < n; k++) {
        p6_banks[k] = far_alloc_piece();
        if (!p6_banks[k]) {
            far_owner = keep;
            return P6_NOMEM;
        }
        p6_nbanks = (uint8_t)(k + 1);
    }
    far_owner = keep;
    total = 0;
    for (k = 0; k < np; k++) {
        st = prog_get(io, at[k], len[k]);
        if (st != CIO_OK)
            return st;
        total = (uint16_t)(total + len[k]);
    }
    for (k = 0; k < n; k++) {
        if (lens[k] == outs[k]) {       /* as it is */
            st = prog_get(io, p6_banks[k], lens[k]);
            if (st != CIO_OK)
                return st;
        } else {                        /* packed: into its top, unpacked */
            st = prog_get(io, p6_banks[k] + (P6_MAX - lens[k]), lens[k]);
            if (st != CIO_OK)
                return st;
            if (g6z_far(p6_banks[k], lens[k], outs[k]))
                return P6_BADF;
        }
        total = (uint16_t)(total + lens[k]);
    }
    STATUS[14] = (unsigned char)total;
    STATUS[15] = (unsigned char)(total >> 8);
    if (far_rd16(p6_banks[0]) != 0x3647 || far_read8(p6_banks[0] + 2) != 2)
        return P6_BADF;                 /* bank 1 is not "G6", 2 */
    /* the link block: each bank's index, then what _pcall needs */
    {
        volatile uint8_t *lb = (volatile uint8_t *)G6_LINK;

        for (k = 0; k < n; k++)
            lb[1 + k] = far_piece(p6_banks[k]);
        lb[0x10] = (uint8_t)(uint16_t)&b6_cur;
        lb[0x11] = (uint8_t)((uint16_t)&b6_cur >> 8);
        lb[0x12] = (uint8_t)(uint16_t)b6_portb;
        lb[0x13] = (uint8_t)((uint16_t)b6_portb >> 8);
        lb[0x14] = b6_kind;
        lb[0x15] = b6_far_base;         /* src/app/farm6502.s */
        lb[0x16] = (uint8_t)(uint16_t)ax_sw;    /* an Axlon's switch */
        lb[0x17] = (uint8_t)((uint16_t)ax_sw >> 8);
    }
    return CIO_OK;
}

BANK_TEXT("far")

void sh6_tail_clear(void);              /* src/sys6502/abistub6502.c */

/* THE SHELL (step 5d): the program shel_write(SHW_EXEC) named, as CIO
 * names it (src/sys6502/abistub6502.c writes it), and the one running.
 * A program of several banks runs alone -- there is one RAM under the
 * ROM -- so the desktop ends to run one and comes back when it ends, as
 * the ST's single-tasking shell has it. */
#define G6_RUNLEN 32
SECTION("page5") char g6_run[G6_RUNLEN];
BANK_DATA("far") static char g6_name[G6_RUNLEN];   /* what prog_load opens */
BANK_DATA("far") static char g6_desk[G6_RUNLEN];   /* the desktop's file */
BANK_DATA("far") static PROC *g6_cur;              /* the program running */
BANK_DATA("far") static uint8_t g6_host;           /* A6 is the shell (host_loop) */
BANK_DATA("far") static uint8_t g6_own, g6_isdesk;

/* a name to keep6, whose bank cannot see this one's */
static void keep_name(const char *p)
{
    uint8_t i;

    for (i = 0; i < G6_RUNLEN; i++)
        p6_buf[i] = (uint8_t)p[i];
}

static uint8_t prog_load(uint8_t own)
{
    int16_t io;
    uint8_t st, i;

    if (g6_name[0]) {
        if (g6_host) {                  /* kept from the last time? */
            keep_name(g6_name);
            if (keep6(KEEP_FIND, g6_isdesk)) {
                p6_slot = p6_banks[0];
                return CIO_OK;
            }
        }
        io = cio_open(g6_name, CIO_A_READ, 0);
    } else {                            /* the first: D1:, else D2: */
        io = cio_open(p6_file, CIO_A_READ, 0);
        for (i = 0; i < sizeof p6_file; i++)
            g6_desk[i] = p6_file[i];
        if (io < 0) {
            io = cio_open(p6_file2, CIO_A_READ, 0);
            for (i = 0; i < sizeof p6_file2; i++)
                g6_desk[i] = p6_file2[i];
        }
    }
    p6_nbanks = 0;
    if (io < 0) {
        io = -io;
        return (uint8_t)io;
    }
    st = prog_read(io, own);
    cio_close(io);
    p6_slot = p6_nbanks ? p6_banks[0] : 0;
    if (st != CIO_OK) {
        far_free_owner(own);
        p6_slot = 0;
        p6_nbanks = 0;
    } else if (g6_host) {               /* before it runs and changes it */
        keep_name(g6_name[0] ? g6_name : g6_desk);
        keep6(KEEP_NEW, g6_isdesk);
    }
    return st;
}

/* The program, if there is one: a process of its own, whose first turn
 * runs it to its first wait.  What the read answered: CIO_OK, or why the
 * program is not there. */
static uint8_t prog_start(void)
{
    PROC *p;
    uint8_t own = far_new_owner();
    uint8_t st = prog_load(own);

    STATUS[13] = st;
    {                                   /* programs started: test-d6; */
        uint8_t n = STATUS[0x3E];       /* not ++, which 5.19 cannot */
                                        /* compile (tools/ccbug B30) */
        STATUS[0x3E] = (uint8_t)(n + 1);
    }
    if (st != CIO_OK) {
        STATUS[12] = 'H';               /* none */
        return st;
    }
    g6_own = own;
    /* THE ARROW, read and before it runs: the hourglass the desktop put
     * up to start it is one form for the one process, and stayed over
     * the program for as long as it ran (the Control Panel on the 600XL,
     * 2026-11-27).  The 65C816's shell does the same, src/aes/shel.c;
     * here, after the load, so the hourglass covers the disk's seconds,
     * and before its first turn, so a form it sets itself is its own. */
    gr_mouse(ARROW, 0);
    p6_ven[5] = far_piece(p6_slot);     /* its veneer's bank byte */
    p = proc_new(prog_queue, ACC_MSGS);
    if (!p)
        return CIO_OK;
    if (!ctx_make(&p->p_ctx, (uint32_t)(uint16_t)p6_ven)) {
        proc_drop(p);
        return CIO_OK;
    }
    proc_name(p, "P6PROG");
    /* THE INPUT AND THE BARE DESK ARE ITS, as the 65C816's are the
     * program's by construction: there it runs as record 0, proc_app,
     * which the events go to and wm_owner answers for the desk.  Here
     * record 0 is A6, so a program with no window and no form of its own
     * -- the clock's panel -- never saw a key or a press (test-apps6).
     * host_next gives both back -- so only when A6 is the shell; the
     * gates' program beside A6's own windows (STATUS 1) is never cleared
     * away, and the input left with it once it ended went nowhere. */
    if (g6_host) {
        proc_input = p;
        w_win(DESKWH)->w_owner = proc_pid(p);
    }
    g6_cur = p;
    ctx_switch(&p->p_ctx);
    p->p_stat = P_LIVE;
    STATUS[12] = 'R';
    return CIO_OK;
}

/* The inside of window wh, white, where it shows inside *area -- inside
 * the screen lock, as a GEM program's redraw takes it (wind_update, which
 * src/sys/abi.c makes wm_lock): a redraw that came while another process
 * holds the screen -- a program's alert, step 5b-5 -- waits for it
 * instead of painting over it. */
static void redraw(WORD wh, const GRECT *area)
{
    WORD w[4];
    GRECT r;

    wm_lock(BEG_UPDATE);
    gsx_moff();
    wm_get(wh, WF_FIRSTXYWH, w, 0);
    while (w[2] && w[3]) {
        r.g_x = w[0];
        r.g_y = w[1];
        r.g_w = w[2];
        r.g_h = w[3];
        if (rc_intersect(area, &r)) {
            gsx_sclip(&r);
            gr_rect(WHITE, IP_HOLLOW, &r);
        }
        wm_get(wh, WF_NEXTXYWH, w, 0);
    }
    gsx_sclip(&gl_rscreen);
    gsx_mon();
    wm_lock(END_UPDATE);
}

/* WHAT RUNS, UNTIL SOMETHING DOES.  An application that does not load
 * gives way to the desktop, as the 65C816's shell has it (src/aes/shel.c,
 * sh_ldapp); a desktop that does not load is read again a second later,
 * and again, until it is.  A read can fail once and work the next time --
 * MiSTer's emulated drive answered a directory with nothing and a load
 * with 160 now and then -- and A6 waiting on nothing after one was a
 * machine stopped with the hourglass up.  The second lets the drive, or
 * the person with the disk, catch up. */
static void host_run(void)
{
    uint8_t i;

    while (prog_start() != CIO_OK) {
        if (g6_isdesk) {
            ev_timer(1000);
        } else {
            for (i = 0; i < G6_RUNLEN; i++)
                g6_name[i] = g6_desk[i];
            g6_isdesk = 1;
            gemdos_home();
        }
    }
}

/* A6 AS THE SHELL (step 5d): the desktop's host.  When the running
 * program's context is done -- its main returned -- what it left goes:
 * its far blocks, its record, its windows and locks (wm_new), its menu
 * bar, its desk (which was in its RAM under the ROM, where the next one's
 * data goes); then the program it asked for runs, or the desktop again
 * when an application ends.  When the desktop ends asking for nothing,
 * GEM is over: A6 waits. */
static void host_next(void)
{
    PROC *p = g6_cur;
    uint8_t i;

    g6_cur = 0;
    far_free_owner(g6_own);
    keep6(KEEP_END, g6_isdesk);         /* its banks and its data's copy stay */
    proc_drop(p);
    proc_input = proc_app;
    wm_new();
    mn_bar(0, FALSE);
    gl_newdesk = 0;
    gl_newroot = ROOT;
    w_win(DESKWH)->w_owner = 0;
    w_drawdesk(&gl_rscreen);
    if (g6_run[0]) {                    /* what it asked for */
        for (i = 0; i < G6_RUNLEN; i++)
            g6_name[i] = g6_run[i];
        g6_run[0] = 0;
        g6_isdesk = 0;
    } else if (!g6_isdesk) {            /* an application ended: the desktop */
        for (i = 0; i < G6_RUNLEN; i++)
            g6_name[i] = g6_desk[i];
        g6_isdesk = 1;
        sh6_tail_clear();               /* the program's, not the desktop's */
        gemdos_home();                  /* where the boot left the DOS, as the
                                         * 65C816's shell has it: the program
                                         * ran in its own directory, where the
                                         * desktop's resource is not */
    } else {
        STATUS[12] = 'Q';               /* the desktop quit */
        return;
    }
    host_run();
}

/* THE HEAP FILLED, when $063C is 'F' (test-n6's purge check): blocks of
 * an owner of its own until far_alloc refuses -- 16 KB, then 1 KB, then 64
 * bytes -- so that every purgeable block, the kept pictures of the
 * drop-downs among them (src/aes/menu.c, mk_keep), has had to go first:
 * far_alloc gives up level 3, then 2 and 1, before it refuses.  How many
 * it took in $0638-9 and how many were purged in $063A; then all freed,
 * and $063C 'f'. */
static void host_fill(void)
{
    static const uint16_t sz[3] = { 16384, 1024, 64 };
    uint8_t own = far_owner, tag = far_tag, i;
    uint16_t p0 = far_purged, n = 0;

    far_owner = far_new_owner();
    far_tag = OWN_TAG(OWN_APP, 0);
    for (i = 0; i < 3; i++)
        while (far_alloc(sz[i]))
            n++;
    STATUS[0x38] = (unsigned char)n;
    STATUS[0x39] = (unsigned char)(n >> 8);
    STATUS[0x3A] = (unsigned char)(far_purged - p0);
    far_free_owner(far_owner);
    far_owner = own;
    far_tag = tag;
    STATUS[0x3C] = 'f';
}

static void host_loop(void)
{
    for (;;) {
        ev_timer(100);
        if (STATUS[0x3C] == 'F')
            host_fill();
        if (g6_cur && g6_cur->p_ctx.live == CTX_DONE)
            host_next();
    }
}

void a6_events(void)
{
    static const MOBLK none = { 0, 0, 0, 0, 0 };
    WORD msg[8], rets[6];
    WORD which, *r, i;
    GRECT area;

    ptr_init((ptr_kind)ptr_state.kind, 160, 96);    /* GEM4XE.CFG's: a6_aes_up */
    ratinit();                          /* the pointer on, and an arrow */
    gr_mouse(ARROW, 0);
    acc_start();
    /* 1: the gate's program; 2: the desktop (step 5c-3), for which A6's own
     * two test windows go first -- it puts up its own desk and menu */
    if (STATUS[12] == 2) {
        wm_close(2);
        wm_delete(2);
        wm_close(1);
        wm_delete(1);
        g6_isdesk = 1;
        g6_host = 1;
        host_run();
        host_loop();                    /* never returns */
    }
    if (STATUS[12] == 1)
        prog_start();
    STATUS[7] = 'L';
    for (;;) {
        for (i = 0; i < 8; i++)
            msg[i] = 0;
        rets[4] = rets[5] = 0;
        /* a left press, up to two clicks; any key; any message */
        which = ev_multi(MU_KEYBD | MU_BUTTON | MU_MESAG, &none, &none, 0,
                         combine_cms(2, 1, 1), msg, rets);
        r = a6_log[a6_nlog % A6_LOG];
        r[0] = which;
        for (i = 0; i < 6; i++)
            r[1 + i] = rets[i];
        r[7] = msg[0];
        r[8] = msg[3];
        r[9] = msg[4];
        a6_nlog++;
        if ((which & MU_KEYBD) && (rets[4] & 0xFF) == KEY_P && proc_of(1))
            send(proc_of(1), A6_PING, ++a6_pings, 0);
        if (which & MU_MESAG) {
            if (msg[0] == MN_SELECTED && gl_mntree)
                do_chg(gl_mntree, msg[3], SELECTED, FALSE, TRUE, TRUE);
            else if (msg[0] == WM_REDRAW) {
                area.g_x = msg[4];
                area.g_y = msg[5];
                area.g_w = msg[6];
                area.g_h = msg[7];
                redraw(msg[3], &area);
            } else if (msg[0] == WM_CLOSED)
            {
                STATUS[10] = 1;             /* a close redraws: seconds */
                wm_close(msg[3]);
                STATUS[10] = 2;
            }
        }
    }
}
