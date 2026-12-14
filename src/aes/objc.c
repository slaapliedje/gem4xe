/* objc.c -- the AES object library: tree walking, drawing, hit testing,
 * state changes and field editing (EmuTOS aes/gemoblib.c, gemobjop.c,
 * gemobed.c).
 *
 * objc_draw is the centre of the AES.  Everything visible in GEM -- dialogs,
 * menus, the desktop, window contents -- is an object tree drawn by this, so
 * it is the piece worth getting exactly right before anything above it, and
 * "exactly" is meant literally: the host reference in tools/aesref.py mirrors
 * every branch here, and the m4 gate compares pixels.
 *
 * Nothing in this file touches a pixel.  Drawing goes through graf.c, which
 * goes through the VDI parameter block exactly as an application would; the
 * AES has no private path to the screen, which is what keeps the device seam
 * meaningful.
 */
#include "portab.h"
#include "aes.h"
#include "../vdi/vdi.h"
#include "../sys/zwin.h"
#include "../sys/farmem.h"      /* far_get/far_strget/far_strput, below */
#include "../sys/gemdos.h"      /* gd_keep, for G4_DESKICON */

/* GEM's scratch strings for formatting and editing a field (the D structure
 * in the donor).  A field longer than MAX_LEN-1 is out of contract. */
ZWIN static char g_rawstr[MAX_LEN];
ZWIN static char g_tmpstr[MAX_LEN];
ZWIN static char g_valstr[MAX_LEN];
ZWIN static char g_fmtstr[MAX_LEN];

/* The TEDINFO of the field being edited, shared by ob_edit's helpers. */
static TEDINFO edblk;

/* ---- tiny string helpers ----------------------------------------------
 * Local rather than <string.h> so the AES stays free of the C library; the
 * copies are bounded, which the donor's are not. */

static WORD str_len(const char *s)
{
    WORD n = 0;
    while (s[n])
        n++;
    return n;
}

/* Copy at most MAX_LEN-1 characters; returns the length copied. */
static WORD str_cpy(char *dst, const char *src)
{
    WORD n = 0;
    while (src[n] && n < MAX_LEN - 1) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = 0;
    return n;
}

/* ---- addresses in ob_spec ---------------------------------------------
 * ob_spec is a 32-bit GEM address, and ALL TWENTY-FOUR BITS OF IT MATTER:
 * a resource loads into far memory for any program that can hold a 24-bit
 * address -- whatever its size -- and its strings, TEDINFOs and BITBLKs
 * are addressed there (docs/phase47.md, src/aes/rsrc.c).  This
 * comment used to say the opposite -- "everything the AES reaches lives
 * in bank $00, so the low 16 bits are the pointer" -- which was true
 * before far trees and is what mn_text was still doing afterwards, with
 * the bank thrown away and the copy landing on the DOS. */

#ifdef __CALYPSI_TARGET_6502__
#define SPEC_PTR(spec)  ((uint32_t)(spec))       /* the address is all there is */
#define SPEC_RD32(spec) far_rd32((uint32_t)(spec))
#else
#define SPEC_PTR(spec)  ((void FAR *)(uint32_t)(spec))
#define SPEC_RD32(spec) (*(const uint32_t FAR *)SPEC_PTR(spec))
#endif

#ifdef __CALYPSI_TARGET_6502__
static volatile uint8_t ob_zero;        /* 0: see ob_change */
#endif

static uint32_t ob_getspec(OBCTREE tree, WORD obj)
{
    uint32_t spec = OB_GET(tree, obj, ob_spec);
    if (OB_GET(tree, obj, ob_flags) & INDIRECT)
        spec = SPEC_RD32(spec);
    return spec;
}

/* ---- tree structure ---------------------------------------------------- */

/* The parent of obj, found by walking the sibling chain to the object whose
 * ob_tail points back at us: GEM stores no parent link. */
WORD ob_get_par(OBTREE tree, WORD obj)
{
    WORD pobj;

    if (obj == ROOT)
        return NIL;
    pobj = OB_GET(tree, obj, ob_next);
    if (pobj != NIL) {
        while (OB_GET(tree, pobj, ob_tail) != obj) {
            obj = pobj;
            pobj = OB_GET(tree, obj, ob_next);
        }
    }
    return pobj;
}

/* The sibling before obj under parent, or NIL if obj is the first. */
static WORD get_prev(OBCTREE tree, WORD parent, WORD obj)
{
    WORD pobj, nobj;

    pobj = OB_GET(tree, parent, ob_head);
    if (pobj == obj)
        return NIL;
    for (;;) {
        nobj = OB_GET(tree, pobj, ob_next);
        if (nobj == obj)
            return pobj;
        if (nobj == parent)
            return NIL;
        pobj = nobj;
    }
}

/* Screen position of obj: its own ob_x/ob_y plus every ancestor's. */
void ob_offset(OBTREE tree, WORD obj, WORD *px, WORD *py)
{
    WORD x = 0, y = 0;

    do {
        x = (WORD)(x + OB_GET(tree, obj, ob_x));
        y = (WORD)(y + OB_GET(tree, obj, ob_y));
        obj = ob_get_par(tree, obj);
    } while (obj != NIL);
    *px = x;
    *py = y;
}

void ob_actxywh(OBTREE tree, WORD obj, GRECT *pt)
{
    ob_offset(tree, obj, &pt->g_x, &pt->g_y);
    pt->g_w = OB_GET(tree, obj, ob_width);
    pt->g_h = OB_GET(tree, obj, ob_height);
}

void ob_relxywh(OBTREE tree, WORD obj, GRECT *pt)
{
    pt->g_x = OB_GET(tree, obj, ob_x);
    pt->g_y = OB_GET(tree, obj, ob_y);
    pt->g_w = OB_GET(tree, obj, ob_width);
    pt->g_h = OB_GET(tree, obj, ob_height);
}

/* ---- editing the tree: what the window manager does to W_TREE ----------- */

/* Make child the last child of parent. */
void ob_add(OBTREE tree, WORD parent, WORD child)
{
    WORD ptail;

    if (parent == NIL || child == NIL)
        return;
    OB_SET(tree, child, ob_next, parent);
    ptail = OB_GET(tree, parent, ob_tail);
    if (ptail == NIL)
        OB_SET(tree, parent, ob_head, child);
    else
        OB_SET(tree, ptail, ob_next, child);
    OB_SET(tree, parent, ob_tail, child);
}

/* Unlink obj from its parent's chain (the object itself is untouched).
 * FALSE for the root, or an object that is not in its parent's chain. */
WORD ob_delete(OBTREE tree, WORD obj)
{
    WORD parent, prev, nextsib;

    if (obj == ROOT)
        return FALSE;
    nextsib = OB_GET(tree, obj, ob_next);
    parent = ob_get_par(tree, obj);
    if (OB_GET(tree, parent, ob_head) == obj) {
        if (OB_GET(tree, parent, ob_tail) == obj) {
            nextsib = NIL;
            OB_SET(tree, parent, ob_tail, NIL);
        }
        OB_SET(tree, parent, ob_head, nextsib);
    } else {
        prev = get_prev(tree, parent, obj);
        if (prev == NIL)
            return FALSE;
        OB_SET(tree, prev, ob_next, nextsib);
        if (OB_GET(tree, parent, ob_tail) == obj)
            OB_SET(tree, parent, ob_tail, prev);
    }
    return TRUE;
}

/* Move mov_obj to position new_pos among its siblings: 0 is the first
 * (drawn first, so at the back), NIL the last (drawn last, on top). */
WORD ob_order(OBTREE tree, WORD mov_obj, WORD new_pos)
{
    WORD parent, chg_obj, ii;

    if (mov_obj == ROOT)
        return FALSE;
    parent = ob_get_par(tree, mov_obj);
    ob_delete(tree, mov_obj);
    chg_obj = OB_GET(tree, parent, ob_head);
    /* An only child: nothing to order against.  The donor would index
     * tree[NIL] for new_pos == NIL, and for 0 leave it without its parent
     * link or the tail set; it simply goes back as the only child. */
    if (chg_obj == NIL) {
        ob_add(tree, parent, mov_obj);
        return TRUE;
    }
    if (new_pos == 0) {
        OB_SET(tree, mov_obj, ob_next, chg_obj);
        OB_SET(tree, parent, ob_head, mov_obj);
    } else {
        if (new_pos == NIL) {
            chg_obj = OB_GET(tree, parent, ob_tail);
        } else {
            for (ii = 1; ii < new_pos; ii++)
                chg_obj = OB_GET(tree, chg_obj, ob_next);
        }
        OB_SET(tree, mov_obj, ob_next, OB_GET(tree, chg_obj, ob_next));
        OB_SET(tree, chg_obj, ob_next, mov_obj);
    }
    if (OB_GET(tree, mov_obj, ob_next) == parent)
        OB_SET(tree, parent, ob_tail, mov_obj);
    return TRUE;
}

