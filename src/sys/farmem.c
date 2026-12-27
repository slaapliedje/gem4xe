/* farmem.c -- linear RAM above bank $00: reached, and handed out.
 *
 * Which banks there are is found by src/sys/hiprobe.c, the Atari's part;
 * this file is the allocator and the far-memory helpers, and knows nothing
 * of the machine beyond FARMEM's first and last bank. */
#include "portab.h"
#include "farmem.h"
#include "zwin.h"

/* Calypsi wants the address-space qualifier AFTER the base type in a
 * declarator: `uint8_t FAR *p`, not `FAR uint8_t *p`.  The latter parses
 * at file scope but is rejected as a local, which is a confusing way to find
 * out. */

FARMEM farmem;


#ifndef __CALYPSI_TARGET_6502__
/* (the 6502 has its own: src/sys6502/farmem6502.c, through PORTB) */
void far_write8(uint32_t addr, uint8_t v)
{
    uint8_t FAR *p = (uint8_t FAR *)addr;
    *p = v;
}

uint8_t far_read8(uint32_t addr)
{
    uint8_t FAR *p = (uint8_t FAR *)addr;
    return *p;
}

/* MVN, THE CPU'S BLOCK MOVE, for every copy of eight bytes or more
 * (src/sys/blkmove.s; phase 128).  Seven cycles a byte where the loops
 * below cost about forty -- the switcher copies a program's whole near
 * region each way (docs/switcher-plan.md), and the far heap's purgeable
 * file cache copies whole resources (phase 120).
 *
 * EXCEPT WHERE ALTIRRA WOULD TOUCH BANK $00'S CHIPS.  Its 65C816 performs
 * MVN's two internal cycles as READS of the destination offset in the
 * SOURCE bank (cpu65c816.cpp: kState816ReadByte after kState816_MoveWrite,
 * with the address bank still the source's).  The W65C816S puts no access
 * on the bus in those cycles.  So a copy FROM bank $00 to an offset in
 * $D000-$D7FF reads the hardware registers there two at a time, and on a
 * MaxFlash cartridge -- which is what SpartaDOS X comes on -- any access
 * to $D500-$D50F selects a bank: the DOS's next call into its cartridge
 * runs garbage.  That is what took MVN out in phase 120 ("emulation mode,
 * DB=$20, layout- and timing-dependent"): it depended on where a far block
 * landed.  Such a copy keeps the byte loop; a far source's false reads land
 * in far RAM and do no harm.  test-m15x reads a file across $D500-$D50F
 * and fails without this rule.  The fix is in the emulator: the two cycles
 * are internal operations (docs/phase128.md has the patch). */
#define MVN_MIN 8

#ifdef FARMEM_LOOPS
/* The simulator's build (tests/host/test_farmem.py): db65816's MVN moves
 * nothing, so the loops do every copy there. */
static uint16_t far_mvn(uint32_t dst, uint32_t src, uint16_t len)
{
    (void)dst;
    (void)src;
    (void)len;
    return 0;
}
#else
extern void blk_move(void);
extern uint32_t blk_src, blk_dst;
extern uint16_t blk_len;

static uint16_t mvn_safe(uint32_t src, uint32_t dst, uint16_t len)
{
    uint16_t lo = (uint16_t)dst;
    uint32_t hi = (uint32_t)lo + len;

    if (len < MVN_MIN)
        return 0;
    if (src >> 16)
        return 1;                       /* the reads land in a far bank */
    return hi <= 0xD000UL || lo >= 0xD800;
}

/* The copy done by MVN, or 0 and nothing done: the caller's loop does it. */
static uint16_t far_mvn(uint32_t dst, uint32_t src, uint16_t len)
{
    if (!mvn_safe(src, dst, len))
        return 0;
    blk_src = src;
    blk_dst = dst;
    blk_len = len;
    blk_move();
    return 1;
}
#endif

void far_put(uint32_t dst, const uint8_t *src, uint16_t len)
{
    uint8_t FAR *p = (uint8_t FAR *)dst;
    if (far_mvn(dst, (uint32_t)(uint16_t)src, len))
        return;
    while (len--)
        *p++ = *src++;
}

void far_get(uint8_t *dst, uint32_t src, uint16_t len)
{
    uint8_t FAR *p = (uint8_t FAR *)src;
    if (far_mvn((uint32_t)(uint16_t)dst, src, len))
        return;
    while (len--)
        *dst++ = *p++;
}

