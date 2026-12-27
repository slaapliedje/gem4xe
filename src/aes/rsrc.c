/* rsrc.c -- the resource library: rsrc_load, rsrc_free, rsrc_gaddr,
 * rsrc_saddr, rsrc_obfix.  EmuTOS aes/gemrslib.c, less the colour icons.
 *
 * A .RSC is a dump of OBJECT, TEDINFO, ICONBLK and BITBLK arrays with
 * every pointer an offset from the start of the file and every word in
 * the 68000's byte order.  gem4xe's structures are the same bytes in the
 * 65816's order, so loading is: read the file whole into the bank-$00
 * pool, swap the words of the header and of every table the header
 * counts, then add the pool address to every offset -- the donor's
 * fix_long, with the base a 16-bit address in bank $00 rather than a
 * 68000 pointer.  Strings and image data are bytes and are left alone:
 * a 1-plane image is MSB-first in both worlds, and the VDI's vrt_cpyfm
 * reads it that way.
 *
 * The objects' rectangles are stored as (pixel offset << 8 | character
 * position) and made pixels from the workstation's character cell
 * (fix_chpos); a width of 80 characters means the whole screen.  The
 * donor does that fixup separately (rs_fixit) because its own resource
 * is read before the workstation is open; here the workstation always
 * is, so one call does everything.
 *
 * The pool is why there is one resource at a time: rsrc_load takes from
 * its top and rsrc_free releases to the mark it took there, which gives
 * back what the CALLER took above the mark (src/sys/pool.h: a release is
 * one owner's) -- right while that owner took nothing else above it that
 * should stay.  The file selector's work, taken and released inside one
 * call, is the only other user.
 * The selector's tree is a .RSC too, built into the far image
 * (tools/fselrsc.py), so the fixup takes the header it works on as a
 * parameter, rs_fixit(), rather than the one resource the library holds.
 */
#include <string.h>
#include "portab.h"
#include "aes/aes.h"
#include "aes/proc.h"
#include "sys/app.h"
#include "sys/cio.h"
#include "sys/farmem.h"
#include "sys/zwin.h"

/* WHERE THIS FILE'S OWN VARIABLES LIVE.  On the 65C816, zwin and the
 * near bss, as they always have.  On the 6502 the resident memory has no
 * room for them (docs/6502.md, step 5b-3), and only this file's code
 * touches them, so they are in its own bank, with the code.  The 6502
 * has no copies of the desktop's resources either (below). */
#ifdef __CALYPSI_TARGET_6502__
#define RS_BSS  BANK_DATA("rsrc")
#else
#define RS_BSS
#endif

/* The running process's resource and the pool mark before it: see
 * src/aes/proc.h for why these belong to a process and not to this file.
 * rs_cur is the one a call acts on; rs_loaded() hands its base out. */
#define rs_1        (rlr->p_rsc)        /* the resident resource's BASE, 0 if none */
#define rs_1mark    (rlr->p_rscmark)    /* the pool before its load */
#define rs_1far     (rlr->p_rscfar)     /* its far block, to free; 0 in the pool */
#define rs_2        (rlr->p_rsc2)
#define rs_2mark    (rlr->p_rscmark2)
#define rs_2far     (rlr->p_rscfar2)
/* The resource a call ACTS ON: the nested one while it is up, so that a
 * dialog loaded over a resident resource answers rsrc_gaddr and is what
 * rsrc_free takes away.  Read-only -- the two slots are assigned by
 * name.
 *
 * A BASE IS A 32-BIT ADDRESS, AND A RESOURCE IN THE POOL IS ONE WHOSE
 * BANK IS ZERO (docs/far-trees.md).  Everything below reaches the file's
 * bytes through far_get/far_put at base + offset, whether the base is in
 * bank $00 or above it, so there is one fixup and one rsrc_gaddr rather
 * than a near one and a far one.  The header is copied out into a local
 * RSHDR where a function needs its counts. */
#define rs_cur      (rs_2 ? rs_2 : rs_1)
#define rs_mark     (rlr->p_rscmark)

static void hdr_get(uint32_t base, RSHDR *h)
{
    far_get((uint8_t *)h, base, sizeof *h);
}

static void hdr_put(uint32_t base, const RSHDR *h)
{
    far_put(base, (const uint8_t *)h, sizeof *h);
}

static uint32_t rd_long(uint32_t far);  /* a 68000 LONG from far memory: defined with the colour icons below */

static void swap_words(void *p, uint16_t n)
{
    uint8_t *b = p;
    while (n--) {
        uint8_t t = b[0];
        b[0] = b[1];
        b[1] = t;
        b += 2;
    }
}

/* A word of the file made a pixel: HIBYTE the pixel offset (signed),
 * LOBYTE the position in characters. */
static void fix_chpos(WORD *pfix, WORD which)
{
    WORD coffset = (WORD)((UWORD)*pfix >> 8);
    WORD cpos = (WORD)(*pfix & 0xFF);

    switch (which) {
    case 0:
        cpos = (WORD)(cpos * gl_wchar);
        break;
    case 1:
        cpos = (WORD)(cpos * gl_hchar);
        break;
    case 2:
        cpos = (WORD)(cpos == 80 ? gl_width : cpos * gl_wchar);
        break;
    default:
        cpos = (WORD)(cpos * gl_hchar);
        break;
    }
    cpos = (WORD)(cpos + (coffset > 128 ? coffset - 256 : coffset));
    *pfix = cpos;
}

void rs_obfix(OBTREE tree, WORD obj)
{
#ifdef __CALYPSI_TARGET_6502__
    /* the four words through the accessors, in order: ob_x .. ob_height */
    WORD v[4];
    WORD k;

    v[0] = OB_GET(tree, obj, ob_x);
    v[1] = OB_GET(tree, obj, ob_y);
    v[2] = OB_GET(tree, obj, ob_width);
    v[3] = OB_GET(tree, obj, ob_height);
    for (k = 0; k < 4; k++)
        fix_chpos(v + k, k);
    OB_SET(tree, obj, ob_x, v[0]);
    OB_SET(tree, obj, ob_y, v[1]);
    OB_SET(tree, obj, ob_width, v[2]);
    OB_SET(tree, obj, ob_height, v[3]);
#else
    WORD *p = &OB_GET(tree, obj, ob_x);
    WORD k;
    for (k = 0; k < 4; k++)
        fix_chpos(p + k, k);
#endif
}

/* An offset from the start of the file made an address; -1 stays -1. */
static WORD fix_long(uint32_t base, uint32_t *p)
{
    if (*p == 0xFFFFFFFFUL)
        return 0;
    *p += base;
    return 1;
}