/* Visit every object from `this` to (not including) `last`, depth-first,
 * no deeper than maxdep below the start, calling routine(tree, obj, x, y)
 * with the object's screen position.  Iterative, the way the donor does it,
 * with a small stack of the positions on the way down. */
void everyobj(OBTREE tree, WORD this, WORD last, OBJ_ROUTINE routine,
                     WORD startx, WORD starty, WORD maxdep)
{
    WORD tmp, depth, px, py;
    WORD x[MAX_DEPTH + 2], y[MAX_DEPTH + 2];

    x[0] = startx;
    y[0] = starty;
    depth = 1;

    for (;;) {
        /* down: visit this object, then its first child */
        if (this == last)
            return;
        /* Through scalars, not `x[depth] = x[depth-1] + OB_GET(tree, this, ob_x)`:
         * Calypsi 5.18 compiles that as `lda (&x[depth-1]),y` -- a LOAD
         * from address x[depth-1]+ob_x, not an add.  tools/ccbug/ has the
         * reproducer; `make check-cc` runs it in the vendor's simulator. */
        px = x[depth - 1];
        py = y[depth - 1];
        px = (WORD)(px + OB_GET(tree, this, ob_x));
        py = (WORD)(py + OB_GET(tree, this, ob_y));
        x[depth] = px;
        y[depth] = py;
        routine(tree, this, px, py);
        if (OB_GET(tree, this, ob_head) != NIL && !(OB_GET(tree, this, ob_flags) & HIDETREE)
            && depth <= maxdep) {
            depth++;
            this = OB_GET(tree, this, ob_head);
            continue;
        }
        /* across, or back up until there is a sibling to move across to */
        for (;;) {
            tmp = OB_GET(tree, this, ob_next);
            if (tmp == last || this == ROOT)
                return;
            if (OB_GET(tree, tmp, ob_tail) != this) {
                this = tmp;         /* a sibling */
                break;
            }
            depth--;                /* tmp is the parent: go up */
            this = tmp;
        }
    }
}

/* ---- the object's drawing attributes ----------------------------------
 * Everything just_draw needs to know about an object in one call: its
 * (indirected) spec, state, type, flags, relative rectangle, and border
 * thickness; returns the BOXCHAR character.  (gemobjop.c ob_sst.) */

static char ob_sst(OBTREE tree, WORD obj, uint32_t *pspec, WORD *pstate,
                   WORD *ptype, WORD *pflags, GRECT *pt, WORD *pth)
{
    uint32_t spec;
    WORD th, type;
    char ch;

    *pflags = OB_GET(tree, obj, ob_flags);
    spec = ob_getspec(tree, obj);
    *pspec = spec;
    *pstate = OB_GET(tree, obj, ob_state);
    type = OB_GET(tree, obj, ob_type) & 0xFF;
    *ptype = type;
    ob_relxywh(tree, obj, pt);

    th = 0;
    ch = 0;
    switch (type) {
    case G_TITLE:
        th = 1;
        break;
    case G_TEXT:
    case G_BOXTEXT:
    case G_FTEXT:
    case G_FBOXTEXT:
        th = FAR_GETF(TEDINFO, spec, te_thickness);
        break;
    case G_BOX:
    case G_BOXCHAR:
    case G_IBOX: {
        /* 68000 byte order inside the LONG: char, thickness, colour.  The
         * thickness is a signed byte -- negative is an outward border --
         * and the sign extension has to go through a local: Calypsi 5.18
         * drops an (int8_t) cast applied to anything derived from a 32-bit
         * value in the same expression (tools/ccbug/, `make check-cc`). */
        WORD hi = (WORD)(spec >> 16);
        int8_t sth = (int8_t)hi;
        th = sth;
        ch = (char)(hi >> 8);
        break;
    }
    case G_BUTTON:
        th = -1;
        if (*pflags & EXIT)
            th--;
        if (*pflags & DEFAULT)
            th--;
        break;
    default:
        break;
    }
    *pth = th;
    return ch;
}

/* ---- formatting a field ------------------------------------------------
 * Merge raw text into a template: each '_' in the template takes the next
 * raw character (from the right for TE_RIGHT), other characters copy
 * through, and an unfilled '_' stays '_'.  A raw string of "@" means empty.
 * fmt must have room for the template. */
void ob_format(WORD just, char *raw, const char *tmpl, char *fmt)
{
    WORD ptlen, prlen, inc;
    WORD pf, pt, pr, ptend, prend;

    if (raw[0] == '@')
        raw[0] = 0;

    ptlen = str_len(tmpl);
    prlen = str_len(raw);
    fmt[ptlen] = 0;

    inc = 1;
    pf = pt = pr = 0;
    if (just == TE_RIGHT) {
        inc = -1;
        pf = (WORD)(ptlen - 1);
        pt = (WORD)(ptlen - 1);
        pr = (WORD)(prlen - 1);
    }
    ptend = (WORD)(pt + inc * ptlen);
    prend = (WORD)(pr + inc * prlen);

    while (pt != ptend) {
        if (tmpl[pt] != '_') {
            fmt[pf] = tmpl[pt];
        } else if (pr != prend) {
            fmt[pf] = raw[pr];
            pr = (WORD)(pr + inc);
        } else {
            fmt[pf] = '_';
        }
        pf = (WORD)(pf + inc);
        pt = (WORD)(pt + inc);
    }
}

/* ---- the 3D look --------------------------------------------------------
 *
 * AES 3.40's raised buttons and grey dialogs, as EmuTOS draws them
 * (gemoblib.c, CONF_WITH_3D_OBJECTS) -- the Falcon ROM's look.  Only an
 * object that carries a 3D flag changes, and only while gl_3d is on:
 * with it off every object draws exactly as it did before there was a
 * 3D look, which is how an AES older than 3.40 treated the same flags.
 * The defaults are EmuTOS's: an indicator's colour changes when it is
 * selected and its text stays put; an activator's text moves and its
 * colour does not.  The ground is light grey where there are more than
 * eight pens, white on the two-colour ANTIC screen. */
WORD gl_3d;
/* The desktop's kept colour icons (G4_DESKICON), 0 for none: direct page,
 * because LoRAM is at its reserve. */
static TINY uint32_t gl_dicon;
/* The grounds, by the 3D kind's two bits (flags >> 9): 1 an indicator's,
 * 2 an activator's, 3 a background's.  A TABLE, read by index, because
 * cc65816 5.18.2 gets a value chosen in branches wrong in just_draw: at
 * -O1 and -O2, with ?: or with if, bytes or words, inlined or not, the
 * branches stored the colour in one stack slot and the join read it from
 * another, and the buttons came out white and the dialog yellow
 * (tools/ccbug B24).  An index has no join. */
static WORD col3d[4] = { LWHITE, LWHITE, LWHITE, LWHITE };
static const uint8_t FAR_816 col3d_btn[4] = { 1, 1, 2, 1 };  /* a BUTTON: an
                                 * activator's ground, or an indicator's */
#define indbutcol col3d[1]
#define actbutcol col3d[2]
#define backgrcol col3d[3]
static uint8_t indtxtmove = 0, indcolchange = 1;
static uint8_t acttxtmove = 1, actcolchange = 0;

void ob_3dinit(void)
{
    WORD c = LWHITE;

    if (((WORD)1 << gl_nplanes) <= LWHITE)
        c = WHITE;
    col3d[1] = col3d[2] = col3d[3] = c;
}

/* The ground a 3D window frame's title, info line and bars are filled
 * with (src/aes/wind.c, w3_bldactive). */
WORD ob_3dground(void)
{
    return backgrcol;
}



/* The pen whose bits are the complement of `color`'s (EmuTOS's xor_color):
 * what a colour-changing object is drawn in when it is selected. */
static WORD xor_color(WORD color)
{
    static const uint8_t FAR_816 comp16[16] = {     /* FAR: bank $00's near
                                                 * region is full */
        BLACK, WHITE, 13, 15, 14, 10, 12, 11,
        LBLACK, LWHITE, 5, 7, 6, 2, 4, 3
    };
    if (color < 0 || color >= ((WORD)1 << gl_nplanes) || color >= 16)
        return WHITE;
    if (gl_nplanes == 1)
        return (WORD)(color == WHITE);   /* white's complement is black */
    return comp16[(WORD)(color & 15)];
}