/* Far to far, ascending: the AES's shell buffer and an application's
 * copy of it both live above bank $00 (shel_get, shel_put). */
void far_copy(uint32_t dst, uint32_t src, uint16_t len)
{
    uint8_t FAR *d = (uint8_t FAR *)dst;
    const uint8_t FAR *s = (const uint8_t FAR *)src;
    if (far_mvn(dst, src, len))
        return;
    while (len--)
        *d++ = *s++;
}

/* Far fill (the shell buffer's clearing). */
void far_fill(uint32_t dst, uint8_t v, uint16_t len)
{
    uint8_t FAR *d = (uint8_t FAR *)dst;
    while (len--)
        *d++ = v;
}

/* Bounded strcpy across the bank boundary, both ways: a string an
 * application hands the AES lives in far memory and the AES's own
 * buffers are sized, so neither copy may run past `max` with its NUL. */
void far_strget(char *dst, uint32_t src, uint16_t max)
{
    const char FAR *p = (const char FAR *)src;
    uint16_t k;
    for (k = 0; k + 1 < max && p[k]; k++)
        dst[k] = p[k];
    dst[k] = 0;
}

void far_strput(uint32_t dst, const char *src, uint16_t max)
{
    char FAR *p = (char FAR *)dst;
    uint16_t k;
    for (k = 0; k + 1 < max && src[k]; k++)
        p[k] = src[k];
    p[k] = 0;
}

/* -- A FAR POINTER'S ARITHMETIC IS SIXTEEN BITS.
 *
 * This is the fact the three functions below exist for, and it is worth
 * stating plainly because it is not what "24-bit pointer" suggests and
 * because getting it wrong is silent.  Calypsi compiles `p + n` on a
 * `__far` pointer as a 16-bit add to the OFFSET with the bank byte
 * loaded unchanged -- the carry is dropped:
 *
 *     clc
 *     lda  _Dp        ; the offset
 *     adc  _Dp+4      ; + n, low 16 bits only
 *     sta  _Dp
 *     lda  _Dp+2      ; the bank, UNTOUCHED
 *
 * So a walk that runs off the top of a bank comes back at its bottom and
 * reads somebody else's memory.  (The manual is consistent with this and
 * says so obliquely: a `far` OBJECT is capped at 64K minus one byte.
 * Crossing banks is what the `huge` attribute is for, and it widens
 * size_t to 32 bits everywhere, which is not a trade this system makes.)
 *
 * far_alloc's rule follows from it: nothing it hands out crosses a bank,
 * so anything allocated there can be walked with an ordinary far pointer.
 * far_put, far_get and far_copy above are correct for exactly that.
 *
 * A block that MAY straddle a bank, for the one thing that has to: a
 * file read into far memory whole (far_read_file).  far_alloc will not
 * give one, and a file bigger than the room left in the current bank
 * therefore could not be read AT ALL -- which went unnoticed for as long
 * as it did because every file gem4xe had loaded was a few KB.  GACS's
 * shell is 139 KB, and the failure it gave was APP_E_FILE, which reads
 * like a missing file.
 *
 * What lives here must be reached by RECOMPUTING the address for each
 * access -- far_read8, far_write8, far_copy_span -- and never by walking
 * a pointer across the boundary. */
/* Bank-safe copies, for what far_alloc_span handed out: the address is
 * rebuilt at every bank boundary instead of being walked over it.  The
 * inner copies are the ordinary far_put/far_copy, which are correct
 * because each call is given a run that stays inside one bank. */
void far_put_span(uint32_t dst, const uint8_t *src, uint16_t len)
{
    while (len) {
        uint32_t room = 0x10000UL - (dst & 0xFFFFUL);
        uint16_t k = (room >= len) ? len : (uint16_t)room;
        far_put(dst, src, k);
        dst += k;
        src += k;
        len = (uint16_t)(len - k);
    }
}

void far_copy_span(uint32_t dst, uint32_t src, uint32_t len)
{
    while (len) {
        uint32_t droom = 0x10000UL - (dst & 0xFFFFUL);
        uint32_t sroom = 0x10000UL - (src & 0xFFFFUL);
        uint32_t k = len;
        if (k > droom) k = droom;
        if (k > sroom) k = sroom;
        if (k > 0x4000UL) k = 0x4000UL;     /* a uint16_t can count it */
        far_copy(dst, src, (uint16_t)k);
        dst += k;
        src += k;
        len -= k;
    }
}
#endif /* !__CALYPSI_TARGET_6502__ */