/* The sizes these records have IN THE FILE, written out rather than taken
 * from sizeof -- and the story behind that is worth the space, because it
 * cost an evening and very nearly cost a wrong "fix".
 *
 * sizeof IS RIGHT HERE.  An ICONBLK is 34 bytes in this compiler's
 * generated code, as the file gives it: a function returning
 * sizeof(ICONBLK) compiles to `lda ##34`, &arr[i] scales by 34, and
 * rs_cicons below steps the colour extension correctly.  MControl's own
 * resource -- 22 colour icons, a real ST file -- loads on the machine
 * with every record's geometry and both far addresses matching the file,
 * at a record stride of 50, which is 34 + 12 + 4 and could not be
 * 36 + 12 + 4.
 *
 * WHAT IS WRONG IS THE WAY THE STRUCT WAS MEASURED.  The negative-array
 * idiom -- char p[(sizeof(X)==N)?1:-1] -- answers 36 for this struct,
 * because the compiler's CONSTANT-EXPRESSION evaluator rounds a size up
 * to the alignment while its code generator does not (tools/ccbug, B7 -- whose rule,
 * written down since long before this, is the one this file broke).
 * On that answer the strides below were read as a live bug, a peer was
 * told the fix mattered to their port, and the gates passed either way
 * for the simple reason that the code was correct to begin with.
 *
 * So these four names buy no behaviour at all.  They buy the one
 * thing the
 * episode showed is worth having: a stride that does not depend on a
 * sizeof this compiler reports two different values for, with
 * tools/rsc.py naming the same numbers and tests/host/test_rsrc.py
 * holding the two lists against each other, against the ST's format, and
 * against the tables of the resources this tree builds.  rs_cicons below
 * is deliberately left on sizeof, because it is right and because the
 * two sides of its near record have to agree with each other. */
#define RSZ_OBJECT   24
#define RSZ_TEDINFO  28
#define RSZ_ICONBLK  34
#define RSZ_BITBLK   14

static uint32_t sub_at(uint32_t base, UWORD index, UWORD offset, UWORD size)
{
    return base + offset + (uint32_t)size * index;
}

/* A fixed-up LONG -- native order, as rs_fixit leaves it -- at a far
 * address, and the same written back. */
static uint32_t rd_native(uint32_t at)
{
    uint8_t b[4];
    far_get(b, at, 4);
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8)
         | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void wr_native(uint32_t at, uint32_t v)
{
    uint8_t b[4];
    b[0] = (uint8_t)v;  b[1] = (uint8_t)(v >> 8);
    b[2] = (uint8_t)(v >> 16);  b[3] = (uint8_t)(v >> 24);
    far_put(at, b, 4);
}

/* The donor's get_addr, as a 32-bit address: 0xFFFFFFFF for a type it
 * does not know.  `h` is a native-order copy of the header at `base`. */
static uint32_t addr_at(const RSHDR *h, uint32_t base, UWORD rtype, UWORD rindex)
{
    UWORD offset, size;

    switch (rtype) {
    case R_TREE:
        return rd_native(sub_at(base, rindex, h->rsh_trindex, 4));
    case R_OBJECT:
        offset = h->rsh_object;  size = RSZ_OBJECT;  break;
    case R_TEDINFO:
    case R_TEPTEXT:
        offset = h->rsh_tedinfo; size = RSZ_TEDINFO; break;
    case R_ICONBLK:
    case R_IBPMASK:
        offset = h->rsh_iconblk; size = RSZ_ICONBLK; break;
    case R_BITBLK:
    case R_BIPDATA:
        offset = h->rsh_bitblk;  size = RSZ_BITBLK;  break;
    case R_OBSPEC:                      /* the field offsets are the file's */
        return addr_at(h, base, R_OBJECT, rindex) + 12;
    case R_TEPTMPLT:
        return addr_at(h, base, R_TEDINFO, rindex) + 4;
    case R_TEPVALID:
        return addr_at(h, base, R_TEDINFO, rindex) + 8;
    case R_IBPDATA:
        return addr_at(h, base, R_ICONBLK, rindex) + 4;
    case R_IBPTEXT:
        return addr_at(h, base, R_ICONBLK, rindex) + 8;
    case R_STRING:
        return rd_native(sub_at(base, rindex, h->rsh_frstr, 4));
    case R_IMAGEDATA:
        return rd_native(sub_at(base, rindex, h->rsh_frimg, 4));
    case R_FRSTR:
        offset = h->rsh_frstr;   size = 4; break;
    case R_FRIMG:
        offset = h->rsh_frimg;   size = 4; break;
    default:
        return 0xFFFFFFFFUL;
    }
    return sub_at(base, rindex, offset, size);
}

/* The same as a near pointer, for the two paths that only ever run on a
 * resource IN THE POOL (rs_imfar, rs_cicons): `base` is the pool address
 * the header was read from. */
static void *addr_of(const RSHDR *h, uint32_t base, UWORD rtype, UWORD rindex)
{
    return (void *)(uint16_t)addr_at(h, base, rtype, rindex);
}

static void swap_long(uint16_t *p)      /* a 68000 LONG: its two words swapped too */
{
    uint16_t t = p[0]; p[0] = p[1]; p[1] = t;
}

static uint16_t far_slen(uint32_t a)    /* strlen through a far address */
{
    uint16_t n = 0;
    while (far_read8(a + n))            /* not `*s++` narrowed in one expression: B18 */
        n++;
    return n;
}

/* Everything the donor does in rs_readit and rs_fixit: `h` is the file's
 * bytes, whole and as the file has them, at the address they will be
 * used from.  The header's words are swapped first, then every table it
 * counts. */
