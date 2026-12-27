/* keep6502.c -- programs and the desktop's resources kept in far memory
 * on the 6502 (docs/6502.md, "Kept programs").
 *
 * A PROGRAM'S BANKS ARE ONLY READ: its code and constants, linked as rom
 * (src/app/gemappm6502.scm).  What it changes is in the RAM under the OS
 * ROM.  So when it ends its banks are as they were loaded, and with a
 * copy of what the file put under the ROM, taken before it first ran, it
 * can be started again with nothing read.  The copy is a RECORD:
 *
 *      0  its CIO name                 116  its banks' far addresses
 *     32  the file's header            176  the link block, $C000-$C01F
 *    112  how many banks               208  the piece or two under the ROM
 *    113  the header's length
 *    114  the bytes read, for $060E
 *
 * GIVEN UP FOR ANY REQUEST THAT NEEDS THE ROOM, by the heap's purge
 * levels (src/sys/farmem.c): the desktop at 1, the last to go; the
 * program that ended last at 2; the ones before it at 3, the first.  A
 * level goes whole, so a record and its banks go together.
 *
 * IS IT STILL THE SAME FILE?  A floppy may have been changed.  A program
 * is opened and its header and the first bytes after it -- veneers, whose
 * addresses move with any change to the code -- compared with the
 * record's: a sector or two instead of the file.  The desktop is taken on
 * trust, so that coming back to it needs no disk in the drive, until
 * something is written to a disk (KEEP_FLUSH); then it too is compared,
 * once, if its disk is there.
 *
 * THE DESKTOP'S RESOURCES are kept as on the 65C816 (src/aes/rsrc.c,
 * phase 120), the file as it is on the disk: only the desktop's, and
 * thrown away on any write.
 *
 * This file's own variables are in its bank, which the far_ routines and
 * CIO cannot read or write while they work -- it is not in the window
 * then.  What they are handed is p6_buf, page 5 or the stack. */
#include "portab.h"
#include "aes/aes.h"
#include "sys/farmem.h"
#include "sys/cio.h"
#include "sys/dos.h"
#include "sys6502/keep6502.h"

#define KB BANK_DATA("objc")

#define K_PROGS 4
#define K_RSCS  4
#define K_NAME  32
#define K_HDRMAX 80
#define K_CHECK 128                     /* bytes after the header compared */
#define R_HDR   32
#define R_N     112
#define R_HLEN  113
#define R_TOTAL 114
#define R_BANKS 116
#define R_LINK  176
#define R_PIECE 208
#define G6_BANKS 15
#define G6_LINK 0xC000u
#define RSC_MAX 0x8000u                 /* the longest resource kept */

#define STATUS ((volatile unsigned char *)0x0600)

void mn_kept_purged(uint32_t addr);     /* src/aes/menu.c, the 6502's */
extern uint8_t  p6_buf[256];            /* src/a6_evt.c */
extern uint8_t  p6_nbanks;
extern uint32_t p6_banks[G6_BANKS];
extern uint8_t  cio_bank;               /* src/sys6502/cio6502.s */
extern uint8_t  b6_kind, b6_portb[];
SECTION("page5") uint8_t keep6_hits;    /* programs started so: the gates */

KB static uint32_t k_rec[K_PROGS];      /* the records, 0 for none */
KB static uint8_t  k_desk[K_PROGS], k_age[K_PROGS];
KB static uint8_t  k_clock;
KB static uint8_t  k_cur;               /* 1 + the running program's */
KB static uint8_t  k_isdesk;            /* the desktop is what runs */
KB static uint8_t  k_stale;             /* a disk has been written to */
KB static uint8_t  k_hdr[K_HDRMAX], k_hlen;     /* the file being read */
KB static uint32_t k_rsc[K_RSCS];
KB static uint8_t  k_rscnext;

/* the CIO name at near p (resident or the stack's) is the one a kept
 * block begins with */