/* ---------------------------------------------------------------------------
 * THE ALLOCATOR -- blocks with owners, freed in any order (phase 79).
 *
 * It was a bump pointer with marks until 0.9.2, which could only give
 * back the top of the heap and so needed every release to be the reverse
 * of the takes.  Its cost was measured on a 65C816 with 960K: an
 * accessory of 4 KB took two whole banks, a resource loaded between two
 * programs started another, and the desktop never got its turn
 * (docs/phase78.md).  Now:
 *
 *   A TABLE OF BLOCKS, sorted by address, in the first bank of the heap
 *   (it is block 0, the system's).  Free space is what lies between them
 *   -- there is no second list to keep in step with the first.  Each
 *   entry is the address with its OWNER in the top byte, and the length.
 *
 *   OWNERS.  0 is the system: the shell's buffers, the desktop's cached
 *   file, the table.  Every program app_load takes in gets one of its
 *   own (far_new_owner), and far_owner says whose the next block is --
 *   src/sys/ctx.c sets it at every switch, so a block an accessory asks
 *   for at run time is the accessory's.  A program's exit frees its owner
 *   (far_free_owner); an accessory's is never freed, which is what made it
 *   permanent, where the bump allocator needed a floor for that.
 *
 *   FOUR KINDS OF REQUEST, each the lowest that fits:
 *     far_alloc        4-aligned, never across a bank (a far pointer's
 *                      arithmetic is sixteen bits, the note above)
 *     far_alloc_span   4-aligned, MAY cross: a file read whole
 *     far_alloc_page   page-aligned, and ending at or below `limit` in its
 *                      bank: a program's code relocated by pages, which
 *                      must stay under the $D5 page (src/gem4xe.scm)
 *     far_alloc_banks  whole banks, the LOWEST free run (on a Rapidus the
 *                      top of the heap is cached SDRAM; the reason is at
 *                      the function)
 *
 * tools/farref.py is the same rules in Python -- the model the desktop
 * gates place the desktop with, held to this file by test_farmem.py.
 */
#define FB_MAX      256                 /* blocks; the table is 2 KB */
#define FB_ADDR     0x00FFFFFCUL        /* every block is 4-aligned, so */
#define FB_PURGE    0x00000003UL        /* the low bits are its purge level */
#define FB_LEN      0x00FFFFFFUL        /* the tag is len's top byte */

typedef struct {
    uint32_t at;                        /* owner << 24 | address */
    /* len:  tag << 24 | length (phase 119) -- a block is never 16 MB */
    uint32_t len;
} FBLK;

uint8_t  far_owner;
ZWIN uint16_t far_purged;               /* blocks purged, ever: the gates */
ZWIN void (*far_purge_hook)(uint32_t addr);     /* zwin: LoRAM's floor */
ZWIN uint8_t far_tag;                   /* zwin: LoRAM is at its floor */
uint16_t far_blocks;
uint32_t far_table;

#define FB(i)       (((FBLK FAR *)far_table)[i])

/* ONE ENTRY AT A TIME, through these: on the 65C816 they are the table's
 * own lvalues in far memory, as they always were; on the 6502 a far
 * address is not a pointer, and an entry is fetched and stored through
 * far_get and far_put (src/sys6502/farmem6502.c, docs/6502.md). */
#ifndef __CALYPSI_TARGET_6502__
#define FBE_AT(i)        (FB(i).at)
#define FBE_LEN(i)       (FB(i).len)
#define FBE_SETAT(i, v)  (FB(i).at = (v))
#define FBE_SETLEN(i, v) (FB(i).len = (v))
#define FBE_GET(i, e)    ((e) = FB(i))
#define FBE_PUT(i, e)    (FB(i) = (e))
#else
/* The table is 2 KB at the foot of its bank (far_heap_init), so an
 * entry's offset is sixteen bits and needs no 32-bit multiply: that, and
 * the C around each 4-byte read, cost ~400 cycles an entry (speed 9). */