void rs_fixit(uint32_t base)
{
    RSHDR h;
    WORD i;
    union {                             /* the largest record, as bytes */
        OBJECT  o;
        TEDINFO t;
        ICONBLK ib;
        BITBLK  bb;
        uint8_t raw[RSZ_ICONBLK];
    } r;

    hdr_get(base, &h);
    swap_words(&h, sizeof h / 2);
    hdr_put(base, &h);

    /* the three tables of longs: each a 68000 LONG, made native, then an
     * offset made an address (the donor's fix_trindex and fix_nptrs) */
    for (i = 0; i < h.rsh_ntree; i++) {
        uint32_t at = sub_at(base, i, h.rsh_trindex, 4), v = rd_long(at);
        fix_long(base, &v);
        wr_native(at, v);
    }
    for (i = 0; i < h.rsh_nstring; i++) {
        uint32_t at = sub_at(base, i, h.rsh_frstr, 4), v = rd_long(at);
        fix_long(base, &v);
        wr_native(at, v);
    }
    for (i = 0; i < h.rsh_nimages; i++) {
        uint32_t at = sub_at(base, i, h.rsh_frimg, 4), v = rd_long(at);
        fix_long(base, &v);
        wr_native(at, v);
    }
    /* fix_objects */
    for (i = 0; i < h.rsh_nobs; i++) {
        uint32_t at = sub_at(base, i, h.rsh_object, RSZ_OBJECT);
        far_get(r.raw, at, RSZ_OBJECT);
        swap_words(r.raw, RSZ_OBJECT / 2);
        swap_long((uint16_t *)&r.o.ob_spec);
        rs_obfix(OB_NEAR(&r.o), 0);     /* the near copy: a bank-zero tree */
        switch (r.o.ob_type & 0xFF) {
        case G_BOX:
        case G_IBOX:
        case G_BOXCHAR:
            break;
        case G_CICON:
            /* an INDEX into the colour-icon table, not an offset: it is
             * made an address by rs_cicons once the table is placed */
            break;
        default:
            fix_long(base, &r.o.ob_spec);
            break;
        }
        far_put(at, r.raw, RSZ_OBJECT);
    }
    /* fix_tedinfo_std */
    for (i = 0; i < h.rsh_nted; i++) {
        uint32_t at = sub_at(base, i, h.rsh_tedinfo, RSZ_TEDINFO);
        far_get(r.raw, at, RSZ_TEDINFO);
        swap_words(r.raw, RSZ_TEDINFO / 2);
        swap_long((uint16_t *)&r.t.te_ptext);
        swap_long((uint16_t *)&r.t.te_ptmplt);
        swap_long((uint16_t *)&r.t.te_pvalid);
        if (fix_long(base, &r.t.te_ptext))
            r.t.te_txtlen = (WORD)(far_slen(r.t.te_ptext) + 1);
        if (fix_long(base, &r.t.te_ptmplt))
            r.t.te_tmplen = (WORD)(far_slen(r.t.te_ptmplt) + 1);
        fix_long(base, &r.t.te_pvalid);
        far_put(at, r.raw, RSZ_TEDINFO);
    }
    for (i = 0; i < h.rsh_nib; i++) {
        uint32_t at = sub_at(base, i, h.rsh_iconblk, RSZ_ICONBLK);
        far_get(r.raw, at, RSZ_ICONBLK);
        swap_words(r.raw, RSZ_ICONBLK / 2);
        swap_long((uint16_t *)&r.ib.ib_pmask);
        swap_long((uint16_t *)&r.ib.ib_pdata);
        swap_long((uint16_t *)&r.ib.ib_ptext);
        fix_long(base, &r.ib.ib_pmask);
        fix_long(base, &r.ib.ib_pdata);
        fix_long(base, &r.ib.ib_ptext);
        far_put(at, r.raw, RSZ_ICONBLK);
    }
    for (i = 0; i < h.rsh_nbb; i++) {
        uint32_t at = sub_at(base, i, h.rsh_bitblk, RSZ_BITBLK);
        far_get(r.raw, at, RSZ_BITBLK);
        swap_words(r.raw, RSZ_BITBLK / 2);
        swap_long((uint16_t *)&r.bb.bi_pdata);
        fix_long(base, &r.bb.bi_pdata);
        far_put(at, r.raw, RSZ_BITBLK);
    }
}

/* THE IMAGE BITS GO TO FAR MEMORY, and the pool gets them back.
 *
 * A resource is loaded into the application pool -- 14 KB of bank $00 for
 * the desktop, its resource and everything resident beside it -- and
 * DESKTOP.RSC is 6,226 bytes of that.  A quarter of it is icon bitmaps,
 * which are the one part nothing in bank $00 has to reach: an ICONBLK
 * names its mask and its image in 32-bit fields, and gsx_blt has taken a
 * 32-bit address since phase 2, because that is what an MFDB holds.  So
 * the bits are copied up and the pool is wound back over them: 1,536
 * bytes, which is what a second desk accessory costs.
 *
 * tools/rsc.py puts the image block LAST in the file for this, so the
 * release is a wind-back of the tail and not a compaction of the middle
 * -- which would invalidate every offset rs_fixit has just fixed.
 *
 * IT ONLY MOVES WHAT IS PROVABLY REACHED THROUGH A 32-BIT FIELD.  A
 * resource with BITBLKs or free images keeps its bits in the pool, and
 * the reason is rs_gaddr: it answers an application with a NEAR address,
 * so a free image's bytes must be somewhere sixteen bits can name.  An
 * ICONBLK's cannot be asked for that way -- the application is given the
 * ICONBLK and reads the wide field itself.
 *
 * THE FAR BYTES COME BACK AT rs_free, wherever they are: the far heap
 * frees any block, not only its top (src/sys/farmem.c, phase 79; it was a
 * bump allocator before, and could give a block back only while nothing
 * lay above it).  So a dialog resource loaded and freed per use costs
 * nothing that lasts.  The records are PER SLOT -- a nested resource
 * freed first must not take the outer one's with it -- while
 * rs_imbase/rs_cibase answer for the last load placed (rs_farback). */
typedef struct {
    uint32_t base;              /* the block, 0 if none */
} FARBLK;
RS_BSS static uint32_t rs_imbase;      /* where they went, 0 if they stayed */
RS_BSS static uint16_t rs_imsize;
RS_BSS static FARBLK   rs_im[2];       /* by slot: [0] the resident, [1] the nested */

void rs_imaddr(uint32_t *base, uint16_t *len)
{
    *base = rs_imbase;
    *len = rs_imsize;
}