/* A 3D object's raised (or, selected, sunken) edge: light along the top
 * and left, dark along the bottom and right, inside an inward border. */
static void add_3d_effect(const GRECT *pt, WORD obstate, WORD th, WORD color)
{
    GRECT r = *pt;
    WORD x0, y0, x1, y1, c;

    if (th > 0)
        gr_inside(&r, th);
    x0 = r.g_x;
    y0 = r.g_y;
    x1 = (WORD)(r.g_x + r.g_w - 2);
    y1 = (WORD)(r.g_y + r.g_h - 2);
    if (obstate & SELECTED)
        gsx_attr(0, MD_REPLACE, BLACK);
    else
        gsx_attr(0, MD_REPLACE, WHITE);
    gsx_cline(x0, (WORD)(y0 + r.g_h - 2), x0, y0);
    gsx_cline(x0, y0, x1, y0);
    if (obstate & SELECTED)
        c = LWHITE;
    else
        c = LBLACK;
    if (c == color || ((WORD)1 << gl_nplanes) <= c) {
        if (obstate & SELECTED)
            c = WHITE;
        else
            c = BLACK;
    }
    gsx_attr(0, MD_REPLACE, c);
    gsx_cline((WORD)(x0 + 1), (WORD)(y1 + 1), (WORD)(x1 + 1), (WORD)(y1 + 1));
    gsx_cline((WORD)(x1 + 1), (WORD)(y1 + 1), (WORD)(x1 + 1), (WORD)(y0 + 1));
}

/* An OUTLINED 3D background's frame: three grey lines along the bottom
 * and right, a grey and two white along the top and left. */
static void draw_3d_outline(const GRECT *pt)
{
    WORD i, l = (WORD)(pt->g_x - 3), tp = (WORD)(pt->g_y - 3);
    WORD r = (WORD)(pt->g_x + pt->g_w + 2), b = (WORD)(pt->g_y + pt->g_h + 2);

    gsx_attr(0, MD_REPLACE, LBLACK);
    for (i = 0; i < 3; i++) {
        gsx_cline((WORD)(l + i), (WORD)(b - i), (WORD)(r - i), (WORD)(b - i));
        gsx_cline((WORD)(r - i), (WORD)(b - i), (WORD)(r - i), (WORD)(tp + i));
    }
    gsx_cline(l, b, l, tp);
    gsx_cline(l, tp, r, tp);
    gsx_attr(0, MD_REPLACE, WHITE);
    for (i = 1; i < 3; i++) {
        gsx_cline((WORD)(l + i), (WORD)(b - i), (WORD)(l + i), (WORD)(tp + i));
        gsx_cline((WORD)(l + i), (WORD)(tp + i), (WORD)(r - i), (WORD)(tp + i));
    }
}

/* ---- MagiC's extended objects ----------------------------------------
 * A G_BUTTON or G_STRING whose ob_state has WHITEBAK set is one of
 * MagiC's own kinds, named by the state's HIGH BYTE (CF-Lib's
 * get_magx_obj, magxobj.c, reads them the same way): a button with 0xFE
 * is a GROUP FRAME, a rectangle with its title set into the top edge; a
 * button with bit 15 is a CHECK BOX, or a RADIO button when it is
 * RBUTTON -- an indicator and its label, never a framed button -- and its
 * low nibble is the letter to underline, 0xFF none; an EXIT button is an
 * ordinary one with that letter underlined; a string is underlined
 * whole with 0xFF or has its letter underlined with 0x00-0x0F.  MagiC,
 * XaAES and N.AES draw these themselves, so programs written for them
 * -- QED among them -- lay their dialogs out on that assumption: check
 * boxes one text row apart, which as framed buttons tile and, in 3D,
 * overlap (phase 107).  The check, radio and frame kinds take no 3D
 * growth and no edge; MagiC frames none of them.  */
#define MX_NONE      0
#define MX_CHECK     1
#define MX_RADIO     2
#define MX_GROUP     3          /* the three above draw whole: mx_draw */
#define MX_SCEXIT    4
#define MX_SCSTRING  5
#define MX_UNDERLINE 6

static WORD ob_magx(WORD type, WORD flags, UWORD state, WORD *sc)
{
    WORD us = (WORD)((state >> 8) & 0xFF);

    *sc = -1;
    if (!(state & WHITEBAK))
        return MX_NONE;
    if (type == G_BUTTON) {
        if (us == 0xFE)
            return MX_GROUP;
        if (us & 0x80) {
            if (us != 0xFF)
                *sc = (WORD)(us & 0x0F);
            return (flags & RBUTTON) ? MX_RADIO : MX_CHECK;
        }
        if (flags & EXIT) {
            *sc = (WORD)(us & 0x0F);
            return MX_SCEXIT;
        }
    } else if (type == G_STRING) {
        if (us == 0xFF)
            return MX_UNDERLINE;
        if (!(us & 0xF0)) {
            *sc = us;
            return MX_SCSTRING;
        }
    }
    return MX_NONE;
}

/* The letter of a label at (x, y) that is its shortcut: a rule under its
 * cell's last row. */
static void mx_shortcut(WORD x, WORD y, WORD sc, WORD len)
{
    if (sc >= 0 && sc < len) {
        x = (WORD)(x + sc * gl_wchar);
        y = (WORD)(y + gl_hchar - 1);
        gsx_cline(x, y, (WORD)(x + gl_wchar - 1), y);
    }
}

/* A check box, a radio button or a group frame, whole.  The object's
 * rectangle is painted the dialog's ground first, so a redraw for a
 * changed state starts clean (ob_change redraws these rather than XOR
 * them).  The indicator is a box one text row tall and half again a
 * character wide -- square on the VBXE's tall pixels -- with a cross in
 * it when SELECTED; a radio button's has its corners cut and a solid
 * centre.  The label follows a character after it. */
static void mx_draw(WORD mx, WORD sc, uint32_t spec, WORD state, const GRECT *pt)
{
    GRECT t = *pt, b;
    WORD ground = gl_3d ? backgrcol : WHITE;
    WORD len, tx, ty, bw, bh, y0;

    gr_rect(ground, IP_SOLID, &t);
    gsx_attr(0, MD_REPLACE, BLACK);
    if (mx == MX_GROUP) {
        y0 = (WORD)(t.g_y + gl_hchar / 2);
        gr_box(t.g_x, y0, t.g_w, (WORD)(t.g_y + t.g_h - y0), 1);
        tx = (WORD)(t.g_x + gl_wchar);
        ty = t.g_y;
    } else {
        bh = (WORD)(gl_hchar - 2);
        if (bh > t.g_h)
            bh = t.g_h;
        bw = (WORD)(gl_wchar + gl_wchar / 2);
        r_set(&b, t.g_x, (WORD)(t.g_y + (t.g_h - bh) / 2), bw, bh);
        if (mx == MX_CHECK) {
            gr_box(b.g_x, b.g_y, bw, bh, 1);
        } else {
            gsx_cline((WORD)(b.g_x + 1), b.g_y, (WORD)(b.g_x + bw - 2), b.g_y);
            gsx_cline((WORD)(b.g_x + 1), (WORD)(b.g_y + bh - 1),
                      (WORD)(b.g_x + bw - 2), (WORD)(b.g_y + bh - 1));
            gsx_cline(b.g_x, (WORD)(b.g_y + 1), b.g_x, (WORD)(b.g_y + bh - 2));
            gsx_cline((WORD)(b.g_x + bw - 1), (WORD)(b.g_y + 1),
                      (WORD)(b.g_x + bw - 1), (WORD)(b.g_y + bh - 2));
        }
        gr_inside(&b, 1);
        gr_rect(WHITE, IP_SOLID, &b);
        if (state & SELECTED) {
            gsx_attr(0, MD_REPLACE, BLACK);
            if (mx == MX_CHECK) {
                gsx_cline(b.g_x, b.g_y, (WORD)(b.g_x + b.g_w - 1),
                          (WORD)(b.g_y + b.g_h - 1));
                gsx_cline(b.g_x, (WORD)(b.g_y + b.g_h - 1),
                          (WORD)(b.g_x + b.g_w - 1), b.g_y);
            } else {
                gr_inside(&b, 1);
                gr_rect(BLACK, IP_SOLID, &b);
            }
        }
        tx = (WORD)(t.g_x + bw + gl_wchar);
        ty = (WORD)(t.g_y + (t.g_h - gl_hchar) / 2);
    }
    len = expand_string(intin, (far_str)SPEC_PTR(spec));
    if (len) {
        if (mx == MX_GROUP) {
            r_set(&b, tx, ty, (WORD)(len * gl_wchar), gl_hchar);
            gr_rect(ground, IP_SOLID, &b);
            len = expand_string(intin, (far_str)SPEC_PTR(spec));
        }
        gsx_attr(1, MD_TRANS, BLACK);
        gsx_tblt(IBM, tx, ty, len);
        gsx_attr(0, MD_REPLACE, BLACK);
        mx_shortcut(tx, ty, sc, len);
    }
    if (state & DISABLED) {
        gsx_fcolor(ground);
        bb_fill(MD_TRANS, FIS_PATTERN, IP_4PATT, t.g_x, t.g_y, t.g_w, t.g_h);
    }
}