static uint32_t fb_addr(uint16_t i) { return far_table | (uint16_t)(i << 3); }
static uint32_t fb_word(uint16_t i, uint16_t o)
{
    uint32_t v;
    far_get((uint8_t *)&v, fb_addr(i) + o, 4);
    return v;
}
static void fb_setword(uint16_t i, uint16_t o, uint32_t v)
{
    far_put(fb_addr(i) + o, (const uint8_t *)&v, 4);
}
#define FBE_AT(i)        fb_word((i), 0)
#define FBE_LEN(i)       fb_word((i), 4)
#define FBE_SETAT(i, v)  fb_setword((i), 0, (v))
#define FBE_SETLEN(i, v) fb_setword((i), 4, (v))
#define FBE_GET(i, e)    far_get((uint8_t *)&(e), fb_addr(i), sizeof(FBLK))
#define FBE_PUT(i, e)    far_put(fb_addr(i), (const uint8_t *)&(e), sizeof(FBLK))
#endif

static uint32_t heap_lo(void) { return (uint32_t)farmem.first_bank << 16; }
static uint32_t heap_hi(void) { return (uint32_t)(farmem.last_bank + 1) << 16; }

static uint32_t fb_start(uint16_t i)
{
    uint32_t at = FBE_AT(i);
    return at & FB_ADDR;
}

static uint32_t fb_end(uint16_t i)
{
    uint32_t len = FBE_LEN(i) & FB_LEN;
    return fb_start(i) + ((len + 3) & ~3UL);
}

/* Where a block ends: its start plus its length rounded up to 4. */
#define FBLK_START(e)   ((e).at & FB_ADDR)
#define FBLK_END(e)     (FBLK_START(e) + ((((e).len & FB_LEN) + 3) & ~3UL))

/* The gap before entry i (i == far_blocks: the gap above the last). */
static uint32_t gap_lo(uint16_t i) { return i ? fb_end((uint16_t)(i - 1)) : heap_lo(); }
static uint32_t gap_hi(uint16_t i) { return i < far_blocks ? fb_start(i) : heap_hi(); }

#ifdef __CALYPSI_TARGET_6502__
/* Entries [from, to) one place up (`up`) or down, FB_CHUNK at a time
 * through the C stack: a far_get and a far_put of 32 bytes cost little
 * more than of 8. */
#define FB_CHUNK 4
static void fb_shift(uint16_t from, uint16_t to, uint16_t up)
{
    uint8_t buf[FB_CHUNK * sizeof(FBLK)];
    uint16_t n;

    while (from < to) {
        n = (uint16_t)(to - from);
        if (n > FB_CHUNK)
            n = FB_CHUNK;
        if (up) {                       /* from the top down */
            uint16_t at = (uint16_t)(to - n);
            far_get(buf, fb_addr(at), (uint16_t)(n << 3));
            far_put(fb_addr((uint16_t)(at + 1)), buf, (uint16_t)(n << 3));
            to = at;
        } else {                        /* from the foot up */
            far_get(buf, fb_addr(from), (uint16_t)(n << 3));
            far_put(fb_addr((uint16_t)(from - 1)), buf, (uint16_t)(n << 3));
            from = (uint16_t)(from + n);
        }
    }
}
#endif

/* Entry i made the block at..at+len, owner far_owner, the rest moved up. */
static uint32_t fb_insert(uint16_t i, uint32_t at, uint32_t len)
{
    uint16_t k;
    FBLK e;

    if (far_blocks >= FB_MAX)
        return 0;
#ifdef __CALYPSI_TARGET_6502__
    fb_shift(i, far_blocks, 1);
    (void)k;
#else
    for (k = far_blocks; k > i; k--) {
        FBE_GET(k - 1, e);
        FBE_PUT(k, e);
    }
#endif
    e.at = at | ((uint32_t)far_owner << 24);
    e.len = len | ((uint32_t)far_tag << 24);
    FBE_PUT(i, e);
    far_blocks++;
    return at;
}

static void fb_remove(uint16_t i)
{
    FBLK e;

    far_blocks--;
#ifdef __CALYPSI_TARGET_6502__
    fb_shift((uint16_t)(i + 1), (uint16_t)(far_blocks + 1), 0);
    (void)e;
#else
    for (; i < far_blocks; i++) {
        FBE_GET(i + 1, e);
        FBE_PUT(i, e);
    }
#endif
}

/* No heap at all, until the probe has found one (src/sys/hiprobe.c). */
void far_heap_clear(void)
{
    far_blocks = 0;
    far_table = 0;
}