static void rs_imfar(uint8_t *mem, uint16_t im_off, uint16_t size)
{
    uint16_t im_len = (uint16_t)(size - im_off);
    uint16_t im_near;
    uint32_t base;
    WORD i;

    RSHDR h;

    hdr_get(rs_cur, &h);                /* the pool copy, fixed up: bank $00 */
    if (!im_len || h.rsh_nbb || h.rsh_nimages)
        return;                         /* see the note: not provably safe --
                                         * and nothing moved, so a resource
                                         * NESTED over another leaves the
                                         * outer's record of its own alone */
    /* ...AND ONLY WHEN THE IMAGE BLOCK IS THE TAIL OF THE FILE.  The pool
     * is wound back over it, so anything the header places at or above
     * rsh_imdata would go with it.  tools/rsc.py and the desktop's
     * resource put the bits last; a resource written by another tool
     * need not -- HypView's has no images at all and 2,632 bytes of its
     * tables above the offset, and moving those "images" put its objects
     * in far memory and the colour-icon records on top of them.  A file
     * laid out that way keeps its bits in the pool. */
    {
        /* the header as eighteen words: (offset word, count word, size)
         * for each table, and the strings' offset with no count */
        static const uint8_t lay[8][3] = {
            {1, 10, RSZ_OBJECT}, {2, 12, RSZ_TEDINFO},
            {3, 13, RSZ_ICONBLK}, {4, 14, RSZ_BITBLK},
            {5, 15, 4}, {8, 16, 4}, {9, 11, 4}, {6, 10, 0}
        };
        const UWORD *hw = (const UWORD *)&h;
        for (i = 0; i < 8; i++)
            if ((uint16_t)(hw[lay[i][0]] + hw[lay[i][1]] * lay[i][2]) > im_off)
                return;
    }
    rs_imbase = 0;
    rs_imsize = 0;
    base = far_alloc(im_len);
    if (!base)
        return;                         /* no far memory: leave them be */
    rs_im[rs_2 ? 1 : 0].base = base;
    im_near = (uint16_t)((uint16_t)mem + im_off);
    far_put(base, (const uint8_t *)im_near, im_len);
    for (i = 0; i < h.rsh_nib; i++) {
        ICONBLK *ib = addr_of(&h, (uint32_t)(uint16_t)mem, R_ICONBLK, i);
        ib->ib_pmask = base + (ib->ib_pmask - im_near);
        ib->ib_pdata = base + (ib->ib_pdata - im_near);
    }
    pool_release(im_near);
    rs_imbase = base;
    rs_imsize = im_len;
}

/* COLOUR ICONS: THE EXTENSION GOES FAR, AND ITS MONO HEADERS COME NEAR.
 *
 * A new-format resource (rsh_vrsn bit 2) carries, after its rsh_rssize
 * bytes, an array of 68000 LONGs -- the file's true length, the offset of
 * the colour-icon table or 0/-1 for none, further extensions, a 0 -- and
 * at that offset one LONG per CICONBLK ending in -1, then the CICONBLKs:
 * each an ICONBLK, a LONG count of colour forms, the mono bits, the mono
 * mask, twelve bytes of text, and the colour forms (EmuTOS
 * aes/gemrslib.c, get_ciconblkptr and fixup_all_ciconblks).  A G_CICON
 * object's ob_spec is an INDEX into that table.
 *
 * MControl's extension is 34,752 bytes and HypView's 21,176, against a
 * pool of 14,336: it has no business there.  So it is streamed to far
 * memory through a slice of the pool, and only what the object library
 * reads through a near pointer comes back down -- one CICON_NEAR per
 * icon: the ICONBLK, its mask and bits named by far address exactly as a
 * mono icon's are once rs_imfar has moved them, its text beside it, and
 * where its colour forms are for the day objc_draw selects one.  They are
 * taken AFTER rs_imfar has wound the pool back, so they sit where the
 * mono images were and cost nothing extra when there were images to
 * move.  Like the image bits, the far block is app_free's to reclaim. */
/* CICON_NEAR is in aes.h, where objc.c reads it. */

#define CICON_MAX   256                 /* a table longer than this is not one */
#define CICON_BYTES 128                 /* one plane of the biggest colour form
                                         * drawn, 32 x 32; a bigger one draws
                                         * its mono form */

RS_BSS uint32_t rs_cibase;                     /* where the extension went, 0 if none */
RS_BSS uint16_t rs_cisize;
RS_BSS static FARBLK   rs_ci[2];               /* by slot, as rs_im */

/* Give a slot's far blocks back -- wherever they are: the heap frees any
 * block, not just its top (phase 79).  `slot` is 1 or 2, as rs_1/rs_2
 * are named. */
static void rs_farback(WORD slot)
{
    FARBLK *f = &rs_ci[slot - 1];
    if (f->base) {
        far_free(f->base);
        if (rs_cibase == f->base)
            rs_cibase = rs_cisize = 0;
        f->base = 0;
    }
    f = &rs_im[slot - 1];
    if (f->base) {
        far_free(f->base);
        f->base = 0;
    }
}

/* A 4-plane form in the ST's plane order -- each plane's rows whole, one
 * after the other -- turned in place into this screen's chunky pixels: a
 * nibble a pixel, the left one high, plane 0 its lowest bit.  The plane
 * bits ARE the hardware pen, because the VDI keeps the ST's pen order in
 * hardware (src/vdi/dev_vbxe.c, map_col), so nothing is looked up.  Through
 * two pool scratch buffers of `bytes` * 4, the caller's. */
static void rs_chunky(uint32_t far, uint16_t wb, uint16_t h,
                      uint8_t *planes, uint8_t *out)
{
    uint16_t bytes = (uint16_t)(wb * h), r, x, p;

    far_get(planes, far, (uint16_t)(bytes * 4));
    for (r = 0; r < h; r++) {
        uint8_t *o = out + r * (wb * 4);
        for (x = 0; x < (uint16_t)(wb * 8); x++) {
            uint8_t v = 0, m = (uint8_t)(0x80 >> (x & 7));
            uint16_t at = (uint16_t)(r * wb + (x >> 3));
            for (p = 0; p < 4; p++)
                if (planes[p * bytes + at] & m)
                    v = (uint8_t)(v | (1 << p));
            if (x & 1)
                o[x >> 1] = (uint8_t)(o[x >> 1] | v);
            else
                o[x >> 1] = (uint8_t)(v << 4);
        }
    }
    far_put(far, out, (uint16_t)(bytes * 4));
}

static uint32_t rd_long(uint32_t far)   /* a 68000 LONG, from far memory */
{
    uint8_t b[4];
    far_get(b, far, 4);
    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16)
         | ((uint32_t)b[2] << 8) | b[3];
}