/* ---- drawing one object ------------------------------------------------ */

/* THE 6502'S BANKS (docs/6502.md): this file is 28 KB of 6502 code, so
 * it is cut in three, here and before ob_draw.  Nothing on the 65C816. */
BANK_TEXT("objc_b")

static void just_draw(OBTREE tree, WORD obj, WORD sx, WORD sy)
{
    WORD bcol, tcol, ipat, icol, tmode, th, tmpth;
    WORD state, type, flags, len;
    WORD tmpx, tmpy;
    uint32_t spec;
    char ch;
    GRECT t, c;
    TEDINFO ted;
    WORD d3, edge3d, movetext = 0, changecol = 0, eff_th = 0, mx, sc;
    GRECT eff;

    ch = ob_sst(tree, obj, &spec, &state, &type, &flags, &t, &th);

    if ((flags & HIDETREE) || spec == 0xFFFFFFFFUL)
        return;

    t.g_x = sx;
    t.g_y = sy;

    /* MagiC's check boxes, radio buttons and group frames draw whole */
    mx = ob_magx(type, flags, (UWORD)state, &sc);
    if (mx != MX_NONE && mx <= MX_GROUP) {
        if (gl_clip.g_w && gl_clip.g_h) {
            c = t;
            if (!gsx_chkclip(&c))
                return;
        }
        mx_draw(mx, sc, spec, state, &t);
        return;
    }

    /* a 3D object, with the look on, is drawn ADJ3DSTD bigger all round */
    d3 = 0;
    if (gl_3d)
        d3 = (WORD)(flags & FL3DMASK);
    /* A background TEXT takes the grey ground and nothing else: no edge
     * and no growth, so a dialog's values read as print on the dialog
     * rather than as a row of raised strips.  (EmuTOS gives it both;
     * gem4xe's choice, docs/phase85.md.)  Statements, not an expression:
     * B24, below. */
    edge3d = 0;
    if (d3)
        edge3d = 1;
    if (d3 == FL3DBAK) {
        switch (type) {
        case G_TEXT:
        case G_FTEXT:
        case G_BOXTEXT:
        case G_FBOXTEXT:
            edge3d = 0;
            break;
        default:
            break;
        }
    }
    if (edge3d) {
        gr_inside(&t, -ADJ3DSTD);
        if (d3 == FL3DACT) {
            movetext = acttxtmove;
            changecol = actcolchange;
        } else {
            movetext = indtxtmove;
            changecol = indcolchange;
        }
        eff = t;
        eff_th = th;
    }

    /* Trivial reject on the full extent: outline, shadow and border. */
    if (gl_clip.g_w && gl_clip.g_h) {
        c = t;
        if (state & OUTLINED)
            gr_inside(&c, -3);
        else
            /* 3 * |th| outward, added up: a multiply here is the
             * run-time library's, once an object drawn (phase 104) */
            gr_inside(&c, (WORD)((th < 0) ? th + th + th : -(th + th + th)));
        if (!gsx_chkclip(&c))
            return;
    }

    bcol = BLACK;
    tcol = BLACK;
    ipat = IP_HOLLOW;
    icol = WHITE;
    tmode = MD_REPLACE;

    if (type != G_STRING) {
        tmpth = (WORD)((th < 0) ? 0 : th);

        /* the text types: fetch the TEDINFO and crack its colour word */
        switch (type) {
        case G_TEXT:
        case G_BOXTEXT:
        case G_FTEXT:
        case G_FBOXTEXT:
            far_get((uint8_t *)&ted, spec, sizeof ted);   /* not a struct copy: B11 */
            gr_crack((UWORD)ted.te_color, &bcol, &tcol, &ipat, &icol, &tmode);
            /* a 3D text on a hollow white ground takes the 3D ground,
             * and a plain TEXT becomes a borderless BOXTEXT to show it */
            if (d3 && ipat == IP_HOLLOW && icol == WHITE) {
                ipat = IP_SOLID;
                icol = backgrcol;
                if (tmode == MD_REPLACE) {
                    tmode = MD_TRANS;
                    if (type == G_TEXT) {
                        type = G_BOXTEXT;
                        tmpth = th = 0;
                    } else if (type == G_FTEXT) {
                        type = G_FBOXTEXT;
                        tmpth = th = 0;
                    }
                }
            }
            break;
        default:
            break;
        }

        /* the box types: crack the colour if not a ted, then draw the
         * border and the filled box */
        switch (type) {
        case G_BOX:
        case G_BOXCHAR:
        case G_IBOX:
            gr_crack((UWORD)spec, &bcol, &tcol, &ipat, &icol, &tmode);
            if (d3 && type != G_IBOX && ipat == IP_HOLLOW && icol == WHITE) {
                ipat = IP_SOLID;
                icol = col3d[(WORD)(d3 >> 9) & 3];
            }
            /* fall through */
        case G_BUTTON:
            if (type == G_BUTTON) {
                bcol = BLACK;
                if (d3) {
                    ipat = IP_SOLID;
                    icol = col3d[col3d_btn[(WORD)(d3 >> 9) & 3]];
                } else {
                    ipat = IP_HOLLOW;
                    icol = WHITE;
                }
            }
            /* fall through */
        case G_BOXTEXT:
        case G_FBOXTEXT:
            if (th != 0) {
                gsx_attr(0, MD_REPLACE, bcol);
                gr_box(t.g_x, t.g_y, t.g_w, t.g_h, th);
            }
            if (type != G_IBOX) {
                gr_inside(&t, tmpth);
                if (changecol && (state & SELECTED)) {
                    if (ipat == IP_HOLLOW) {
                        ipat = IP_SOLID;
                        icol = BLACK;
                    } else {
                        /* through a local: icol's address is taken, and
                         * xor_color's three returns would be a join into
                         * it were it ever inlined (B9, tools/ccbug) */
                        WORD c = xor_color(icol);

                        icol = c;
                    }
                }
                gr_rect(icol, ipat, &t);
                gr_inside(&t, (WORD)-tmpth);
            }
            break;
        default:
            break;
        }

        if (changecol && (state & SELECTED)) {
            WORD c = xor_color(tcol);           /* through a local: B9 */

            tmode = MD_TRANS;
            tcol = c;
        }
        gsx_attr(1, tmode, tcol);

        /* what is in the box */
        switch (type) {
        case G_FTEXT:
        case G_FBOXTEXT:
            far_strget(g_rawstr, ted.te_ptext, sizeof g_rawstr);
            far_strget(g_tmpstr, ted.te_ptmplt, sizeof g_tmpstr);
            ob_format(ted.te_just, g_rawstr, g_tmpstr, g_fmtstr);
            /* fall through */
        case G_BOXCHAR:
            ted.te_ptext = (uint16_t)g_fmtstr;
            if (type == G_BOXCHAR) {
                g_fmtstr[0] = ch;
                g_fmtstr[1] = 0;
                ted.te_just = TE_CNTR;
                ted.te_font = IBM;
            }
            /* fall through */
        case G_TEXT:
        case G_BOXTEXT:
            c = t;
            gr_inside(&c, tmpth);
            if (movetext) {             /* up a pixel, down and right */
                if (state & SELECTED)   /* when it is pressed */
                    c.g_x++;
                else
                    c.g_y--;
            }
            gr_gtext(ted.te_just, ted.te_font,
                     (far_str)SPEC_PTR(ted.te_ptext), &c);
            break;
        case G_IMAGE: {
#ifdef __CALYPSI_TARGET_6502__
#define BI_(f) FAR_GETF(BITBLK, spec, f)    /* the BITBLK in far memory */
#else
            const BITBLK FAR *bi = (const BITBLK FAR *)SPEC_PTR(spec);
#define BI_(f) (bi->f)
#endif
            gsx_blt(BI_(bi_pdata), BI_(bi_x), BI_(bi_y), t.g_x, t.g_y,
                    (WORD)(BI_(bi_wb) * 8), BI_(bi_hl), MD_TRANS,
                    BI_(bi_color), WHITE);
#undef BI_
            break;
        }
        case G_ICON:
        case G_CICON: {
            /* The donor's gr_gicon (gemgraf.c): the mask under the image,
             * both transparent, then the character and the label.  Every
             * rectangle in the ICONBLK is relative to the object.
             *
             * A COLOUR ICON (phase 86): rsrc_load leaves a G_CICON's
             * ob_spec pointing at a CICON_NEAR (aes.h) -- the mono ICONBLK
             * first, then where its 4-plane form is, already chunky.  The
             * mask goes down in the background colour, the colour image
             * is ORed over it (gsx_cblt), as EmuTOS's gr_colourblit does.
             * A form with no selected image of its own is not darkened
             * when selected, as EmuTOS's is; only its label changes. */
            CICON_NEAR cn;
            ICONBLK *ib = &cn.ib;
            GRECT pi, pl;
            WORD fg, bg, ch, lbg;
            far_str label;
            uint32_t col = 0, mask;

            if (type == G_CICON)                /* a CICON_NEAR (aes.h) */
                far_get((uint8_t *)&cn, spec, sizeof cn);   /* not a struct copy: B11 */
            else
                far_get((uint8_t *)ib, spec, sizeof(ICONBLK));
            fg = (ib->ib_char >> 12) & 0x0F;
            bg = (ib->ib_char >> 8) & 0x0F;
            ch = ib->ib_char & 0xFF;
            label = (far_str)SPEC_PTR(ib->ib_ptext);
            /* THE COLOUR FORM, on a 16-colour screen, when the file has a
             * 4-plane one (rsrc.c turned it chunky at load): its own
             * selected form when it has one.  Otherwise the mono form, the
             * colours swapped for SELECTED, as for G_ICON. */
            if (type == G_CICON && gl_nplanes == 4 && cn.col4) {
                col = cn.col4;
                if ((state & SELECTED) && cn.sel4)
                    col = cn.sel4;
            }
            mask = col ? col + (uint32_t)(ib->ib_wicon / 8) * ib->ib_hicon * 4
                       : ib->ib_pmask;
            if (!col && (state & SELECTED)) {
                WORD tmp = fg;
                fg = bg;
                bg = tmp;
            }
            r_set(&pi, (WORD)(ib->ib_xicon + t.g_x), (WORD)(ib->ib_yicon + t.g_y),
                  ib->ib_wicon, ib->ib_hicon);
            r_set(&pl, (WORD)(ib->ib_xtext + t.g_x), (WORD)(ib->ib_ytext + t.g_y),
                  ib->ib_wtext, ib->ib_htext);

            /* WHITEBAK over a white background leaves what is there.
             * The LABEL's ground is asked about on its own: a selected
             * colour icon's label is drawn in the swapped colours (below),
             * so its ground is fg -- black on a white window, which the
             * test on bg alone skipped, and the label went white on white
             * (phase 89). */
            lbg = (col && (state & SELECTED)) ? fg : bg;
            if (!((state & WHITEBAK) && bg == WHITE))
                gsx_blt(mask, 0, 0, pi.g_x, pi.g_y, pi.g_w, pi.g_h,
                        MD_TRANS, bg, fg);
            if (label && FAR_CHAR(label) && !((state & WHITEBAK) && lbg == WHITE))
                gr_rect(lbg, IP_SOLID, &pl);
            if (col) {
                gsx_cblt(col, pi.g_x, pi.g_y, pi.g_w, pi.g_h);
                if (state & SELECTED) {         /* the label's colours */
                    WORD tmp = fg;
                    fg = bg;
                    bg = tmp;
                }
            } else {
                gsx_blt(ib->ib_pdata, 0, 0, pi.g_x, pi.g_y, pi.g_w, pi.g_h,
                        MD_TRANS, fg, bg);
            }

            gsx_attr(TRUE, MD_TRANS, fg);
            if (ch) {
                intin[0] = ch;
                gsx_tblt(SMALL, (WORD)(pi.g_x + ib->ib_xchar),
                         (WORD)(pi.g_y + ib->ib_ychar), 1);
            }
            if (label)
                gr_gtext(TE_CNTR, SMALL, label, &pl);
            /* the state is spent: ob_draw must not invert it again */
            state &= ~SELECTED;
            break;
        }
        /* G_USERDEF is not drawn yet. */
        default:
            break;
        }
    }

    /* the text of a string, title or button: centred vertically, and
     * horizontally too for a button.  A title has no border of its own --
     * the menu bar it sits in provides one. */
    if (type == G_STRING || type == G_TITLE || type == G_BUTTON) {
        len = expand_string(intin, (far_str)SPEC_PTR(spec));
        if (len) {
            tcol = BLACK;
            if (type == G_BUTTON && changecol && (state & SELECTED))
                tcol = WHITE;
            gsx_attr(1, MD_TRANS, tcol);
            tmpx = t.g_x;
            tmpy = (WORD)(t.g_y + (t.g_h - gl_hchar) / 2);
            if (type == G_BUTTON) {
                tmpx = (WORD)(tmpx + (t.g_w - len * gl_wchar) / 2);
                if (movetext && !(state & SELECTED)) {
                    tmpx--;
                    tmpy--;
                }
            }
            gsx_tblt(IBM, tmpx, tmpy, len);
            if (mx == MX_SCEXIT || mx == MX_SCSTRING) {
                gsx_attr(0, MD_REPLACE, tcol);
                mx_shortcut(tmpx, tmpy, sc, len);
            }
        }
        if (mx == MX_UNDERLINE) {
            gsx_attr(0, MD_REPLACE, BLACK);
            gsx_cline(t.g_x, (WORD)(t.g_y + t.g_h - 1),
                      (WORD)(t.g_x + t.g_w - 1), (WORD)(t.g_y + t.g_h - 1));
        }
    }

    if ((state & OUTLINED) && d3 == FL3DBAK) {
        draw_3d_outline(&t);
    } else if (state & OUTLINED) {
        gsx_attr(0, MD_REPLACE, BLACK);
        gr_box((WORD)(t.g_x - 3), (WORD)(t.g_y - 3),
               (WORD)(t.g_w + 6), (WORD)(t.g_h + 6), 1);
        gsx_attr(0, MD_REPLACE, WHITE);
        gr_box((WORD)(t.g_x - 2), (WORD)(t.g_y - 2),
               (WORD)(t.g_w + 4), (WORD)(t.g_h + 4), 2);
    }

    /* the remaining effects apply inside an inward border and, for an
     * outward one, use its thickness for the shadow */
    if (th > 0)
        gr_inside(&t, th);
    else
        th = (WORD)-th;

    if ((state & SHADOWED) && th) {
        gsx_fcolor(bcol);
        bb_fill(MD_REPLACE, FIS_SOLID, 0, t.g_x, (WORD)(t.g_y + t.g_h + th),
                (WORD)(t.g_w + th), (WORD)(2 * th));
        bb_fill(MD_REPLACE, FIS_SOLID, 0, (WORD)(t.g_x + t.g_w + th), t.g_y,
                (WORD)(2 * th), (WORD)(t.g_h + 3 * th));
    }

    if (state & CHECKED) {
        gsx_attr(1, MD_TRANS, BLACK);
        intin[0] = 0x08;                        /* the check mark glyph */
        gsx_tblt(IBM, (WORD)(t.g_x + 2), t.g_y, 1);
    }

    if (state & CROSSED) {
        gsx_attr(0, MD_TRANS, WHITE);
        gsx_cline(t.g_x, t.g_y, (WORD)(t.g_x + t.g_w - 1), (WORD)(t.g_y + t.g_h - 1));
        gsx_cline(t.g_x, (WORD)(t.g_y + t.g_h - 1), (WORD)(t.g_x + t.g_w - 1), t.g_y);
    }

    if (state & DISABLED) {
        if (d3 == FL3DBAK)
            gsx_fcolor(backgrcol);
        else
            gsx_fcolor(WHITE);
        bb_fill(MD_TRANS, FIS_PATTERN, IP_4PATT, t.g_x, t.g_y, t.g_w, t.g_h);
    }

    /* a 3D object shows SELECTED by its edge and colour, never by XOR */
    if ((state & SELECTED) && !edge3d)
        bb_fill(MD_XOR, FIS_SOLID, IP_SOLID, t.g_x, t.g_y, t.g_w, t.g_h);

    if (edge3d)
        add_3d_effect(&eff, state, eff_th, icol);
}