void far_heap_init(void)
{
    uint8_t keep = far_owner, keept = far_tag;

    far_blocks = 0;
    far_table = 0;
    far_owner = 0;
    far_tag = 0;
    if (!farmem.banks)
        return;
    far_table = heap_lo();
    fb_insert(0, far_table, (uint32_t)FB_MAX * sizeof(FBLK));
    far_owner = keep;
    far_tag = keept;
}

/* Where a request of `bytes` fits in [lo, hi), or 0.
 *   how 0: 4-aligned, inside one bank      2: page-aligned, below `limit`
 *   how 1: 4-aligned, may cross banks          in its bank
 *   how 3: may cross banks, with a run inside it page-aligned and below
 *          `limit` in ITS bank: `run` is the run's offset in the block
 *          << 16 | its length (far_alloc_inner).
 *   how 4: the 6502's, 16 KB-aligned (far_alloc_piece).  A parameter rather than
 *          a static: LoRAM, where this file's statics live, is at its
 *          floor. */
static uint32_t fit(uint32_t lo, uint32_t hi, uint32_t bytes, uint16_t how,
                    uint32_t limit, uint32_t run)
{
    uint32_t a;

    if (how == 2) {
        a = (lo + 0xFFUL) & ~0xFFUL;
        if ((a & 0xFFFFUL) + bytes > limit)
            a = (a | 0xFFFFUL) + 1;     /* the next bank's foot */
        if ((a & 0xFFFFUL) + bytes > limit)
            return 0;
    } else if (how == 3) {
        uint32_t off = run >> 16, inner = run & 0xFFFFUL;
        uint32_t in = (lo + off + 0xFFUL) & ~0xFFUL;

        if ((in & 0xFFFFUL) + inner > limit)
            in = (in | 0xFFFFUL) + 1;   /* the next bank's foot */
        if ((in & 0xFFFFUL) + inner > limit)
            return 0;
        a = in - off;
#ifdef __CALYPSI_TARGET_6502__
    } else if (how == 4) {
        a = (lo + 0x3FFFUL) & ~0x3FFFUL;    /* a window's piece, whole */
#endif
    } else {
        a = (lo + 3) & ~3UL;
        if (how == 0 && (a & 0xFFFFUL) + bytes > 0x10000UL)
            a = (a | 0xFFFFUL) + 1;
    }
    if (a < lo || a + bytes > hi || a + bytes < a)
        return 0;
    return a;
}

/* PURGING (phase 120).  A block's purge level is 0, never purged -- every
 * block unless somebody says otherwise -- or 1 to 3, GS/OS's: memory that
 * is worth keeping only while nobody needs the room, 3 the first to go.
 * When a request does not fit, every block of level 3 is purged and the
 * request tried again, then every block of level 2, then level 1, and only
 * then is it refused.  Each purged block is named to far_purge_hook, so
 * that whoever kept it as a cache forgets it: there are no handles here
 * to set to nil, and an address that is gone may be given out again.
 *
 * A level at a time rather than a block at a time, as GS/OS does it:
 * which block of a level to give up first would be a guess, and the
 * levels are the owner's own say in the matter. */
static uint16_t purge_level(uint16_t level)
{
    uint16_t i = 1, n = 0;

    while (i < far_blocks) {
        uint32_t at = FBE_AT(i);
        if ((uint16_t)(at & FB_PURGE) == level) {
            fb_remove(i);
            n++;
            far_purged++;
            if (far_purge_hook)
                far_purge_hook(at & FB_ADDR);
        } else {
            i++;
        }
    }
    return n;
}

/* While far_keep1 is set, only level 3 is purged.  What the shell puts a
 * program aside in must not cost what the desktop it is about to bring
 * back needs (src/aes/shel.c, phase 132): its dormant image and file at
 * level 1, and the AES's copies of its resource files at level 2.  With
 * the program's own memory still held, either could not be read again. */
ZWIN uint8_t far_keep1;

/* The next level down that had anything to purge, purged: 1 if a request
 * is worth trying again.  *level starts at 4. */
static uint16_t purge_next(uint16_t *level)
{
    while (*level > (uint16_t)(far_keep1 ? 3 : 1)) {
        (*level)--;
        if (purge_level(*level))
            return 1;
    }
    return 0;
}

/* The block at addr becomes `owner`'s, with `tag`: a dormant desktop's
 * image handed to the system and back (src/sys/app.c app_keep, phase
 * 121).  Its purge level stays as it was.  1 if it was a block. */