/* ---- the file, or a copy of it (phase 120) -------------------------------
 *
 * THE DESKTOP'S RESOURCES ARE KEPT, PURGEABLE.  Every return to the desktop
 * read DESKTOP.RSC from the disk again -- 10 KB, which on a floppy is
 * seconds -- and every dialog it puts up reads PREFS.RSC.  So the bytes of
 * a resource file the desktop loads are kept in far memory after it is
 * loaded, at purge level 2 (src/sys/farmem.h): a copy to load from next
 * time, given up the moment anything needs the room.
 *
 * ONLY THE DESKTOP'S, which is to say only the system directory's: a
 * program's resource may be on a floppy the person is about to change,
 * and nothing here would know.  The desktop's disk is the one gem4xe runs
 * from.  And any GEMDOS write, delete or rename, or a DOS command, throws
 * the whole cache away (rs_cache_flush, from src/sys/gemdos.c), because a
 * copy that might be older than the file is worse than no copy.
 *
 * WHAT IS KEPT IS THE FILE, not the loaded resource: rs_fixit and the
 * program change a loaded resource -- every pointer, every ob_state -- and
 * rsrc_load must hand out a fresh one.  So the copy is read through as a
 * file would be, by rs_rd, and loading from it is a far-to-far copy and
 * the same fixups. */
#ifdef __CALYPSI_TARGET_6502__
/* THE 6502'S COPIES are src/sys6502/keep6502.c's, in another bank: here
 * is only the reading of one. */
#include "../sys6502/keep6502.h"
RS_BSS static int16_t  rs_fd;           /* the file, when there is no copy */
RS_BSS static uint32_t rs_src;          /* ...and the copy */
RS_BSS static uint16_t rs_pos, rs_len;

void rs_cache_flush(void) { keep6(KEEP_FLUSH, 0); }

static WORD rs_open(const char *cio)
{
    rs_src = keep6(KEEP_RSC, (uint16_t)cio);
    if (rs_src) {
        rs_len = far_rd16(rs_src + KEEP_RSCLEN);
        rs_pos = 0;
        return 1;
    }
    rs_fd = cio_open(cio, CIO_A_READ, 0);
    return rs_fd >= 0;
}

static void rs_close(void)
{
    if (rs_src)
        keep6(KEEP_RSCEND, rs_src);
    else
        cio_close(rs_fd);
    rs_src = 0;
}

static uint8_t rs_rd(void *buf, uint16_t n, uint16_t *got)
{
    uint32_t at;

    if (!rs_src)
        return cio_read(rs_fd, buf, n, got);
    if (n > (uint16_t)(rs_len - rs_pos))
        n = (uint16_t)(rs_len - rs_pos);
    at = rs_src + KEEP_RSCAT;
    at += rs_pos;
    far_get((uint8_t *)buf, at, n);
    rs_pos = (uint16_t)(rs_pos + n);
    *got = n;
    return rs_pos < rs_len ? CIO_OK : CIO_OK_EOF;
}
#else
#define RC_MAX      4
#define RC_LEVEL    2                   /* purge level: before the desktop's
                                         * own program file, which is 1 */

/* THE INDEX IS 32 BYTES OF ZWIN, not a table in far memory: an address and
 * a hash of the CIO name for each copy.  The names that ever go in are the
 * desktop's own two or three; a 32-bit FNV-1a of each is as good as the
 * name.  And a table block would have been one more far block for every
 * gate's model of the heap to place (tools/farref.py) -- the copies
 * themselves are taken at the TOP of the heap for the same reason, as
 * phase 94's unpack span is, so that nothing the models place low moves. */
ZWIN static uint32_t rc_addr[RC_MAX], rc_hash[RC_MAX];
ZWIN static uint16_t rc_next;           /* the one to give up when full */
ZWIN uint16_t rc_hits, rc_fills;        /* loads from a copy, and copies made */

ZWIN static int16_t  rs_fd;             /* the file, when there is no copy */
ZWIN static uint32_t rs_src, rs_pos, rs_len;     /* ...and the copy */

static uint32_t rc_name(const char *cio)
{
    uint32_t h = 0x811C9DC5UL;
    while (*cio) {
        h ^= (uint8_t)*cio++;
        h *= 0x01000193UL;
    }
    return h ? h : 1;                   /* 0 is an empty entry */
}

static uint32_t rc_get(const char *cio)
{
    uint32_t h = rc_name(cio);
    uint16_t i;

    for (i = 0; i < RC_MAX; i++)
        if (rc_addr[i] && rc_hash[i] == h)
            return rc_addr[i];
    return 0;
}

extern int16_t g4z_unpack(uint32_t src, uint32_t dst, uint32_t count);

/* A SQUEEZED FILE (phase 152): "G4A" 6, its length, one G4Z stream, as a
 * squeezed program is (src/sys/app.c, format 6; tools/squeeze.py).  The
 * floppy that boots a DOS 2 carries DESKTOP.RSC so, 11 sectors where it
 * was 28.  A resource cannot begin so -- its first word is a version, 0
 * to 3, high byte first -- so the test cannot take a real one.  Unpacked
 * here, at the top as the copy is, the copy is the file as it was before
 * it was squeezed, and nothing after this knows.  Only the desktop's
 * resources come through here.  A squeezed one read straight from the
 * disk -- a program's, or the desktop's when there is no room for a copy
 * -- is refused by rs_load on its first three bytes: taken as a resource
 * it ran off into a BRK.  0 when there is no room. */
static uint32_t rc_unsqueeze(uint32_t low, uint32_t len)
{
    uint32_t n, wide;

    if (len <= 8 || far_read8(low) != 'G' || far_read8(low + 1) != '4'
        || far_read8(low + 2) != 'A' || far_read8(low + 3) != 6)
        return low;
    n = (uint32_t)far_read8(low + 4) | ((uint32_t)far_read8(low + 5) << 8)
        | ((uint32_t)far_read8(low + 6) << 16)
        | ((uint32_t)far_read8(low + 7) << 24);
    wide = far_alloc_top(n);
    if (wide && g4z_unpack(low + 8, wide, n) != 0) {
        far_free(wide);
        wide = 0;
    }
    far_free(low);
    return wide;
}

/* The file read whole into a copy of its own, the system's -- it outlives
 * the program that asked -- at the top of the heap; or 0 when there is no
 * room or no file. */
static uint32_t rc_fill(const char *cio)
{
    uint8_t keep = far_owner, keept = far_tag;
    uint32_t low = 0, len = 0, top, copy;   /* copy: not `low`, whose address
                                             * is taken, for rc_unsqueeze's
                                             * two returns (B9, tools/ccbug) */
    uint16_t i;

    far_owner = 0;
    far_tag = 0;
    if (far_read_file(cio, &low, &len) != APP_OK)
        low = 0;
    top = low ? far_alloc_top(len) : 0;
    if (top) {                          /* moved up, out of the way */
        far_copy_span(top, low, len);
        far_free(low);
        low = top;
    }
    copy = low ? rc_unsqueeze(low, len) : 0;
    far_owner = keep;
    far_tag = keept;
    if (!copy)
        return 0;
    for (i = 0; i < RC_MAX && rc_addr[i]; i++)
        ;
    if (i == RC_MAX) {                  /* full: the oldest goes */
        i = rc_next;
        rc_next = (uint16_t)((rc_next + 1) % RC_MAX);
        far_free(rc_addr[i]);
    }
    rc_addr[i] = copy;
    rc_hash[i] = rc_name(cio);
    rc_fills++;
    return copy;
}