/* ---- drawing a subtree -------------------------------------------------- */

BANK_TEXT("objc_c")

#ifdef __CALYPSI_TARGET_6502__
/* A DROP-DOWN IN ONE VDI CALL (speed 8): the box drawn as ob_draw draws
 * it, and its children -- when every one is a plain G_STRING (no 3D, no
 * MagiC type, no children of its own, nothing but SELECTED, CHECKED and
 * DISABLED) -- handed to the VDI as one list (ESC_MENU, src/vdi/vdi.h),
 * which draws each as just_draw would.  A hidden child, or one whose spec
 * is -1, is not drawn there either.  FALSE, having drawn nothing, for
 * anything else: the caller's ob_draw does it all.  ob_fast6's bit 0 clear
 * declines always, so that test-n6 can draw each menu both ways; bit 1
 * clear keeps no picture of it (mk_key, src/aes/menu.c). */
WORD ob_fast6 = 3;

WORD ob_items6(OBTREE tree, WORD obj)
{
    WORD c, n, bx, by, st, fl;
    uint32_t spec;

    if (!(ob_fast6 & 1))
        return FALSE;
    c = OB_GET(tree, obj, ob_head);
    if (c == NIL)
        return FALSE;
    for (; c != obj; c = OB_GET(tree, c, ob_next)) {
        fl = OB_GET(tree, c, ob_flags);
        if (fl & HIDETREE)
            continue;
        st = OB_GET(tree, c, ob_state);
        if ((OB_GET(tree, c, ob_type) & 0xFF) != G_STRING
            || (st & ~(SELECTED | CHECKED | DISABLED))
            || (fl & FL3DMASK) || OB_GET(tree, c, ob_head) != NIL)
            return FALSE;
    }
    /* the pointer off for the whole of it, as ob_draw has it for its own:
     * text drawn under a pointer that is showing is lost when the
     * pointer moves and puts back what it saved (test-n6 saw the hole) */
    gsx_moff();
    ob_draw(tree, obj, 0);                      /* the box */
    ob_offset(tree, obj, &bx, &by);
    n = 0;
    for (c = OB_GET(tree, obj, ob_head); c != obj; c = OB_GET(tree, c, ob_next)) {
        WORD *m, y, h;

        if (OB_GET(tree, c, ob_flags) & HIDETREE)
            continue;
        spec = ob_getspec(tree, c);
        if (spec == 0xFFFFFFFFUL)
            continue;
        m = &ptsin[MI_AT + n * MI_WORDS];
        y = (WORD)(by + OB_GET(tree, c, ob_y));
        h = OB_GET(tree, c, ob_height);
        m[0] = (WORD)(bx + OB_GET(tree, c, ob_x));
        m[1] = y;
        m[2] = OB_GET(tree, c, ob_width);
        m[3] = h;
        m[4] = OB_GET(tree, c, ob_state);
        m[5] = (WORD)(y + (h - gl_hchar) / 2);  /* just_draw's tmpy */
        m[6] = (WORD)spec;
        m[7] = (WORD)(spec >> 16);
        if (++n == MI_MAX) {
            gsx_menu6(n);
            n = 0;
        }
    }
    if (n)
        gsx_menu6(n);
    gsx_mon();
    return TRUE;
}