static uint8_t k_named(const char *p, uint32_t block)
{
    char nm[K_NAME];
    uint8_t i;

    far_get((uint8_t *)nm, block, K_NAME);
    for (i = 0; i < K_NAME; i++) {
        if (nm[i] != p[i])
            return 0;
        if (!nm[i])
            break;
    }
    return 1;
}

/* Program i's record and banks at a purge level, or freed (0xFF). */
static void k_level(uint8_t i, uint8_t level)
{
    uint32_t bank[G6_BANKS];
    uint32_t rec = k_rec[i];
    uint8_t k, n = far_read8(rec + R_N);

    far_get((uint8_t *)bank, rec + R_BANKS, sizeof bank);
    for (k = 0; k < n; k++) {
        if (level == 0xFF)
            far_free(bank[k]);
        else
            far_set_purge(bank[k], level);
    }
    if (level == 0xFF) {
        far_free(rec);
        k_rec[i] = 0;
    } else {
        far_set_purge(rec, level);
    }
}

/* The file named in p6_buf is the one program i was read from: 1; 0 if
 * it is another, 2 if there is none there. */
static uint8_t k_same(uint8_t i)
{
    uint8_t was[32];
    uint32_t rec = k_rec[i], at;
    uint16_t want, got = 0, k;
    uint8_t hl = far_read8(rec + R_HLEN), j, m;
    int16_t io = cio_open((const char *)p6_buf, CIO_A_READ, 0);

    if (io < 0)
        return 2;
    want = (uint16_t)(far_rd16(rec + R_HDR + 8));   /* the first piece's */
    if (want > K_CHECK)
        want = K_CHECK;
    want = (uint16_t)(want + hl);
    cio_read(io, p6_buf, want, &got);
    cio_close(io);
    if (got != want)
        return 0;
    for (k = 0; k < want; k = (uint16_t)(k + m)) {
        at = rec;
        if (k < hl) {                   /* the header, then the piece */
            at += R_HDR;
            at += k;
            m = (uint8_t)(hl - k);
        } else {
            at += R_PIECE;
            at += (uint16_t)(k - hl);
            m = (uint8_t)(want - k);
        }
        if (m > sizeof was)
            m = sizeof was;
        far_get(was, at, m);
        for (j = 0; j < m; j++)
            if (was[j] != p6_buf[k + j])
                return 0;
    }
    return 1;
}

/* The pieces under the ROM, to the record or back. */
static void k_pieces(uint32_t rec, uint8_t back)
{
    uint32_t at = rec + R_PIECE, near;
    uint16_t len;
    uint8_t k, np = far_read8(rec + R_HDR + 4);

    for (k = 0; k < np; k++) {
        near = far_rd16(rec + R_HDR + 6 + k * 4);
        len = far_rd16(rec + R_HDR + 8 + k * 4);
        if (back)
            far_copy(near, at, len);
        else
            far_copy(at, near, len);
        at += len;
    }
}

static uint8_t k_find(uint8_t desk)
{
    uint8_t i, same;
    uint32_t rec;
    uint16_t total;

    k_isdesk = desk;
    k_cur = 0;
    k_hlen = 0;
    for (i = 0; i < K_PROGS; i++)
        if (k_rec[i] && k_named((const char *)p6_buf, k_rec[i]))
            break;
    if (i == K_PROGS)
        return 0;
    if (!desk || k_stale) {
        same = k_same(i);
        if (!same) {
            k_level(i, 0xFF);
            return 0;
        }
        if (same == 2 && !desk)
            return 0;                   /* let the read say what is wrong */
        if (same == 1 && desk)
            k_stale = 0;
    }
    k_level(i, 0);                      /* nothing purges what runs */
    rec = k_rec[i];
    far_get((uint8_t *)p6_banks, rec + R_BANKS, sizeof p6_banks);
    p6_nbanks = far_read8(rec + R_N);
    total = far_rd16(rec + R_TOTAL);
    STATUS[14] = (unsigned char)total;
    STATUS[15] = (unsigned char)(total >> 8);
    far_copy(G6_LINK, rec + R_LINK, 32);
    k_pieces(rec, 1);
    far_set_purge(rec, desk ? 1 : 2);
    k_age[i] = ++k_clock;
    k_cur = (uint8_t)(i + 1);
    keep6_hits = (uint8_t)(keep6_hits + 1);
    return 1;
}