/* far_purge_hook's, through the shell's (src/aes/shel.c): a copy that was
 * purged is forgotten, since its address may be given out again. */
void rs_cache_purged(uint32_t addr)
{
    uint16_t i;

    for (i = 0; i < RC_MAX; i++)
        if (rc_addr[i] == addr)
            rc_addr[i] = 0;
}

void rs_cache_flush(void)
{
    uint16_t i;

    for (i = 0; i < RC_MAX; i++) {
        if (rc_addr[i])
            far_free(rc_addr[i]);
        rc_addr[i] = 0;
    }
}

/* Open the resource: its copy, kept from before or made now if it is the
 * desktop's, else the file.  The copy is set unpurgeable while it is being
 * read, since loading takes far memory and must not purge its own source. */
static WORD rs_open(const char *cio)
{
    rs_src = 0;
    if (OWN_KIND(far_tag) == OWN_DESK) {
        rs_src = rc_get(cio);
        if (rs_src)
            rc_hits++;
        else
            rs_src = rc_fill(cio);
    }
    if (rs_src) {
        rs_len = far_size(rs_src);
        far_set_purge(rs_src, 0);
        rs_pos = 0;
        return 1;
    }
    rs_fd = cio_open(cio, CIO_A_READ, 0);
    return rs_fd >= 0;
}

static void rs_close(void)
{
    if (rs_src)
        far_set_purge(rs_src, RC_LEVEL);
    else
        cio_close(rs_fd);
    rs_src = 0;
}

/* cio_read's answers, from whichever it is. */
static uint8_t rs_rd(void *buf, uint16_t n, uint16_t *got)
{
    uint32_t left;

    if (!rs_src)
        return cio_read(rs_fd, buf, n, got);
    left = rs_len - rs_pos;
    if ((uint32_t)n > left)
        n = (uint16_t)left;
    /* _span: the copy is far_read_file's, which may cross a bank, and a
     * far pointer's own arithmetic wraps to the foot of its bank there --
     * DESKICON.RSC's colour icons read as nonsense and the walk over them
     * never ended (test-m18). */
    far_copy_span((uint32_t)(uint16_t)buf, rs_src + rs_pos, n);
    rs_pos += n;
    *got = n;
    return rs_pos < rs_len ? CIO_OK : CIO_OK_EOF;
}

#endif

/* The resource is positioned just past the rsh_rssize bytes already in
 * `h`.  1 on success; 0 and nothing of the pool kept on any failure. */
static WORD rs_cicons(const RSHDR *h, uint32_t rbase, uint16_t size)
{
    uint8_t ext[8], st;
    uint16_t got, n, i, mark, slice, k, bytes;
    uint32_t true_len, tab, ext_len, base, p, remaining, at;
    CICON_NEAR *near;
    uint8_t *buf;

    if (rs_rd(ext, sizeof ext, &got) != CIO_OK || got != sizeof ext)
        return 0;
    true_len = ((uint32_t)ext[0] << 24) | ((uint32_t)ext[1] << 16) | ((uint32_t)ext[2] << 8) | ext[3];
    tab      = ((uint32_t)ext[4] << 24) | ((uint32_t)ext[5] << 16) | ((uint32_t)ext[6] << 8) | ext[7];
    if (tab == 0 || tab == 0xFFFFFFFFUL)
        return 1;                       /* new format, no colour icons: an
                                         * outer resource's record stands */
#ifdef __CALYPSI_TARGET_6502__
    /* Colour icons keep a near table (CICON_NEAR) for as long as the
     * resource is loaded, and the 6502's pool is a call's scratch only
     * (src/sys6502/abistub6502.c): refused whole, as before it had one. */
    return 0;
#endif
    if (true_len <= (uint32_t)size + sizeof ext || tab < size)
        return 0;
    ext_len = true_len - size;
    rs_cibase = 0;
    rs_cisize = 0;
    base = far_alloc(ext_len);
    if (!base)
        return 0;
    rs_ci[rs_2 ? 1 : 0].base = base;
    far_put(base, ext, sizeof ext);

    /* the rest of it, through a slice of what the pool has spare */
    mark = pool_mark();
    slice = pool_room();
    slice = slice > 2048 ? 2048 : (uint16_t)(slice & ~1);
    if (slice < 64)
        return 0;
    buf = pool_alloc(slice, 2);
    if (!buf)
        return 0;
    p = base + sizeof ext;
    remaining = ext_len - sizeof ext;
    while (remaining) {
        k = remaining > slice ? slice : (uint16_t)remaining;
        st = rs_rd(buf, k, &got);
        if ((st != CIO_OK && st != CIO_OK_EOF) || got == 0) {
            pool_release(mark);
            return 0;
        }
        far_put(p, buf, got);
        p += got;
        remaining -= got;
    }
    pool_release(mark);

    /* One running far address walks the whole extension: the table up to
     * its -1, then each CICONBLK's header, bits, mask, text and forms in
     * the order the file has them.  (A file offset is `at - base + size`;
     * nothing below needs one.) */
    at = base + (tab - size);
    for (n = 0; n < CICON_MAX && rd_long(at) != 0xFFFFFFFFUL; n++)
        at += 4;
    if (n == 0 || n == CICON_MAX)
        return 0;
    at += 4;                            /* past the -1: the first CICONBLK */
    near = pool_alloc((uint16_t)(n * sizeof(CICON_NEAR)), 2);
    if (!near)
        return 0;

    for (i = 0; i < n; i++) {
        CICON_NEAR *c = &near[i];
        uint32_t num;
        far_get((uint8_t *)&c->ib, at, sizeof(ICONBLK));
        swap_words((uint8_t *)&c->ib + 12, 11); /* the WORDs after the
                                                 * three (junk) LONGs */
        num = rd_long(at + sizeof(ICONBLK));
        bytes = (uint16_t)((c->ib.ib_wicon / 16) * c->ib.ib_hicon * 2);
        at += sizeof(ICONBLK) + 4;      /* the mono bits... */
        c->ib.ib_pdata = at;
        at += bytes;                    /* ...the mono mask... */
        c->ib.ib_pmask = at;
        at += bytes;                    /* ...the text, copied near... */
        far_get((uint8_t *)c->text, at, CICON_FTEXT);
        c->text[CICON_FTEXT] = 0;       /* twelve characters and no 0 is */
        c->text[CICON_FTEXT + 1] = 0;   /* how the Falcon's are written */
        c->ib.ib_ptext = (uint16_t)c->text;
        at += CICON_FTEXT;              /* ...and the colour forms */
        c->col4 = 0;
        c->sel4 = 0;
        for (k = 0; k < num; k++) {     /* step over each: planes is the
                                         * high word of the first LONG */
            uint16_t planes = (uint16_t)(rd_long(at) >> 16);
            uint32_t sel = rd_long(at + 10);
            if (planes == 4 && !c->col4 && bytes <= CICON_BYTES) {
                c->col4 = at + 22;      /* image, then its mask */
                if (sel)
                    c->sel4 = at + 22 + (uint32_t)bytes * 5;
            }
            at += 22 + (uint32_t)bytes * planes + bytes;
            if (sel)
                at += (uint32_t)bytes * planes + bytes;
        }
    }

    /* the 4-plane images to chunky, once, here rather than at every draw
     * -- EmuTOS transforms them at load too (gemrslib.c) */
    {
        uint16_t m2 = pool_mark();
        uint8_t *pl = pool_alloc(CICON_BYTES * 4, 2);
        uint8_t *ch = pool_alloc(CICON_BYTES * 4, 2);
        if (!pl || !ch) {
            pool_release(m2);
            return 0;
        }
        for (i = 0; i < n; i++) {
            CICON_NEAR *c = &near[i];
            uint16_t wb = (uint16_t)(c->ib.ib_wicon / 8);
            if (c->col4)
                rs_chunky(c->col4, wb, (uint16_t)c->ib.ib_hicon, pl, ch);
            if (c->sel4)
                rs_chunky(c->sel4, wb, (uint16_t)c->ib.ib_hicon, pl, ch);
        }
        pool_release(m2);
    }

    /* the objects: an index becomes the near record's address -- through
     * the far accessors, since the resource itself may be in the pool or,
     * since phase 87, in far memory (rs_load) */
    for (i = 0; i < h->rsh_nobs; i++) {
        uint32_t oa = addr_at(h, rbase, R_OBJECT, i), spec;
        uint8_t ty[2];
        far_get(ty, oa + 6, 2);
        if (ty[0] == G_CICON) {
            spec = rd_native(oa + 12);
            if (spec >= n)
                return 0;
            wr_native(oa + 12, (uint32_t)(uint16_t)&near[spec]);
        }
    }
    rs_cibase = base;
    rs_cisize = (uint16_t)ext_len;
    return 1;
}