#endif

void ob_draw(OBTREE tree, WORD obj, WORD depth)
{
    WORD last, pobj, sx, sy;

    last = (obj == ROOT) ? NIL : OB_GET(tree, obj, ob_next);
    pobj = ob_get_par(tree, obj);
    if (pobj != NIL)
        ob_offset(tree, pobj, &sx, &sy);
    else
        sx = sy = 0;

    gsx_moff();
    everyobj(tree, obj, last, just_draw, sx, sy, depth);
    gsx_mon();
}

/* Draw the subtree at start, `depth` levels deep, clipped.  The clip stays
 * in force afterwards, as in the donor: the AES does not restore it. */
void objc_draw(OBTREE tree, WORD start, WORD depth, const GRECT *clip)
{
    gsx_sclip(clip);
    ob_draw(tree, start, depth);
}

/* ---- hit testing ---------------------------------------------------------
 * The deepest object under (mx,my), searching children LAST to FIRST so
 * that the one drawn on top wins, no deeper than `depth` below start. */

WORD ob_find(OBTREE tree, WORD currobj, WORD depth, WORD mx, WORD my)
{
    WORD lastfound, dosibs, done, parent, child;
    GRECT t, o;

    lastfound = NIL;
    if (currobj == ROOT) {
        r_set(&o, 0, 0, 0, 0);
    } else {
        parent = ob_get_par(tree, currobj);
        ob_actxywh(tree, parent, &o);
    }

    done = 0;
    dosibs = 0;
    while (!done) {
        ob_relxywh(tree, currobj, &t);
        t.g_x = (WORD)(t.g_x + o.g_x);
        t.g_y = (WORD)(t.g_y + o.g_y);
        if (inside(mx, my, &t) && !(OB_GET(tree, currobj, ob_flags) & HIDETREE)) {
            lastfound = currobj;
            child = OB_GET(tree, currobj, ob_tail);
            if (child != NIL && depth) {
                currobj = child;
                depth--;
                o.g_x = t.g_x;
                o.g_y = t.g_y;
                dosibs = 1;
            } else {
                done = 1;
            }
        } else if (dosibs && lastfound != NIL) {
            currobj = get_prev(tree, lastfound, currobj);
            if (currobj == NIL)
                done = 1;
        } else {
            done = 1;
        }
    }
    return lastfound;
}

WORD objc_find(OBTREE tree, WORD start, WORD depth, WORD mx, WORD my)
{
    return ob_find(tree, start, depth, mx, my);
}

void objc_offset(OBTREE tree, WORD obj, WORD *px, WORD *py)
{
    ob_offset(tree, obj, px, py);
}

/* ---- changing state ------------------------------------------------------ */

/* Exported for the form and graphics libraries, which change state under
 * whatever clip is already in force. */
void ob_change(OBTREE tree, WORD obj, UWORD new_state, WORD redraw)
{
    WORD flags, type, th, curr_state, mx, sc;
    uint32_t spec;
    GRECT t;
#ifdef __CALYPSI_TARGET_6502__
    /* cc6502 5.18 AND 5.19 MISCOMPILE THE PLAIN CALL (6502 step 4e): tree and obj
     * are this function's own first two parameters, forwarded in the same
     * places, so the compiler takes them to be in _Zp still -- after it
     * has used _Zp as scratch to put &curr_state and the rest on the C
     * stack.  ob_sst got the last scratch address as its tree, read a
     * junk object, and now and then followed a junk INDIRECT spec into a
     * bank that does not exist.  A volatile local is optimised away and
     * the scratch moves to obj's register instead; a tree the compiler
     * must compute -- OR'd with a zero it has to read -- is built in
     * place at the call.  tools/bsp6502/b6asm.py looks for the shape. */
    ob_sst((OBTREE)((uint32_t)tree | ob_zero), obj, &spec, &curr_state,
           &type, &flags, &t, &th);
#else
    ob_sst(tree, obj, &spec, &curr_state, &type, &flags, &t, &th);
#endif
    if ((UWORD)curr_state == new_state || spec == 0xFFFFFFFFUL)
        return;
    OB_SET(tree, obj, ob_state, new_state);
    if (!redraw)
        return;

    ob_offset(tree, obj, &t.g_x, &t.g_y);
    gsx_moff();
    if (th < 0)
        th = 0;
    /* A change of SELECTED alone is an XOR of the inside -- cheap, and it
     * is what makes a button flash.  Anything else redraws the object.
     * (Icons never XOR: they would redraw here once they are drawn.) */
    /* ...nor MagiC's check boxes and radio buttons, whose SELECTED is a
     * mark in the indicator and not an inverted inside */
    mx = ob_magx(type, flags, new_state, &sc);
    if (type != G_ICON && type != G_CICON && type != G_USERDEF &&
        !(gl_3d && (flags & FL3DMASK)) &&
        !(mx != MX_NONE && mx <= MX_GROUP) &&
        ((new_state ^ (UWORD)curr_state) & SELECTED)) {
        bb_fill(MD_XOR, FIS_SOLID, IP_SOLID, (WORD)(t.g_x + th), (WORD)(t.g_y + th),
                (WORD)(t.g_w - 2 * th), (WORD)(t.g_h - 2 * th));
        redraw = 0;
    }
    if (redraw)
        just_draw(tree, obj, t.g_x, t.g_y);
    gsx_mon();
}