/* The program just read, kept: its banks the system's, and its record. */
static void k_new(uint8_t desk)
{
    uint8_t part[16];
    uint8_t i, j, k, np = k_hdr[4];
    uint32_t rec;
    uint16_t n = R_PIECE;

    k_isdesk = desk;                    /* the boot's: nothing was looked for */
    if (!k_hlen)                        /* a one-bank program, format 1 */
        return;
    for (k = 0; k < np; k++) {
        n = (uint16_t)(n + k_hdr[8 + k * 4]);
        n = (uint16_t)(n + ((uint16_t)k_hdr[9 + k * 4] << 8));
    }
    for (i = 0; i < K_PROGS && k_rec[i]; i++)
        ;
    if (i == K_PROGS) {                 /* full: the oldest but the desktop */
        uint8_t old = 0;

        i = 0;
        for (j = 0; j < K_PROGS; j++) {
            k = (uint8_t)(k_clock - k_age[j]);
            if (!k_desk[j] && k >= old) {
                old = k;
                i = j;
            }
        }
        k_level(i, 0xFF);
    }
    /* not at the desktop's cost, nor the last program's: what is older
     * may go for it (far_keep1: level 3 only) */
    far_keep1 = 1;
    rec = far_alloc_top(n);
    far_keep1 = 0;
    if (!rec)
        return;
    far_keep(rec);
    far_put(rec, p6_buf, K_NAME);
    for (k = 0; k < K_HDRMAX; k = (uint8_t)(k + 16)) {
        for (j = 0; j < 16; j++)
            part[j] = k_hdr[k + j];
        far_put(rec + R_HDR + k, part, 16);
    }
    far_write8(rec + R_N, p6_nbanks);
    far_write8(rec + R_HLEN, k_hlen);
    far_write8(rec + R_TOTAL, STATUS[14]);
    far_write8(rec + R_TOTAL + 1, STATUS[15]);
    far_put(rec + R_BANKS, (const uint8_t *)p6_banks, sizeof p6_banks);
    far_copy(rec + R_LINK, G6_LINK, 32);
    k_pieces(rec, 0);
    for (k = 0; k < p6_nbanks; k++)
        far_keep(p6_banks[k]);
    /* the record of what runs may go, if it runs short: the banks are
     * then freed when it ends (k_end) */
    far_set_purge(rec, desk ? 1 : 2);
    far_purge_hook = mn_kept_purged;    /* which hands them on here */
    k_rec[i] = rec;
    k_desk[i] = desk;
    k_age[i] = ++k_clock;
    k_cur = (uint8_t)(i + 1);
}

static void k_end(uint8_t desk)
{
    uint8_t i = k_cur, k;

    k_cur = 0;
    k_isdesk = 0;
    if (!i)
        return;
    i--;
    if (!k_rec[i]) {                    /* its record was purged */
        for (k = 0; k < p6_nbanks; k++)
            far_free(p6_banks[k]);
        return;
    }
    if (!desk)                          /* the ones before it go first */
        for (k = 0; k < K_PROGS; k++)
            if (k_rec[k] && !k_desk[k])
                k_level(k, 3);
    k_level(i, desk ? 1 : 2);
}

/* -- the desktop's resources ------------------------------------------------ */

/* The open file to far `dst`, at most RSC_MAX: straight into its banks,
 * as prog_get reads a program (src/a6_evt.c). */