uint16_t far_adopt(uint32_t addr, uint8_t owner, uint8_t tag)
{
    uint16_t i;
    uint32_t v;

    for (i = 1; i < far_blocks; i++)
        if (fb_start(i) == addr) {
            v = FBE_AT(i);
            v = (v & ~0xFF000000UL) | ((uint32_t)owner << 24);
            FBE_SETAT(i, v);
            v = FBE_LEN(i);
            v = (v & FB_LEN) | ((uint32_t)tag << 24);
            FBE_SETLEN(i, v);
            return 1;
        }
    return 0;
}

uint16_t far_set_purge(uint32_t addr, uint16_t level)
{
    uint16_t i;
    uint32_t at;

    for (i = 1; i < far_blocks; i++)
        if (fb_start(i) == addr) {
            at = FBE_AT(i);
            at = (at & ~FB_PURGE) | (level & FB_PURGE);
            FBE_SETAT(i, at);
            return 1;
        }
    return 0;
}

static uint32_t take1(uint32_t bytes, uint16_t how, uint32_t limit,
                      uint32_t run)
{
    uint16_t i;
    uint32_t a, lo, hi;
    FBLK e;

    if (!far_table || bytes == 0)
        return 0;
    if (how == 0 && bytes > 0x10000UL)  /* no block can be indexed past */
        return 0;                       /* its own bank */
    lo = heap_lo();                     /* each entry read once, the */
    for (i = 0; i <= far_blocks; i++) { /* end carried to the next gap */
        if (i < far_blocks) {
            FBE_GET(i, e);
            hi = FBLK_START(e);
        } else {
            hi = heap_hi();
        }
        if (hi - lo >= bytes) {         /* what no kind could fit in */
            a = fit(lo, hi, bytes, how, limit, run);
            if (a)
                return fb_insert(i, a, bytes);
        }
        if (i < far_blocks)
            lo = FBLK_END(e);
    }
    return 0;
}

static uint32_t take(uint32_t bytes, uint16_t how, uint32_t limit,
                     uint32_t run)
{
    uint16_t level = 4;
    uint32_t a;

    while (!(a = take1(bytes, how, limit, run)) && purge_next(&level))
        ;
    return a;
}

uint32_t far_alloc(uint32_t bytes)       { return take(bytes, 0, 0, 0); }
uint32_t far_alloc_span(uint32_t bytes)  { return take(bytes, 1, 0, 0); }
uint32_t far_alloc_page(uint32_t bytes, uint32_t limit)
{
    return take(bytes, 2, limit, 0);
}

#ifdef __CALYPSI_TARGET_6502__
/* 16 KB at a multiple of 16 KB: one of the 6502's PORTB banks whole, so
 * that it can be mapped into the window and run -- a program's bank
 * (docs/6502.md, step 5).  src/sys6502/farmem6502.c's far_piece names
 * the bank. */
uint32_t far_alloc_piece(void)
{
    return take(0x4000UL, 4, 0, 0);
}
#endif

/* A block of `bytes` that may cross banks, placed so that the `inner`
 * bytes from `off` into it are page-aligned and end at or below `limit`
 * in their own bank -- what far_alloc_page would have given those bytes
 * on their own (phase 139).  A squeezed program is unpacked into one, its
 * code where its code has to run, so the code is never a second copy:
 * the load wanted the file, the unpacked image and the code at once,
 * and on a machine with three banks the image, put at the top of the
 * heap, was where the code had to go (docs/phase139.md).  `off` must be
 * a multiple of 4, as every block's start is; 0 if it is not. */
uint32_t far_alloc_inner(uint32_t bytes, uint32_t off, uint32_t inner,
                         uint32_t limit)
{
    if ((off & 3) || off + inner > bytes || off > 0xFFFFUL
        || inner > 0xFFFFUL)
        return 0;
    return take(bytes, 3, limit, off << 16 | inner);
}

/* Exactly at..at+bytes, or 0 if any of it is taken or outside the heap:
 * for memory a foreign program finds by ADDRESS, not by asking -- an Apple
 * IIGS program calls the Toolbox at $E1:0000 and draws at $E1:2000
 * (GSlayer, Mclaim in src/sys/gemdos.c).  `at` is rounded down and the
 * end up to 4, as every block's are. */
static uint32_t claim1(uint32_t at, uint32_t bytes);

uint32_t far_claim(uint32_t at, uint32_t bytes)
{
    uint16_t level = 4;
    uint32_t a;

    while (!(a = claim1(at, bytes)) && purge_next(&level))
        ;
    return a;
}