void objc_change(OBTREE tree, WORD obj, const GRECT *clip, UWORD newstate,
                 WORD redraw)
{
    gsx_sclip(clip);
    ob_change(tree, obj, newstate, redraw);
}

/* ---- centring a dialog ----------------------------------------------------
 * Move the root to the centre of the screen below the menu bar, and return
 * the rectangle it covers including any outline and shadow -- which is what
 * form_dial needs to clear afterwards. */
void ob_center(OBTREE tree, GRECT *pt)
{
    WORD xd, yd, wd, hd, th, dummy;
    uint32_t spec;
    GRECT t;

    wd = OB_GET(tree, ROOT, ob_width);
    hd = OB_GET(tree, ROOT, ob_height);
    xd = (WORD)((gl_width - wd) / 2);
    yd = (WORD)(gl_hbox + (gl_height - gl_hbox - hd) / 2);
    OB_SET(tree, ROOT, ob_x, xd);
    OB_SET(tree, ROOT, ob_y, yd);

    if (OB_GET(tree, ROOT, ob_state) & OUTLINED) {
        xd = (WORD)(xd - 3);
        if (xd < 0)
            xd = 0;
        yd = (WORD)(yd - 3);
        if (yd < 0)
            yd = 0;
        wd = (WORD)(wd + 6);
        hd = (WORD)(hd + 6);
    }
    if (OB_GET(tree, ROOT, ob_state) & SHADOWED) {
        ob_sst(tree, ROOT, &spec, &dummy, &dummy, &dummy, &t, &th);
        if (th < 0)
            th = (WORD)-th;
        wd = (WORD)(wd + 2 * th);
        hd = (WORD)(hd + 2 * th);
    }
    r_set(pt, xd, yd, wd, hd);
}

/* ---- editing a field ------------------------------------------------------
 * A G_FTEXT/G_FBOXTEXT field is three strings: the raw text, a template in
 * which each '_' is a position the text fills, and a validation string
 * saying which characters each position accepts.  The cursor index counts
 * raw characters, not template columns. */

/* Where raw character `pos` lands in the template, as a column. */
static WORD find_pos(const char *str, WORD pos)
{
    WORD i;

    for (i = 0; pos > 0; i++) {
        if (str[i] == '_')
            pos--;
    }
    while (str[i] && str[i] != '_')
        i++;
    return i;
}

/* Skip template text up to chr (or the end), counting the fields passed. */
static WORD scan_to_end(const char *pstr, WORD idx, char chr)
{
    while (*pstr && *pstr != chr) {
        if (*pstr++ == '_')
            idx++;
    }
    return idx;
}

/* Is chr in a validation set like "0..9A..Z "?  Ranges are inclusive and
 * compared as unsigned bytes, so \x80..\xff means every high character. */
static WORD instr(char chr, const char *str)
{
    unsigned char c = (unsigned char)chr, t1, t2;

    while (*str) {
        t1 = t2 = (unsigned char)*str++;
        if (str[0] == '.' && str[1] == '.') {
            str += 2;
            t2 = (unsigned char)*str++;
        }
        if (c >= t1 && c <= t2)
            return 1;
    }
    return 0;
}

static char to_upper(char ch)
{
    WORD c = (uint8_t)ch;           /* a WORD, not a char: B8, tools/ccbug */
    if (c >= 'a' && c <= 'z')
        c -= 32;
    return (char)c;
}

/* Does the validation character valchar admit *in_char?  Most classes
 * fold to upper case on the way through. */
#define VALIDATE_N "0..9A..Z \x80\x8e\x8f\x90\x92\x99\x9a\x9e\xa5\xb5\xb6\xb7\xb8\xc2..\xdc"
#define VALIDATE_A (&VALIDATE_N[4])         /* 0..9 omitted */
#define VALIDATE_n "0..9a..zA..Z \x80..\xff"
#define VALIDATE_a (&VALIDATE_n[4])         /* 0..9 omitted */
#define VALIDATE_F ":?*a..zA..Z0..9_\x80..\xff"
#define VALIDATE_f (&VALIDATE_F[3])         /* :?* omitted */
#define VALIDATE_P ".?*a..zA..Z0..9_\\:\x80..\xff"
#define VALIDATE_p (&VALIDATE_P[3])         /* .?* omitted */
#define VALIDATE_9 "0..9"
/* ON A BANKED 6502 the sets are this bank's own data: as literals they
 * were resident, 89 bytes of memory that has none to spare, and only
 * check() and instr() read them, both in objc_c (BANK_DATA, portab.h). */
#if defined(__CALYPSI_TARGET_6502__) && defined(GEM4XE_BANKED)
BANK_DATA("objc_c") static const char vs_N[] = VALIDATE_N;
BANK_DATA("objc_c") static const char vs_n[] = VALIDATE_n;
BANK_DATA("objc_c") static const char vs_F[] = VALIDATE_F;
BANK_DATA("objc_c") static const char vs_P[] = VALIDATE_P;
BANK_DATA("objc_c") static const char vs_9[] = VALIDATE_9;
#undef VALIDATE_N
#undef VALIDATE_n
#undef VALIDATE_F
#undef VALIDATE_P
#undef VALIDATE_9
#define VALIDATE_N vs_N
#define VALIDATE_n vs_n
#define VALIDATE_F vs_F
#define VALIDATE_P vs_P
#define VALIDATE_9 vs_9
#endif

static WORD check(char *in_char, char valchar)
{
    WORD upcase = 1;
    const char *rstr = 0;

    switch (valchar) {
    case '9': rstr = VALIDATE_9; upcase = 0; break;
    case 'A': rstr = VALIDATE_A; break;
    case 'N': rstr = VALIDATE_N; break;
    case 'a': rstr = VALIDATE_a; upcase = 0; break;
    case 'n': rstr = VALIDATE_n; upcase = 0; break;
    case 'F': rstr = VALIDATE_F; break;
    case 'f': rstr = VALIDATE_f; break;
    case 'P': rstr = VALIDATE_P; break;
    case 'p': rstr = VALIDATE_p; break;
    case 'X': return 1;
    case 'x': *in_char = to_upper(*in_char); return 1;
    default:  break;
    }
    if (rstr && instr(*in_char, rstr)) {
        if (upcase)
            *in_char = to_upper(*in_char);
        return 1;
    }
    return 0;
}

/* The screen cell of template column ch_pos of the field being edited. */
static void pxl_rect(OBTREE tree, WORD obj, WORD ch_pos, GRECT *pt)
{
    GRECT o;

    ob_actxywh(tree, obj, &o);
    gr_just(edblk.te_just, edblk.te_font,
            (far_str)SPEC_PTR(edblk.te_ptmplt), o.g_w, o.g_h, &o);
    pt->g_x = (WORD)(o.g_x + ch_pos * gl_wchar);
    pt->g_y = o.g_y;
    pt->g_w = gl_wchar;
    pt->g_h = gl_hchar;
}

/* dist == 0: toggle the text cursor at template column new_pos (an XOR
 * line, so calling twice removes it).  dist > 0: redraw the field, clipped
 * to `dist` columns from new_pos. */
static void curfld(OBTREE tree, WORD obj, WORD new_pos, WORD dist)
{
    GRECT oc, t;

    pxl_rect(tree, obj, new_pos, &t);
    if (dist) {
        t.g_w = (WORD)(t.g_w + (dist - 1) * gl_wchar);
    } else {
        gsx_attr(0, MD_XOR, BLACK);
        t.g_y = (WORD)(t.g_y - 3);
        t.g_h = (WORD)(t.g_h + 6);
    }
    gsx_gclip(&oc);
    gsx_sclip(&t);
    if (dist)
        ob_draw(tree, obj, 0);
    else
        gsx_cline(t.g_x, t.g_y, t.g_x, (WORD)(t.g_y + t.g_h - 1));
    gsx_sclip(&oc);
}

/* The template columns of raw index idx and of the end of the text. */
static void ob_stfn(WORD idx, WORD *pstart, WORD *pfinish)
{
    *pstart = find_pos(g_tmpstr, idx);
    *pfinish = find_pos(g_tmpstr, str_len(g_rawstr));
}

/* Delete the raw character at idx; TRUE if there was nothing to delete. */
static WORD ob_delit(WORD idx)
{
    WORD i;

    if (g_rawstr[idx]) {
        for (i = idx; g_rawstr[i]; i++)
            g_rawstr[i] = g_rawstr[i + 1];
        return 0;
    }
    return 1;
}

/* Insert chr at pos in str, which holds at most tot_len bytes with its NUL;
 * a string already full loses its last character. */