void rs_ciaddr(uint32_t *base, uint16_t *len)
{
    *base = rs_cibase;
    *len = rs_cisize;
}

WORD rs_load(const char *name, WORD wants_far)
{
    RSHDR hdr, raw;
    char cio[CIO_NAME_MAX + 1];
    uint16_t got, size, mark;
    uint8_t *mem;
    uint32_t base;
    WORD ok, gofar, far = 0;

    if (rs_1 && rs_2)               /* one resident and one nested is all */
        return 0;
    sh_cioname(name, cio);          /* A:\X.RSC -> D1:X.RSC */
    if (!rs_open(cio))
        return 0;
    if (rs_rd(&raw, sizeof raw, &got) != CIO_OK || got != sizeof raw) {
        rs_close();
        return 0;
    }
    if (((const uint8_t *)&raw)[0] == 'G' && ((const uint8_t *)&raw)[1] == '4'
        && ((const uint8_t *)&raw)[2] == 'A') {
        rs_close();                 /* squeezed: only the cache unpacks one */
        return 0;
    }
    hdr = raw;                      /* the file's header, read for its size */
    swap_words(&hdr, sizeof hdr / 2);
    size = hdr.rsh_rssize;
    if (size < sizeof hdr) {
        rs_close();
        return 0;
    }
    /* WHERE A RESOURCE GOES, and why the pool is the second choice rather
     * than the first.  The pool is 14,336 bytes of bank $00 -- what is
     * left of the Atari's first 64 KB after the OS, this program's near
     * code and data, zwin and the MEMAC window (src/gem4xe.scm) -- and it
     * is shared by the desktop, every accessory and every program's near
     * region.  Far memory is 14.9 MB.  A resource is read once and then
     * walked by pointer, which a 32-bit pointer does as well as a 16-bit
     * one, so a caller that HOLDS 32-bit pointers has no reason to spend
     * bank $00 on one.
     *
     * So: far whenever the caller said it can take a far address, not
     * merely when the file would not fit.  This was the fallback until
     * 2026-09-19, which meant a small resource always landed in the pool
     * and the pool ran out with 14 MB unused -- two accessories beside
     * the desktop did not fit, and qed had to replace the desktop rather
     * than launch beside it.
     *
     * A new-format resource -- one with colour icons -- goes far too
     * since phase 87: rs_cicons reaches its objects through far
     * addresses, and only its small near records come into the pool.
     * The desktop's DESKICON.RSC is 10.6 KB before its icons, more than
     * a launched program's share of the pool. */
    mark = pool_mark();
    gofar = wants_far;
    mem = gofar ? NULL : pool_alloc(size, 2);
    if (mem) {
        base = (uint32_t)(uint16_t)mem;
        memcpy(mem, &raw, sizeof raw);  /* rs_fixit takes the file as it is */
        {
            uint8_t st = rs_rd(mem + sizeof raw, (uint16_t)(size - sizeof raw), &got);
            if ((st != CIO_OK && st != CIO_OK_EOF) || got != size - sizeof raw) {
                rs_close();
                pool_release(mark);
                return 0;
            }
        }
    } else if (gofar) {
        /* THE FAR PATH, taken whenever the caller can receive a far
         * address (docs/far-trees.md, "who may receive a far address": a
         * small-data program never gets here, because its kit passes no
         * int_in and aes_entry zeroes them).  One far_alloc, so the whole
         * resource is inside one bank and tree[obj] is safe to index --
         * far pointer arithmetic does not carry into the bank byte.
         * Streamed up through a small buffer, because a resource that
         * wanted the pool is exactly what there may be no room for. */
        uint8_t buf[128];
        uint16_t left, n, off;

        base = far_alloc(size);
        if (!base) {
            rs_close();
            return 0;
        }
        far_put(base, (const uint8_t *)&raw, sizeof raw);
        off = sizeof raw;
        left = (uint16_t)(size - sizeof raw);
        while (left) {
            uint8_t st;
            n = left < sizeof buf ? left : (uint16_t)sizeof buf;
            st = rs_rd(buf, n, &got);
            if ((st != CIO_OK && st != CIO_OK_EOF) || got != n) {
                rs_close();
                far_free(base);
                return 0;
            }
            far_put(base + off, buf, n);
            off = (uint16_t)(off + n);
            left = (uint16_t)(left - n);
        }
        far = 1;
    } else {
        rs_close();
        return 0;
    }
    if (rs_1) {                     /* nested: rs_cur now answers with it */
        rs_2 = base;  rs_2mark = mark;  rs_2far = far ? base : 0;
    } else {
        rs_1 = base;  rs_1mark = mark;  rs_1far = far ? base : 0;
    }
    rs_fixit(base);
    ok = 1;
    if (!far)
        rs_imfar(mem, hdr.rsh_imdata, size);
    /* the colour icons, if the file has the extension for them: it is
     * still positioned just past the rsh_rssize bytes */
    if (hdr.rsh_vrsn & NEW_FORMAT_RSC) {
        RSHDR nh;
        hdr_get(base, &nh);             /* native, as rs_fixit left it */
        ok = rs_cicons(&nh, base, size);
    }
    rs_close();
    if (!ok) {                      /* refused whole: nothing half-loaded */
        WORD slot = rs_2 ? 2 : 1;
        if (rs_2)
            rs_2 = 0;
        else
            rs_1 = 0;
        rs_farback(slot);
        pool_release(mark);
        return 0;
    }
    return 1;
}