static uint32_t claim1(uint32_t at, uint32_t bytes)
{
    uint16_t i;
    uint32_t end;

    if (!far_table || bytes == 0)
        return 0;
    end = at + bytes;
    at &= ~3UL;
    if (end < at)
        return 0;
    for (i = 0; i <= far_blocks; i++) {
        if (gap_hi(i) <= at)
            continue;
        if (gap_lo(i) > at || end > gap_hi(i))
            return 0;
        return fb_insert(i, at, end - at);
    }
    return 0;
}

/* ...and at the TOP of the highest gap it fits, which may cross banks:
 * for a block that lives only a moment -- the span a squeezed program is
 * unpacked into (src/sys/app.c, phase 94) -- so that what is placed while
 * it lives goes where it would have gone without it.  Taken low, it put
 * every boot-time program above it and left the hole under them when it
 * went (test-m37: the boot past three banks).  Data only, never code, so
 * the SDRAM cache worry below does not reach it. */
static uint32_t top1(uint32_t bytes);

uint32_t far_alloc_top(uint32_t bytes)
{
    uint16_t level = 4;
    uint32_t a;

    while (!(a = top1(bytes)) && purge_next(&level))
        ;
    return a;
}

/* THE TOP OF THE FIRST MEGABYTE FIRST (phase 140).  On a Rapidus the
 * first megabyte is SRAM and the rest SDRAM behind a cache, and nothing
 * goes up there on purpose (banks1, below, for the same reason): a
 * moment's block goes at the top of the highest gap under $100000 when
 * it fits there, and only then higher.  A machine whose heap ends below
 * the megabyte sees no difference. */
#define FAR_SRAM_TOP 0x100000UL

static uint32_t top1(uint32_t bytes)
{
    uint16_t i, pass;
    uint32_t lo, hi, a;

    if (!far_table || bytes == 0)
        return 0;
    for (pass = 0; pass < 2; pass++)
        for (i = (uint16_t)(far_blocks + 1); i-- > 0; ) {
            lo = gap_lo(i);
            hi = gap_hi(i);
            if (pass == 0 && hi > FAR_SRAM_TOP)
                hi = FAR_SRAM_TOP;
            if (hi <= lo || hi - lo < bytes)
                continue;
            a = (hi - bytes) & ~3UL;
            if (a < lo)
                continue;
            return fb_insert(i, a, bytes);
        }
    return 0;
}

/* n whole banks, the LOWEST run that is free: the first bank's number.
 * Low, not from the top where they would keep out of the small blocks'
 * way: on a Rapidus the top of the heap is SDRAM, behind a cache that no
 * gate here can say is coherent for code the loader writes and then runs
 * (docs/rapidus-cache.md), and the first megabyte is SRAM. */
static uint16_t banks1(uint16_t n);

uint16_t far_alloc_banks(uint16_t n)
{
    uint16_t level = 4, b;

    while (!(b = banks1(n)) && purge_next(&level))
        ;
    return b;
}

static uint16_t banks1(uint16_t n)
{
    uint16_t i;
    uint32_t bytes = (uint32_t)n << 16, a;

    if (!far_table || n == 0)
        return 0;
    for (i = 0; i <= far_blocks; i++) {
        a = (gap_lo(i) + 0xFFFFUL) & ~0xFFFFUL;
        if (a + bytes > gap_hi(i) || a + bytes < a)
            continue;
        if (!fb_insert(i, a, bytes))
            return 0;
        return (uint16_t)(a >> 16);
    }
    return 0;
}

static uint16_t fb_find(uint32_t addr)
{
    uint16_t i;

    for (i = 0; i < far_blocks; i++)
        if (fb_start(i) == addr)
            return i;
    return 0xFFFF;
}

uint16_t far_free(uint32_t addr)
{
    uint16_t i = fb_find(addr);

    if (i == 0xFFFF || i == 0)          /* not a block; or the table */
        return 0;
    fb_remove(i);
    return 1;
}

/* The block at addr becomes the system's: its owner's exit leaves it,
 * and only far_free gives it back.  The desktop's colour icons, kept
 * across its restarts (objc_sysvar G4_DESKICON, phase 89). */