static uint16_t k_read(int16_t io, uint32_t dst)
{
    uint16_t len = 0, off, n, got;

    while (len < RSC_MAX) {
        off = (uint16_t)dst & 0x3FFFu;
        n = (uint16_t)(0x4000u - off);
        if (n > RSC_MAX - len)
            n = (uint16_t)(RSC_MAX - len);
        got = 0;
        cio_bank = b6_kind == 'A' ? far_piece(dst)
                                  : (uint8_t)(b6_portb[far_piece(dst)] | 1);
        cio_read(io, (void *)(0x4000u + off), n, &got);
        cio_bank = 0;
        len = (uint16_t)(len + got);
        dst += got;
        if (got != n)
            break;
    }
    return len;
}

static uint32_t k_rscfill(const char *cio)
{
    uint32_t low, top = 0;
    uint16_t len;
    uint8_t i;
    int16_t io;

    if (dos.kind == DOS_SDX || dos.kind == DOS_SPARTA)
        return 0;                       /* prog_get says why not */
    io = cio_open(cio, CIO_A_READ, 0);
    if (io < 0)
        return 0;
    far_keep1 = 1;                      /* a copy is worth old programs, */
    low = far_alloc(RSC_MAX);           /* and nothing more */
    len = low ? k_read(io, low) : 0;
    cio_close(io);
    if (len && len < RSC_MAX)
        top = far_alloc_top((uint32_t)len + KEEP_RSCAT);
    far_keep1 = 0;
    if (top) {
        far_keep(top);
        for (i = 0; i < K_NAME; i++) {
            far_write8(top + i, (uint8_t)cio[i]);
            if (!cio[i])
                break;
        }
        far_wr16(top + KEEP_RSCLEN, len);
        far_copy(top + KEEP_RSCAT, low, len);
    }
    if (low)
        far_free(low);
    if (!top)
        return 0;
    for (i = 0; i < K_RSCS && k_rsc[i]; i++)
        ;
    if (i == K_RSCS) {
        i = k_rscnext;
        k_rscnext = (uint8_t)((k_rscnext + 1) % K_RSCS);
        far_free(k_rsc[i]);
    }
    k_rsc[i] = top;
    far_purge_hook = mn_kept_purged;
    return top;
}

static uint32_t k_rscopen(const char *cio)
{
    uint8_t i;

    if (!k_isdesk)
        return 0;
    for (i = 0; i < K_RSCS; i++)
        if (k_rsc[i] && k_named(cio, k_rsc[i])) {
            far_set_purge(k_rsc[i], 0);
            return k_rsc[i];
        }
    return k_rscfill(cio);
}

uint32_t keep6(uint8_t op, uint32_t a)
{
    uint8_t i;

    switch (op) {
    case KEEP_HDR:
        k_hlen = (uint8_t)a;
        for (i = 0; i < K_HDRMAX; i++)
            k_hdr[i] = p6_buf[i];
        break;
    case KEEP_NEW:
        k_new((uint8_t)a);
        break;
    case KEEP_FIND:
        return k_find((uint8_t)a);
    case KEEP_END:
        k_end((uint8_t)a);
        break;
    case KEEP_RSC:
        return k_rscopen((const char *)(uint16_t)a);
    case KEEP_RSCEND:
        far_set_purge(a, 2);
        break;
    case KEEP_FLUSH:
        k_stale = 1;
        for (i = 0; i < K_RSCS; i++) {
            if (k_rsc[i])
                far_free(k_rsc[i]);
            k_rsc[i] = 0;
        }
        break;
    case KEEP_PURGED:
        for (i = 0; i < K_PROGS; i++)
            if (k_rec[i] == a)
                k_rec[i] = 0;
        for (i = 0; i < K_RSCS; i++)
            if (k_rsc[i] == a)
                k_rsc[i] = 0;
        break;
    }
    return 0;
}