/* rsrc_rcfix (AES 4, Compendium p.435; phase 124): a resource the program
 * already holds -- the .RSC file's bytes, as rsh2c and the Resource
 * Construction Set write them into a program, in its own memory, bank $00
 * or far -- fixed up and made its resource, as rs_load makes a file's.
 *
 * What rs_load does once it has read the file, less what only a READ
 * resource needs: the images are not moved out of the pool, because they
 * were never in it, and rsrc_free gives nothing back, because the memory
 * is the program's -- the slot's mark is past the top of the pool, which
 * pool_release takes as nothing to release, and there is no far block.
 * Refused, 0: a third resource, a header that is not one, and a resource
 * with colour icons, whose extension rs_cicons reads from the open file.
 *
 * 1 when it is done.  MultiTOS's dispatcher answers TRUE (GEMBIND.C);
 * the Compendium says 0 is success, which is the opposite of every other
 * AES call and of the AES its programs ran on. */
WORD rs_rcfix(uint32_t base)
{
    RSHDR hdr;

    if (rs_1 && rs_2)
        return 0;
    far_get((uint8_t *)&hdr, base, sizeof hdr);
    swap_words(&hdr, sizeof hdr / 2);
    if (hdr.rsh_rssize < sizeof hdr || (hdr.rsh_vrsn & NEW_FORMAT_RSC))
        return 0;
    if (rs_1) {
        rs_2 = base;  rs_2mark = 0xFFFF;  rs_2far = 0;
    } else {
        rs_1 = base;  rs_1mark = 0xFFFF;  rs_1far = 0;
    }
    rs_fixit(base);
    return 1;
}

/* A PROGRAM THAT STAYS KEEPS WHAT IT LOADED, AND GIVES UP THE CLAIM.
 *
 * A control panel module and an AUTO program are RUN, in whatever
 * process the shell is in at the time -- record 0, the one the desktop
 * is about to be started in -- and end with Ptermres, below the keep
 * mark, so the resource a module loads at its cpx_init is permanent,
 * which is right: the module holds pointers into it for the life of the
 * machine.  What was wrong was that record 0 went on CLAIMING it.  The
 * desktop's own DESKTOP.RSC then became the nested resource, and every
 * nested load after it -- PREFS.RSC, for Set preferences, DOS command, a
 * .TTP's parameters and Install application -- was refused as a third,
 * and reported as "PREFS.RSC is not on the disk" (docs/phase61.md).
 *
 * So the shell takes the process's slots before it runs such a program
 * and puts them back after: what the program loaded stays where it is,
 * and belongs to nobody -- as an accessory's resource belongs to the
 * accessory's own process and never to the desktop's.  The far blocks
 * the loader tracks per SLOT are forgotten too, not released: they are
 * below the keep mark with the rest. */
void rs_hold(RSHOLD *h)
{
    h->r1 = rs_1;  h->m1 = rs_1mark;  h->f1 = rs_1far;
    h->r2 = rs_2;  h->m2 = rs_2mark;  h->f2 = rs_2far;
}

void rs_unclaim(const RSHOLD *h)
{
    WORD i;

    if (rs_1 != h->r1 || rs_2 != h->r2)
        for (i = 0; i < 2; i++) {
            rs_ci[i].base = 0;
            rs_im[i].base = 0;
        }
    rs_1 = h->r1;  rs_1mark = h->m1;  rs_1far = h->f1;
    rs_2 = h->r2;  rs_2mark = h->m2;  rs_2far = h->f2;
}

uint32_t rs_loaded(void)
{
    return rs_cur;
}

void rs_header(RSHDR *h)
{
    if (rs_cur)
        hdr_get(rs_cur, h);
    else
        memset(h, 0, sizeof *h);
}

WORD rs_free(void)
{
    if (rs_2) {                     /* the nested one first: LIFO */
        if (rs_2far)
            far_free(rs_2far);
        else
            pool_release(rs_2mark);
        rs_2 = 0;
        rs_2far = 0;
        rs_farback(2);
        return 1;
    }
    if (!rs_1)
        return 0;
    if (rs_1far)
        far_free(rs_1far);
    else
        pool_release(rs_1mark);
    rs_1 = 0;
    rs_1far = 0;
    rs_farback(1);
    return 1;
}

WORD rs_gaddr(UWORD rtype, UWORD rindex, uint32_t *paddr)
{
    RSHDR h;
    uint32_t a;
    if (!rs_cur)
        return 0;
    hdr_get(rs_cur, &h);
    a = addr_at(&h, rs_cur, rtype, rindex);
    *paddr = a;
    return a != 0xFFFFFFFFUL;
}

WORD rs_saddr(UWORD rtype, UWORD rindex, uint32_t addr)
{
    RSHDR h;
    uint32_t a;
    if (!rs_cur)
        return 0;
    hdr_get(rs_cur, &h);
    a = addr_at(&h, rs_cur, rtype, rindex);
    if (a == 0xFFFFFFFFUL)
        return 0;
    wr_native(a, addr);
    return 1;
}