uint16_t far_keep(uint32_t addr)
{
    uint16_t i = fb_find(addr);
    uint32_t at;

    if (i == 0xFFFF || i == 0)
        return 0;
    at = FBE_AT(i);
    at &= FB_ADDR;
    FBE_SETAT(i, at);
    at = FBE_LEN(i);                     /* ...and no kind or sub-pool */
    at &= FB_LEN;
    FBE_SETLEN(i, at);
    return 1;
}

/* ONE PASS, each entry read once and the kept ones moved down over the
 * gone: a remove at a time moved the rest of the table for each. */
void far_free_owner(uint8_t owner)
{
    uint16_t i, j = 1;
    FBLK e;

    if (!owner)                         /* the system's are for ever */
        return;
    for (i = 1; i < far_blocks; i++) {
        FBE_GET(i, e);
        if ((uint8_t)(e.at >> 24) == owner)
            continue;
        if (j != i)
            FBE_PUT(j, e);
        j++;
    }
    far_blocks = j;
}

/* One sub-pool of an owner: its blocks whose tag says `sub`.  Sub-pool 0
 * is the owner's own memory and is not a sub-pool -- far_free_owner is
 * how that goes. */
void far_free_sub(uint8_t owner, uint8_t sub)
{
    uint16_t i, j = 1;
    FBLK e;

    if (!owner || !sub)
        return;
    for (i = 1; i < far_blocks; i++) {
        FBE_GET(i, e);
        if ((uint8_t)(e.at >> 24) == owner
            && OWN_SUB((uint8_t)(e.len >> 24)) == sub)
            continue;
        if (j != i)
            FBE_PUT(j, e);
        j++;
    }
    far_blocks = j;
}

uint16_t far_shrink(uint32_t addr, uint32_t bytes)
{
    uint16_t i = fb_find(addr);
    uint32_t len;

    if (i == 0xFFFF || i == 0)
        return 0;
    len = FBE_LEN(i);
    if (bytes == 0 || bytes > (len & FB_LEN))
        return 0;
    FBE_SETLEN(i, bytes | (len & ~FB_LEN));    /* the tag stays */
    return 1;
}

uint32_t far_size(uint32_t addr)
{
    uint16_t i = fb_find(addr);
    uint32_t len;

    if (i == 0xFFFF)
        return 0;
    len = FBE_LEN(i);
    return len & FB_LEN;
}

/* The biggest request of kind `span` (0: inside a bank, 1: may cross) that
 * would succeed now. */
uint32_t far_largest(uint16_t span)
{
    uint16_t i;
    uint32_t best = 0, lo, hi, n, b;
#ifdef __CALYPSI_TARGET_6502__
    uint32_t end;
    FBLK e;
#endif

    if (!far_table)
        return 0;
#ifdef __CALYPSI_TARGET_6502__
    end = heap_lo();
#endif
    for (i = 0; i <= far_blocks; i++) {
#ifdef __CALYPSI_TARGET_6502__
        /* What may be purged counts as free, for a request gets it: with
         * programs kept (src/sys6502/keep6502.c) most of the heap can be
         * so, and DUP takes its copy buffer by Malloc(-1). */
        lo = (end + 3) & ~3UL;
        if (i < far_blocks) {
            FBE_GET(i, e);
            if (e.at & FB_PURGE)
                continue;
            hi = FBLK_START(e);
            end = FBLK_END(e);
        } else {
            hi = heap_hi();
        }
#else
        lo = (gap_lo(i) + 3) & ~3UL;
        hi = gap_hi(i);
#endif
        if (hi <= lo)
            continue;
        if (span) {
            n = hi - lo;
        } else {
            n = 0;
            for (b = lo; b < hi; b = (b | 0xFFFFUL) + 1) {
                uint32_t e = (b | 0xFFFFUL) + 1;
                if (e > hi)
                    e = hi;
                if (e - b > n)
                    n = e - b;
            }
        }
        if (n > best)
            best = n;
    }
    return best;
}

/* An owner that has no blocks, for a program about to be loaded. */
uint8_t far_new_owner(void)
{
    static uint8_t next = 1;
    uint16_t tries, i;

    for (tries = 0; tries < 255; tries++) {
        uint8_t o = next;
        next = (uint8_t)(next == 255 ? 1 : next + 1);
        for (i = 0; i < far_blocks; i++) {
            uint32_t at = FBE_AT(i);
            if ((uint8_t)(at >> 24) == o)
                break;
        }
        if (i == far_blocks)
            return o;
    }
    return 0;
}