static void ins_char(char *str, WORD pos, char chr, WORD tot_len)
{
    WORD ii, len;

    len = str_len(str);
    for (ii = len; ii > pos; ii--)
        str[ii] = str[ii - 1];
    str[ii] = chr;
    if (len + 1 < tot_len)
        str[len + 1] = 0;
    else
        str[tot_len - 1] = 0;
}

WORD ob_edit(OBTREE tree, WORD obj, WORD in_char, WORD *idx, WORD kind)
{
    WORD pos, len, ii, no_redraw, start, finish, nstart, nfinish;
    WORD dist, tmp_back, cur_pos;
    char bin_char;
    uint32_t ptext;                 /* te_ptext: a 32-bit GEM address */

    if (kind == EDSTART || obj <= 0)
        return 1;

    far_get((uint8_t *)&edblk, ob_getspec(tree, obj), sizeof edblk);   /* B11 */
    ptext = edblk.te_ptext;

    far_strget(g_tmpstr, edblk.te_ptmplt, sizeof g_tmpstr);
    far_strget(g_rawstr, ptext, sizeof g_rawstr);
    /* The validation string is repeated to the template's length: a short
     * one like "9" governs every position. */
    far_strget(g_valstr, edblk.te_pvalid, sizeof g_valstr);
    for (ii = 0; g_valstr[ii]; ii++)
        ;
    len = ii;
    while (ii > 0 && len < edblk.te_tmplen && len < MAX_LEN - 1)
        g_valstr[len++] = g_valstr[ii - 1];
    g_valstr[len] = 0;

    ob_format(edblk.te_just, g_rawstr, g_tmpstr, g_fmtstr);

    switch (kind) {
    case EDINIT:
        *idx = str_len(g_rawstr);
        break;

    case EDCHAR:
        no_redraw = 1;
        ob_stfn(*idx, &start, &finish);
        cur_pos = start;
        curfld(tree, obj, cur_pos, 0);          /* cursor off */

        switch (in_char) {
        case BACKSPACE:
            if (*idx > 0) {
                *idx -= 1;
                no_redraw = ob_delit(*idx);
            }
            break;
        case ESCAPE:
            *idx = 0;
            g_rawstr[0] = 0;
            no_redraw = 0;
            break;
        case DELETE:
            if (*idx <= edblk.te_txtlen - 2)
                no_redraw = ob_delit(*idx);
            break;
        case ARROW_LEFT:
            if (*idx > 0)
                *idx -= 1;
            break;
        case ARROW_RIGHT:
            if (*idx < str_len(g_rawstr))
                *idx += 1;
            break;
        default:
            tmp_back = 0;
            if (*idx > edblk.te_txtlen - 2) {
                /* the field is full: overwrite the last position */
                cur_pos--;
                start = cur_pos;
                tmp_back = 1;
                *idx -= 1;
            }
            bin_char = (char)(in_char & 0xFF);
            if (bin_char) {
                if (check(&bin_char, g_valstr[*idx])) {
                    ins_char(g_rawstr, *idx, bin_char, edblk.te_txtlen);
                    *idx += 1;
                    no_redraw = 0;
                } else {
                    /* not valid here: if it is a template character
                     * ahead, skip to it, padding with spaces */
                    if (tmp_back) {
                        *idx += 1;
                        cur_pos++;
                    }
                    pos = scan_to_end(g_tmpstr + cur_pos, *idx, bin_char);
                    if (pos < edblk.te_txtlen - 2) {
                        for (ii = *idx; ii < pos; ii++)
                            g_rawstr[ii] = ' ';
                        g_rawstr[pos] = 0;
                        *idx = pos;
                        no_redraw = 0;
                    }
                }
            }
            break;
        }

        far_strput(ptext, g_rawstr, edblk.te_txtlen);
        if (!no_redraw) {
            ob_format(edblk.te_just, g_rawstr, g_tmpstr, g_fmtstr);
            ob_stfn(*idx, &nstart, &nfinish);
            if (nstart < start)
                start = nstart;
            dist = (WORD)(((finish > nfinish) ? finish : nfinish) - start);
            if (dist)
                curfld(tree, obj, start, dist);
        }
        break;

    case EDEND:
    default:
        break;
    }

    cur_pos = find_pos(g_tmpstr, *idx);
    curfld(tree, obj, cur_pos, 0);              /* cursor on */
    return 1;
}

/* Edit the field: kind is EDINIT (place the cursor at the end of the
 * text), EDCHAR (apply a key), or EDEND (remove the cursor).  *idx is the
 * cursor index in and out. */
WORD objc_edit(OBTREE tree, WORD obj, WORD kchar, WORD *idx, WORD kind)
{
    gsx_sclip(&gl_rfull);
    return ob_edit(tree, obj, kchar, idx, kind);
}

/* objc_sysvar -- what a program is told about 3D object rendering, and
 * what the control panel sets.
 *
 * WITH THE 3D LOOK OFF -- the default -- the answers are the flat AES's:
 * nothing moves, nothing changes colour, the grounds are white, and
 * AD3DVALUE is 0, because a system that draws no 3D edge needs no room
 * for one; answering 2 would have every dialog laid out by it (cflib's
 * obgframe.c does exactly that) reserve space that is never painted.
 * With it ON they are EmuTOS's, AD3DVALUE 2.
 *
 * SETTING: the six standard ones change what the look draws, as on the
 * ST -- they are global, and for a CPX or an accessory, not a program,
 * to set (the Compendium).  G4_3DLOOK is gem4xe's own, and turns the
 * look on and off; what is already on the screen keeps the look it was
 * drawn in until it is drawn again.
 */
WORD ob_sysvar(WORD mode, WORD which, WORD in1, WORD in2,
               WORD *out1, WORD *out2)
{
    WORD ncol = (WORD)((WORD)1 << gl_nplanes);

    if (mode == SV_SET) {
        switch (which) {
        case G4_DESKICON: {
            /* The desktop's icons, copied out of DESKICON.RSC into a block
             * of its own: kept, so the next desktop -- after every program
             * -- takes them as they are instead of reading the file again.
             * The block becomes the system's (gd_keep); one kept before
             * it is given back. */
            uint32_t a = ((uint32_t)(UWORD)in1 << 16) | (UWORD)in2;
            if (a == gl_dicon)
                return 1;
            if (a && !gd_keep((int32_t)a))
                return 0;               /* not a Malloc block: refused */
            if (gl_dicon)
                gd_unkeep((int32_t)gl_dicon);
            gl_dicon = a;
            return 1;
        }
        case G4_3DLOOK:
            if (gl_3d != (WORD)(in1 != 0)) {
                gl_3d = (WORD)(in1 != 0);
                w_look();               /* the open windows' frames, too */
            }
            return 1;
        case LK3DIND:
            if (in1 != -1) indtxtmove = (uint8_t)in1;
            if (in2 != -1) indcolchange = (uint8_t)in2;
            return 1;
        case LK3DACT:
            if (in1 != -1) acttxtmove = (uint8_t)in1;
            if (in2 != -1) actcolchange = (uint8_t)in2;
            return 1;
        case INDBUTCOL:
        case ACTBUTCOL:
        case BACKGRCOL:
            if (in1 < 0 || in1 >= ncol)
                return 0;
            if (which == INDBUTCOL) indbutcol = in1;
            else if (which == ACTBUTCOL) actbutcol = in1;
            else backgrcol = in1;
            return 1;
        default:
            return 0;
        }
    }
    if (mode != SV_INQUIRE)
        return 0;
    *out1 = *out2 = 0;
    switch (which) {
    case G4_DESKICON:
        *out1 = (WORD)(UWORD)(gl_dicon >> 16);
        *out2 = (WORD)(UWORD)gl_dicon;
        return 1;
    case G4_3DLOOK:
        *out1 = gl_3d;
        break;
    case LK3DIND:
        if (gl_3d) { *out1 = indtxtmove; *out2 = indcolchange; }
        break;
    case LK3DACT:
        if (gl_3d) { *out1 = acttxtmove; *out2 = actcolchange; }
        break;
    case AD3DVALUE:
        if (gl_3d) *out1 = *out2 = ADJ3DSTD;
        break;
    case INDBUTCOL:
        *out1 = WHITE;
        if (gl_3d) *out1 = indbutcol;
        break;
    case ACTBUTCOL:
        *out1 = WHITE;
        if (gl_3d) *out1 = actbutcol;
        break;
    case BACKGRCOL:
        *out1 = WHITE;
        if (gl_3d) *out1 = backgrcol;
        break;
    default:
        return 0;
    }
    return 1;
}
