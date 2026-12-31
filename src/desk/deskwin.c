/* deskwin.c -- folder windows.
 *
 * The donor's deskwin.c and deskfpd.c, with the window half of its
 * desksupp.c and deskact.c, for the one view this desktop has (icons)
 * and the one order (folders first, then by name).  A window is a
 * WNODE (desk.h): the AES window, its box in the screen tree, the rows
 * of the item grid in view, and the PNODE -- the directory it lists,
 * read through Fsfirst/Fsnext into FNODEs in far memory.
 *
 * Opening a drive icon or a folder lists the directory, names the
 * window after the search spec, puts the total on the information
 * line, and builds the window's items -- a G_ICON per entry in the rows
 * shown -- under its box in the screen tree for the AES to draw when it
 * asks (WM_REDRAW).  Scrolling moves the view a row of the grid and
 * builds the items again; the AES's own rectangle list clips every
 * redraw, so a window under another draws only what shows.
 */
#include "portab.h"
#include "desk.h"

/* The far arena, Malloc'd once: the DTA the listing reads into, then
 * every window's FNODEs, then the windows' saved places (CSAVE), the
 * desktop's copy of the shell buffer, and a DTA per level of a delete's
 * walk (deskfun.c). */
#define ARENA_SIZE  (sizeof(DTA) + (LONG)NUM_WNODES * NUM_FNODES * sizeof(FNODE) \
                     + sizeof(CSAVE) + SIZE_SHELBUF \
                     + (LONG)MAX_DELLEVEL * sizeof(DTA) + COPY_BUF)

/* The INF file's default windows (the donor's desk_inf_data1, "#W"):
 * in character cells, x 2 wide 38 high 12, each one lower. */
#define WIN_XCELL   2
#define WIN_WCELL   38
#define WIN_HCELL   12
static const WORD win_ycell[NUM_WNODES] = { 6, 8, 10, 13 };

/* -- strings and rectangles -------------------------------------------- */

static char *put_str(char *d, FPTR(const char) s)
{
    while (FDEREF(char, s))
        *d++ = FNEXT(char, s);
    *d = 0;
    return d;
}
/* a near string or a far one alike (gem.h, FAR_ARG) */
#define put_str(d, s)   (put_str)((d), FAR_ARG(s))

/* n in decimal at d; the sizes and counts are never negative. */
static char *put_num(char *d, LONG n)
{
    char digits[10];
    WORD i = 0;

    do {
        digits[i++] = (char)('0' + (WORD)(n % 10));
        n /= 10;
    } while (n);
    while (i)
        *d++ = digits[--i];
    *d = 0;
    return d;
}

/* rc_intersect, wind_get_grect and wind_set_grect used to be three more
 * statics here.  They are in the application library now (src/app/gemlib.c),
 * where the desktop having written them itself was the argument for putting
 * them: every GEM program wants the same three, and an ST program arrives
 * already written against gemlib's spelling of them. */
static WORD far_strcmp(FPTR(const char) a, FPTR(const char) b)
{
    while (FDEREF(char, a) && FDEREF(char, a) == FDEREF(char, b)) {
        FINC(char, a);
        FINC(char, b);
    }
    return (WORD)((unsigned char)FDEREF(char, a) - (unsigned char)FDEREF(char, b));
}

static WORD mul_div(WORD m1, WORD m2, WORD d1)
{
    return (WORD)((LONG)m1 * m2 / d1);
}

/* -- the windows ------------------------------------------------------- */

/* Before the first window: the arena, and every WNODE free. */
WORD win_start(void)
{
    LONG arena;
    WORD i;

    G.g_wcnt = 0;
    arena = Malloc((LONG)ARENA_SIZE);
    if (arena <= 0)
        return FALSE;
    G.g_dta = FP_OF(DTA, arena);
    Fsetdta(G.g_dta);
    for (i = 0; i < NUM_WNODES; i++) {
        WNODE *pw = &G.g_wlist[i];
        pw->w_id = 0;
        pw->w_root = (WORD)(DROOT + 1 + i);
        pw->w_path.p_flist =
            FP_OF(FNODE, (arena + (LONG)sizeof(DTA) + (LONG)i * (NUM_FNODES * sizeof(FNODE))));
    }
    G.g_cnxsave = FP_OF(CSAVE, (arena + (LONG)sizeof(DTA)
                                  + (LONG)NUM_WNODES * (NUM_FNODES * sizeof(FNODE))));
    G.g_shelbuf = FIDX(char, FP_OF(char, G.g_cnxsave), sizeof(CSAVE));
    G.g_opdta = FP_OF(DTA, FIDX(char, G.g_shelbuf, SIZE_SHELBUF));
    G.g_copybuf = FP_OF(char, FIDX(DTA, G.g_opdta, MAX_DELLEVEL));
    {                                           /* the donor's is zeroed */
        FPTR(char) p = FP_OF(char, G.g_cnxsave);
        WORD n;
        for (n = 0; n < sizeof(CSAVE); n++)
            FPUTN(char, p, 0);
    }
    return TRUE;
}

WNODE *win_find(WORD wh)
{
    WORD i;

    for (i = 0; i < NUM_WNODES; i++)
        if (G.g_wlist[i].w_id == wh)
            return &G.g_wlist[i];
    return NULL;
}

/* The window on top: the last of ROOT's children, if it is open. */
WNODE *win_ontop(void)
{
    WORD wob = G.g_screen[ROOT].ob_tail;

    if (G.g_screen[wob].ob_width && G.g_screen[wob].ob_height)
        return &G.g_wlist[wob - (DROOT + 1)];
    return NULL;
}

static void win_top(WNODE *pw)
{
    objc_order(TREE_OF(G.g_screen), pw->w_root, NIL);
}

/* Give the window up: the AES's handle, and its box, which goes to the
 * bottom of the stack, right after the desk. */
static void win_free(WNODE *pw)
{
    if (pw->w_id != -1)
        wind_delete(pw->w_id);
    G.g_wcnt--;
    pw->w_id = 0;
    objc_order(TREE_OF(G.g_screen), pw->w_root, 1);
    obj_wfree(pw->w_root, 0, 0, 0, 0);
}

/* A window in the place the next saved slot has (the INF file's
 * defaults, or where a window was when the desktop last exited), its
 * box sized to it, created but not yet open; NULL when all NUM_WNODES
 * are out. */
static WNODE *win_alloc(void)
{
    FPTR(WSAVE) pws;
    WNODE *pw;
    WORD wob;
    GRECT r;

    if (G.g_wcnt == NUM_WNODES)
        return NULL;
    pws = FIDX(WSAVE, FARR(CSAVE, G.g_cnxsave, cs_wnode), G.g_wcnt);
    r.g_x = FGET(WSAVE, pws, x_save);
    r.g_y = FGET(WSAVE, pws, y_save);
    r.g_w = FGET(WSAVE, pws, w_save);
    r.g_h = FGET(WSAVE, pws, h_save);
    wob = obj_walloc(r.g_x, r.g_y, r.g_w, r.g_h);
    if (!wob)
        return NULL;
    G.g_wcnt++;
    pw = &G.g_wlist[wob - (DROOT + 1)];
    pw->w_root = wob;
    pw->w_cvrow = pw->w_cvcol = 0;
    pw->w_pncol = (WORD)((r.g_w - G.g_wchar) / (G.g_wicon + MIN_WINT));
    pw->w_pnrow = (WORD)((r.g_h - G.g_hchar) / (G.g_hicon + MIN_HINT));
    pw->w_vnrow = pw->w_vncol = 0;
    pw->w_id = wind_create(WINDOW_STYLE, G.g_desk.g_x, G.g_desk.g_y,
                           G.g_desk.g_w, G.g_desk.g_h);
    if (pw->w_id != -1)
        return pw;
    win_free(pw);
    return NULL;
}

/* -- the listing ------------------------------------------------------- */

/* The window's FNODE behind item obj, or NULL. */
FPTR(FNODE) win_fnode(WNODE *pw, WORD obj)
{
    FPTR(FNODE) pf = pw->w_path.p_flist;
    WORD i;

    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        if (FGET(FNODE, pf, f_obid) == obj)
            return pf;
    return 0;
}

/* The field the current order compares, the donor's pn_fcomp: date and
 * size run the other way round -- newest and biggest first -- because
 * that is what a person looking for either of them wants at the top.
 * Every order falls back to the name, which is the whole of S_NAME and
 * the tie-break for the rest, so the listing never depends on the order
 * the directory happened to be in.  Except S_NSRT, which is that
 * order. */
static WORD pn_fcomp(const FNODE *a, FPTR(const FNODE) b)
{
    FPTR(const char) ea;
    const char *ta;
    LONG chk = 0;

    switch (G.g_isort) {
    case S_DATE:
        chk = (LONG)FGET(FNODE, b, f_date) - (LONG)a->f_date;
        if (!chk)
            chk = (LONG)FGET(FNODE, b, f_time) - (LONG)a->f_time;
        break;
    case S_SIZE:
        chk = FGET(FNODE, b, f_size) - a->f_size;
        break;
    case S_TYPE:
        for (ta = a->f_name; *ta && *ta != '.'; ta++)
            ;
        for (ea = FARR(FNODE, b, f_name); FDEREF(char, ea) && FDEREF(char, ea) != '.';
             FINC(char, ea))
            ;
        chk = far_strcmp(FP_NEAR(const char, ta), ea);
        break;
    case S_NSRT:
        chk = (LONG)a->f_seq - (LONG)FGET(FNODE, b, f_seq);
        break;
    default:
        break;
    }
    if (chk)
        return chk < 0 ? -1 : 1;
    return far_strcmp(FP_NEAR(const char, a->f_name), FARR(FNODE, b, f_name));
}

/* Folders first -- unless nothing is being sorted, when the directory's
 * own order is the whole of it -- and then the field: the donor's
 * pn_comp. */
static WORD pn_comp(const FNODE *a, FPTR(const FNODE) b)
{
    if (G.g_isort != S_NSRT && ((a->f_attr ^ FGET(FNODE, b, f_attr)) & FA_SUBDIR))
        return (a->f_attr & FA_SUBDIR) ? -1 : 1;
    return pn_fcomp(a, b);
}

/* Take the search spec; FALSE if it does not fit. */
static WORD pn_open(PNODE *pn, const char *spec)
{
    WORD n = 0;

    while (spec[n])
        n++;
    if (n >= LEN_ZPATH)
        return FALSE;
    put_str(pn->p_spec, FP_NEAR(const char, spec));
    pn->p_count = 0;
    pn->p_size = 0;
    return TRUE;
}

/* A near FNODE into a far one, byte by byte: cc65816 5.18 cannot
 * compile a struct assignment between near and far objects over 8 bytes
 * at all (tools/ccbug/README.md, B11); far to far it can. */
static void fn_copy(FPTR(FNODE) d, const FNODE *s)
{
    FPTR(char) pd = FP_OF(char, d);
    const char *ps = (const char *)s;
    WORD n;

    for (n = 0; n < sizeof(FNODE); n++)
        FPUTN(char, pd, *ps++);
}

/* ...and a far one into a near one, for the same reason. */
static void fn_read(FNODE *d, FPTR(const FNODE) s)
{
    char *pd = (char *)d;
    FPTR(const char) qs = FP_OF(const char, s);
    WORD n;

    for (n = 0; n < sizeof(FNODE); n++)
        *pd++ = FNEXT(char, qs);
}

/* -- what the desktop asks --------------------------------------------- */

/* Set preferences' Confirm row (phase 65).  Not in G, for the reason the
 * installed applications are not: G is held to its model byte for byte,
 * and a desk left at its defaults must be the desk it was.  In the INF
 * the bits go out INVERTED, in the "#E" line's second byte -- the one
 * that has always been written as 0 -- so that asking everything, the
 * default, writes exactly the text it always did. */
static WORD desk_confirm = CNF_ALL;

WORD desk_asks(WORD what)
{
    return (WORD)((desk_confirm & what) != 0);
}

void desk_setasks(WORD bits)
{
    desk_confirm = (WORD)(bits & CNF_ALL);
}

/* -- the file mask ------------------------------------------------------ */

/* A window's path is "A:\SUB\" and a MASK, "*.*" until File -> Set file
 * mask says otherwise (phase 64).  How long the directory part is: up to
 * and including its last backslash. */
WORD spec_dirlen(const char *spec)
{
    WORD n, last = 0;

    for (n = 0; spec[n]; n++)
        if (spec[n] == '\\')
            last = (WORD)(n + 1);
    return last;
}

/* Does NAME.EXT match a mask of * and ?, as the DOS matches one?  A name
 * with no extension is NAME. -- so "*.*" is everything, the DOS's rule. */
static WORD mask_match(const char *mask, FPTR(const char) name)
{
    char nm[LEN_ZFNAME + 1];
    const char *m = mask, *star_m = 0, *star_n = 0, *n = nm;
    WORD k, dot = FALSE;

    for (k = 0; FAT(const char, name, k) && k < LEN_ZFNAME - 1; k++) {
        nm[k] = FAT(const char, name, k);
        if (FAT(const char, name, k) == '.')
            dot = TRUE;
    }
    if (!dot)
        nm[k++] = '.';
    nm[k] = 0;
    while (*n) {
        if (*m == '*') {
            star_m = ++m;
            star_n = n;
        } else if (*m == '?' || *m == *n) {
            m++;
            n++;
        } else if (star_m) {
            m = star_m;
            n = ++star_n;
        } else {
            return FALSE;
        }
    }
    while (*m == '*')
        m++;
    return (WORD)(*m == 0);
}

/* Read the directory through the DTA into the FNODEs, each one into its
 * place in the order: the count and the bytes together.  An error from
 * Fsfirst lists nothing. */
static void pn_active(PNODE *pn)
{
    FPTR(DTA) dta = G.g_dta;
    FPTR(FNODE) pf;
    FNODE fn;
    LONG ret;
    WORD count = 0, i;

    char all[LEN_ZPATH];
    WORD dir = spec_dirlen(pn->p_spec);
    const char *mask = pn->p_spec + dir;

    pn->p_size = 0;                             /* read again after a delete */
    pn->p_count = 0;
    /* EVERYTHING is read and the FILES are held to the mask: a folder is
     * always listed, as the TOS desktop lists it, or a mask of *.TXT
     * would hide every way down the tree. */
    for (i = 0; i < dir; i++)
        all[i] = pn->p_spec[i];
    all[i++] = '*';
    all[i++] = '.';
    all[i++] = '*';
    all[i] = 0;
    /* THE DTA THIS READS, set here and not trusted to be set: the
     * delete's counting walk (deskfun.c) sets its own, and Show info on
     * a folder ran it without putting this one back -- every name read
     * after it was the one left here, AUTOEXEC.BAT on every line of
     * every window (phase 83). */
    Fsetdta(dta);
    ret = Fsfirst(all, DISPATTR);
    while (ret == E_OK && count < NUM_FNODES) {
        if (FAT(char, FARR(DTA, dta, d_fname), 0) != '.'
            && ((FGET(DTA, dta, d_attrib) & FA_SUBDIR)
                || mask_match(mask, FARR(DTA, dta, d_fname)))) {
            fn.f_obid = 0;
            fn.f_flags = 0;
            fn.f_seq = count;               /* where the directory had it */
            fn.f_attr = (WORD)(unsigned char)FGET(DTA, dta, d_attrib);
            fn.f_time = FGET(DTA, dta, d_time);
            fn.f_date = FGET(DTA, dta, d_date);
            fn.f_size = FGET(DTA, dta, d_length);
            for (i = 0; i < LEN_ZFNAME - 1 && FAT(char, FARR(DTA, dta, d_fname), i); i++)
                fn.f_name[i] = FAT(char, FARR(DTA, dta, d_fname), i);
            for (; i < LEN_ZFNAME; i++)
                fn.f_name[i] = 0;
            /* insertion: slide the ones after it up one */
            i = count;
            pf = FIDX(FNODE, pn->p_flist, count);
            while (i > 0 && pn_comp(&fn, FIDX(FNODE, pf, -1)) < 0) {
                FMOVE(FNODE, pf, FIDX(FNODE, pf, -1));
                FDEC(FNODE, pf);
                i--;
            }
            fn_copy(pf, &fn);
            count++;
            pn->p_size += fn.f_size;
        }
        ret = Fsnext();
    }
    pn->p_count = count;
}

/* The listing put into the current order where it stands: the same
 * insertion sort pn_active runs as it reads, over what is already
 * there (the donor's pn_sort).  A change of order costs no directory
 * read, which is the whole reason an FNODE carries f_seq. */
static void pn_sort(PNODE *pn)
{
    FPTR(FNODE) pf;
    FNODE fn;
    WORD i, j;

    for (i = 1; i < pn->p_count; i++) {
        pf = FIDX(FNODE, pn->p_flist, i);
        fn_read(&fn, pf);
        j = i;
        while (j > 0 && pn_comp(&fn, FIDX(FNODE, pf, -1)) < 0) {
            FMOVE(FNODE, pf, FIDX(FNODE, pf, -1));
            FDEC(FNODE, pf);
            j--;
        }
        fn_copy(pf, &fn);
    }
}

/* Every open window's listing sorted again: the donor's win_srtall,
 * which runs before the views are built (desktop.c do_viewmenu). */
void win_srtall(void)
{
    WORD i;

    for (i = 0; i < NUM_WNODES; i++)
        if (G.g_wlist[i].w_id)
            pn_sort(&G.g_wlist[i].w_path);
}

/* -- the name and information lines ------------------------------------ */

static void win_sname(WNODE *pw)
{
    char *d = put_str(pw->w_name, " ");

    d = drv_show(d, pw->w_path.p_spec, (WORD)(sizeof pw->w_name - 2));
    put_str(d, " ");
}

/* " 12345 bytes used in 6 items." (the donor's STINFOST). */
static void win_sinfo(WNODE *pw)
{
    char *d = put_str(pw->w_info, " ");

    d = put_num(d, pw->w_path.p_size);
    d = put_str(d, " bytes used in ");
    d = put_num(d, pw->w_path.p_count);
    put_str(d, " items.");
    /* BOTH WORDS, high first.  The high one was written 0 while this was
     * a small-data program and every string was in bank $00; the window's
     * name and information line live in G, and G went to far memory when
     * the desktop's resource did (2026-09-19).  A truncated address here
     * draws whatever is at the same offset in bank $00. */
    wind_set(pw->w_id, WF_INFO,
             (WORD)((uint32_t)pw->w_info >> 16),
             (WORD)(uint32_t)pw->w_info, 0, 0);
}

/* -- the view ---------------------------------------------------------- */

/* THE EXTENSIONS THAT MEAN "A PROGRAM", in the ST's vocabulary.
 *
 *   PRG  a GEM program: what gem4xe ships.
 *   G4A  the same thing under the container's own name, which is what
 *        0.5 and everything before it shipped -- kept so a disk somebody
 *        already has keeps working.
 *   APP  a GEM program under its other Atari name.
 *   TOS  a program that does not use the AES.  It means something real
 *        here rather than being accepted for the look of it: GEMDOS has
 *        a VT-52 console on GEM's screen and src/m32_con.c is exactly
 *        such a program (docs/phase42.md).
 *   TTP  a TOS program that Takes Parameters -- the desktop asks for a
 *        command line before running it, which is the whole difference,
 *        and the one extension that changes what do_open does.
 *
 * and the 8-bit Atari's own (phase 162): COM, XEX, EXE, OBJ -- a plain
 * program, which GEM ends to run, and starts again after (src/aes/shel.c,
 * sh_plain).  Opening one is the same shel_write as opening a GEM one.
 *
 * The extension is the ROLE.  The FORMAT is checked by the loader, which
 * reads the file's magic and refuses anything that is not gem4xe's
 * (src/sys/app.c, APP_E_MAGIC) -- so a 68000 .PRG or .TOS off a real
 * Atari is turned away with a message rather than run -- or, for the
 * 8-bit names, the Atari's $FF $FF. */
static const char FAR win_exts[][4] = {
    "PRG", "G4A", "APP", "TOS", "TTP", "COM", "XEX", "EXE", "OBJ"
#ifdef __CALYPSI_TARGET_6502__
    , "G6A"                             /* a 6502 program (docs/6502.md, 5d) */
#endif
};
#ifdef __CALYPSI_TARGET_6502__
#define WIN_NEXTS  10
#else
#define WIN_NEXTS  9
#endif
#define WIN_TTP    4                    /* its index above: the one that asks */

/* Which of win_exts[] the name ends in, or -1.  The name is the DOS's
 * own upper case, so a plain compare is the right one. */
static WORD win_extof(FPTR(const FNODE) pf)
{
    FPTR(const char) s = FARR(FNODE, pf, f_name);
    WORD i;

    while (FDEREF(char, s) && FDEREF(char, s) != '.')
        FINC(char, s);
    if (FAT(const char, s, 0) != '.' || FAT(const char, s, 4))
        return -1;
    for (i = 0; i < WIN_NEXTS; i++)
        if (FAT(const char, s, 1) == win_exts[i][0] && FAT(const char, s, 2) == win_exts[i][1]
            && FAT(const char, s, 3) == win_exts[i][2])
            return i;
    return -1;
}

/* Which icon an entry gets: a folder, a program, or a document. */
static WORD win_which(FPTR(const FNODE) pf)
{
    if (FGET(FNODE, pf, f_attr) & FA_SUBDIR)
        return IB_FOLDER;
    return (WORD)(win_extof(pf) >= 0 ? IB_APPL : IB_DOCU);
}

/* What an item of the current view fills, and the space in front of it
 * (the donor's win_view).  ONE DEPARTURE: the donor makes a text line's
 * left margin `2*gl_wchar - 1`, an odd number, to land the text on a
 * byte boundary and reach the ST's fast text output.  Here the
 * arithmetic inverts -- 4bpp packs two pixels to a byte, so an ODD x is
 * the pre-shifted strip and the slow path (docs/phase2b.md) -- so the
 * margin is even. */
void win_view(void)
{
    GRECT t;

    if (G.g_iview == V_TEXT) {
        G.g_iwext = (WORD)(LEN_FNODE * G.g_wchar);
        G.g_ihext = G.g_hchar;
        G.g_iwint = (WORD)(2 * G.g_wchar);
        G.g_ihint = 2;
    } else {
        G.g_iwext = G.g_wicon;
        G.g_ihext = G.g_hicon;
        G.g_iwint = MIN_WINT;
        G.g_ihint = MIN_HINT;
    }
    /* ...and the grid a window that does NOT size to fit is laid out on:
     * the columns the widest window this screen can show would hold.  It
     * belongs here because it is a property of the view and the screen
     * and of nothing else, so it is settled once per view change rather
     * than per window (the donor's win_view). */
    wind_calc(WC_WORK, WINDOW_STYLE, G.g_desk.g_x, G.g_desk.g_y,
              G.g_desk.g_w, G.g_desk.g_h, &t.g_x, &t.g_y, &t.g_w, &t.g_h);
    G.g_icols = (WORD)(t.g_w / (G.g_iwext + G.g_iwint));
    if (G.g_icols < 1)
        G.g_icols = 1;
}

/* A number into n places, right-aligned, padded with `pad`; the places
 * are filled from the right, so a value too long for them loses its
 * high digits rather than the field's shape. */
static void win_num(char *d, WORD n, LONG value, char pad)
{
    WORD i = n;

    while (i > 0) {
        d[--i] = (char)('0' + (WORD)(value % 10));
        value /= 10;
        if (!value)
            break;
    }
    while (i > 0)
        d[--i] = pad;
}

/* One line of the text view, from the template the resource carries
 * (tools/deskrsc.py, STFLINE).  Each RUN of a placeholder letter takes
 * one field, in the template's own order and width: a translation may
 * move the columns, change the separators or leave a field out, and
 * none of that is written here.  A run shorter than its field truncates
 * it, a longer one pads it.  Anything that is not a placeholder is
 * copied as it stands. */
static void win_line(char *d, FPTR(const FNODE) pf)
{
    FPTR(const char) t = G.g_fline;
    FPTR(const char) s;
    char *end = d + LEN_FNODE - 1;
    WORD n, i;
    char c;

    while (FDEREF(char, t) && d < end) {
        c = FDEREF(char, t);
        for (n = 1; FAT(char, t, n) == c; n++)
            ;
        if (n > (WORD)(end - d))
            n = (WORD)(end - d);
        switch (c) {
        case 'f':                               /* the mark, one of three */
            for (i = 0; i < n; i++)
                d[i] = FAT(char, G.g_fmark, (FGET(FNODE, pf, f_attr) & FA_SUBDIR) ? 0
                                 : (FGET(FNODE, pf, f_attr) & FA_RDONLY) ? 1 : 2);
            break;
        case 'n':                               /* the name up to the dot */
        case 'e':                               /* ...and what follows it */
            s = FARR(FNODE, pf, f_name);
            if (c == 'e') {
                while (FDEREF(char, s) && FDEREF(char, s) != '.')
                    FINC(char, s);
                if (FDEREF(char, s))
                    FINC(char, s);
            }
            for (i = 0; i < n; i++)
                d[i] = (FDEREF(char, s) && FDEREF(char, s) != '.') ? FNEXT(char, s) : ' ';
            break;
        case 's':                               /* a folder's size is what it
                                                 * holds, and Show info is
                                                 * where the walk for that is */
            if (FGET(FNODE, pf, f_attr) & FA_SUBDIR)
                for (i = 0; i < n; i++)
                    d[i] = ' ';
            else
                win_num(d, n, FGET(FNODE, pf, f_size), ' ');
            break;
        case 'd':
            win_num(d, n, (LONG)(FGET(FNODE, pf, f_date) & 0x1F), '0');
            break;
        case 'm':
            win_num(d, n, (LONG)((FGET(FNODE, pf, f_date) >> 5) & 0x0F), '0');
            break;
        case 'y':
            win_num(d, n, (LONG)(((FGET(FNODE, pf, f_date) >> 9) + 80) % 100), '0');
            break;
        case 'H':
            win_num(d, n, (LONG)((FGET(FNODE, pf, f_time) >> 11) & 0x1F), '0');
            break;
        case 'M':
            win_num(d, n, (LONG)((FGET(FNODE, pf, f_time) >> 5) & 0x3F), '0');
            break;
        default:
            for (i = 0; i < n; i++)
                d[i] = c;
            break;
        }
        d += n;
        t += n;
    }
    *d = 0;
}

/* The window's items for the view over work area *r: the grid that
 * fits (the donor's win_ocalc), then an item per entry in the rows
 * shown, and the sliders to match. */
static void win_bldview(WNODE *pw, const GRECT *r)
{
    WORD iwspc = (WORD)(G.g_iwext + G.g_iwint);
    WORD ihspc = (WORD)(G.g_ihext + G.g_ihint);
    FPTR(FNODE) pf;
    WORD wfit, hfit, i, n, row, col, obid, which, pool;

    obj_wfree(pw->w_root, r->g_x, r->g_y, r->g_w, r->g_h);

    wfit = r->g_w / iwspc;
    if (wfit < 1)
        wfit = 1;
    hfit = r->g_h / ihspc;
    if (hfit < 1)
        hfit = 1;
    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        FSET(FNODE, pf, f_obid, 0);
    /* THE GRID THE LISTING IS LAID ON.  With size to fit the columns are
     * the window's own, so the items reflow as it is resized and nothing
     * ever scrolls sideways; without it they are laid out for the widest
     * window this screen can show (g_icols) and the window scrolls over
     * that, which is what keeps an item under the same finger while the
     * window is resized.  The donor's win_ocalc. */
    if (G.g_ifit) {
        pw->w_vncol = wfit;
        pw->w_vnrow = (WORD)((pw->w_path.p_count + wfit - 1) / wfit);
    } else {
        WORD cols = G.g_icols;
        pw->w_vncol = pw->w_path.p_count < cols ? pw->w_path.p_count : cols;
        pw->w_vnrow = (WORD)((pw->w_path.p_count + cols - 1) / cols);
    }
    if (pw->w_vncol < 1)
        pw->w_vncol = 1;
    if (pw->w_vnrow < 1)
        pw->w_vnrow = 1;
    pw->w_pncol = wfit;
    pw->w_pnrow = hfit < pw->w_vnrow ? hfit : pw->w_vnrow;
    /* ...AND NO MORE ROWS THAN THERE ARE ITEMS LEFT FOR.  The pool is
     * shared by the desk and every window; a window that counted rows it
     * had no items to show had a full slider and entries nothing could
     * reach.  One row at least, so that there is always a scroll. */
    pool = 0;
    for (i = G.g_screenfree; i >= WOBS_START; i = G.g_screen[i].ob_next)
        pool++;
    pool /= wfit < pw->w_vncol ? wfit : pw->w_vncol;
    if (pool < 1)
        pool = 1;
    if (pw->w_pnrow > pool)
        pw->w_pnrow = pool;
    /* a window that grew shows earlier rows and columns rather than blank */
    n = wfit < pw->w_vncol ? wfit : pw->w_vncol;
    while (pw->w_vncol - pw->w_cvcol < n)
        pw->w_cvcol--;
    while (pw->w_vnrow - pw->w_cvrow < pw->w_pnrow)
        pw->w_cvrow--;

    hfit = (WORD)(pw->w_vnrow - pw->w_cvrow);
    if (hfit > pw->w_pnrow + 1)
        hfit = (WORD)(pw->w_pnrow + 1);         /* a row may show in part */
    if (hfit > pool)
        hfit = pool;
    for (row = 0; row < hfit; row++) {
        for (col = 0; col < pw->w_pncol; col++) {
            WORD vcol = (WORD)(pw->w_cvcol + col);

            if (vcol >= pw->w_vncol)
                break;                          /* past the last column */
            i = (WORD)((pw->w_cvrow + row) * pw->w_vncol + vcol);
            if (i >= pw->w_path.p_count)
                break;                          /* past the last entry */
            pf = FIDX(FNODE, pw->w_path.p_flist, i);
            if (G.g_iview == V_TEXT) {
                obid = obj_text(pw->w_root, (WORD)(col * iwspc + G.g_iwint),
                                (WORD)(row * ihspc + G.g_ihint),
                                G.g_iwext, G.g_ihext);
                if (obid)
                    win_line(obj_info(obid)->line, pf);
            } else {
                which = win_which(pf);
                obid = obj_icon(pw->w_root, (WORD)(col * iwspc + G.g_iwint),
                                (WORD)(row * ihspc + G.g_ihint), which,
                                FARR(FNODE, pf, f_name), 0);
            }
            if (!obid) {
                row = hfit;                     /* no items left: stop */
                break;
            }
            FSET(FNODE, pf, f_obid, obid);
            /* WHITEBAK on an icon only: on a G_STRING -- the text view's
             * lines -- it is MagiC's "underline a shortcut" (objc.c) */
            G.g_screen[obid].ob_state =
                (UWORD)((G.g_iview == V_TEXT ? 0 : WHITEBAK)
                        | ((FGET(FNODE, pf, f_flags) & F_SELECTED) ? SELECTED : 0));
            G.g_screen[obid].ob_flags = NONE;
        }
    }

    wind_set(pw->w_id, WF_HSLSIZ,
             pw->w_vncol > pw->w_pncol
                 ? mul_div(pw->w_pncol, 1000, pw->w_vncol) : 1000, 0, 0, 0);
    wind_set(pw->w_id, WF_HSLIDE,
             pw->w_vncol > pw->w_pncol
                 ? mul_div(pw->w_cvcol, 1000, (WORD)(pw->w_vncol - pw->w_pncol))
                 : 0, 0, 0, 0);
    wind_set(pw->w_id, WF_VSLSIZ, mul_div(pw->w_pnrow, 1000, pw->w_vnrow), 0, 0, 0);
    wind_set(pw->w_id, WF_VSLIDE,
             pw->w_vnrow > pw->w_pnrow
                 ? mul_div(pw->w_cvrow, 1000, (WORD)(pw->w_vnrow - pw->w_pnrow)) : 0,
             0, 0, 0);
}

/* Build the window's items again over its work area. */
static void desk_verify(WORD wh)
{
    WNODE *pw = win_find(wh);
    GRECT t;

    if (pw) {
        wind_get_grect(wh, WF_WORKXYWH, &t);
        win_bldview(pw, &t);
    }
}

/* Draw wh's tree -- the desk's, or the window's box and items -- once
 * per rectangle of its list that meets *pc. */
/* ON THE 6502 this file is three banks -- it is ~35 KB of 6502 code with
 * its veneers (docs/6502.md, 5c-3) -- and this is where the second starts.
 * BANK_TEXT is nothing on the 65C816. */
BANK_TEXT("pb4")

void do_wredraw(WORD wh, const GRECT *pc)
{
    WORD root = DROOT;
    GRECT t;

    if (wh != DESKWH) {
        WNODE *pw = win_find(wh);
        if (!pw)
            return;
        root = pw->w_root;
    }
    graf_mouse(M_OFF, 0);
    wind_get_grect(wh, WF_FIRSTXYWH, &t);
    while (t.g_w && t.g_h) {
        if (rc_intersect(pc, &t))
            objc_draw(TREE_OF(G.g_screen), root, MAX_DEPTH, t.g_x, t.g_y, t.g_w, t.g_h);
        wind_get_grect(wh, WF_NEXTXYWH, &t);
    }
    graf_mouse(M_ON, 0);
}

/* Show the view from row newcv, if that is a change. */
static void win_scroll(WNODE *pw, WORD newcv)
{
    GRECT t;

    if (newcv > pw->w_vnrow - pw->w_pnrow)
        newcv = (WORD)(pw->w_vnrow - pw->w_pnrow);
    if (newcv < 0)
        newcv = 0;
    if (newcv == pw->w_cvrow)
        return;
    pw->w_cvrow = newcv;
    wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
    win_bldview(pw, &t);
    do_wredraw(pw->w_id, &t);
}

/* Sideways, the same way: only a window that is not sizing to fit has
 * anywhere to go, because with size to fit w_vncol IS w_pncol. */
static void win_hscroll(WNODE *pw, WORD newcv)
{
    GRECT t;

    if (newcv > pw->w_vncol - pw->w_pncol)
        newcv = (WORD)(pw->w_vncol - pw->w_pncol);
    if (newcv < 0)
        newcv = 0;
    if (newcv == pw->w_cvcol)
        return;
    pw->w_cvcol = newcv;
    wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
    win_bldview(pw, &t);
    do_wredraw(pw->w_id, &t);
}

static void win_arrow(WNODE *pw, WORD arrow)
{
    switch (arrow) {
    case WA_UPPAGE:
        win_scroll(pw, (WORD)(pw->w_cvrow - pw->w_pnrow));
        break;
    case WA_DNPAGE:
        win_scroll(pw, (WORD)(pw->w_cvrow + pw->w_pnrow));
        break;
    case WA_UPLINE:
        win_scroll(pw, (WORD)(pw->w_cvrow - 1));
        break;
    case WA_DNLINE:
        win_scroll(pw, (WORD)(pw->w_cvrow + 1));
        break;
    case WA_LFPAGE:
        win_hscroll(pw, (WORD)(pw->w_cvcol - pw->w_pncol));
        break;
    case WA_RTPAGE:
        win_hscroll(pw, (WORD)(pw->w_cvcol + pw->w_pncol));
        break;
    case WA_LFLINE:
        win_hscroll(pw, (WORD)(pw->w_cvcol - 1));
        break;
    case WA_RTLINE:
        win_hscroll(pw, (WORD)(pw->w_cvcol + 1));
        break;
    default:
        break;
    }
}

static void win_slide(WNODE *pw, WORD permille)
{
    win_scroll(pw, mul_div(permille, (WORD)(pw->w_vnrow - pw->w_pnrow), 1000));
}

static void win_hslide(WNODE *pw, WORD permille)
{
    win_hscroll(pw, mul_div(permille, (WORD)(pw->w_vncol - pw->w_pncol), 1000));
}

/* -- selection --------------------------------------------------------- */

/* Select item obj, or deselect it, and redraw it if asked. */
void act_chg(WORD wh, WORD root, WORD obj, WORD set, WORD dodraw)
{
    OBJECT *pob = &G.g_screen[obj];
    UWORD state = pob->ob_state;
    GRECT t;

    state = set ? (UWORD)(state | SELECTED) : (UWORD)(state & ~SELECTED);
    if (state == pob->ob_state)
        return;
    pob->ob_state = state;
    if (root != DROOT) {
        FPTR(FNODE) pf = win_fnode(&G.g_wlist[root - (DROOT + 1)], obj);
        if (pf)
            FSET(FNODE, pf, f_flags, set ? (WORD)(FGET(FNODE, pf, f_flags) | F_SELECTED)
                              : (WORD)(FGET(FNODE, pf, f_flags) & ~F_SELECTED));
    }
    if (dodraw) {
        objc_offset(TREE_OF(G.g_screen), obj, &t.g_x, &t.g_y);
        t.g_w = pob->ob_width;
        t.g_h = pob->ob_height;
        do_wredraw(wh, &t);
    }
}

/* Select item obj under root and no other there; obj 0 selects none. */
void act_select(WORD wh, WORD root, WORD obj)
{
    WORD i;

    for (i = G.g_screen[root].ob_head; i >= WOBS_START; i = G.g_screen[i].ob_next)
        act_chg(wh, root, i, i == obj, TRUE);
}

/* What a CLICK does to the selection -- the donor's act_bsclick
 * (deskact.c), reached only once a press has turned out not to be a
 * drag (desktop.c hndl_button).
 *
 * SHIFT adds an item to the selection or takes it out again, which is
 * the only modifier this machine can be asked about while the button is
 * down (docs/phase18.md); without it the item clicked becomes the whole
 * selection, and a click on nothing clears it.  An item that is already
 * selected is left alone, so that clicking one of several and dragging
 * carries all of them. */
void act_bsclick(WORD wh, WORD root, WORD obj, WORD kstate)
{
    if (kstate & (MODE_LSHIFT | MODE_RSHIFT)) {
        if (obj)
            act_chg(wh, root, obj,
                    (WORD)!(G.g_screen[obj].ob_state & SELECTED), TRUE);
        return;
    }
    if (!obj || !(G.g_screen[obj].ob_state & SELECTED))
        act_select(wh, root, obj);
}

/* Everything of a window's whose cell the rectangle touches, selected;
 * everything it does not touch, deselected.  What a rubber band leaves
 * behind (the donor's act_allselect, deskact.c) -- and on this machine
 * the only way to select several things at once that a test harness can
 * drive, because SHIFT cannot be held down through one (docs/phase26.md). */
void act_allselect(WORD wh, WORD root, const GRECT *box)
{
    WORD i;

    for (i = G.g_screen[root].ob_head; i >= WOBS_START; i = G.g_screen[i].ob_next) {
        GRECT t;

        objc_offset(TREE_OF(G.g_screen), i, &t.g_x, &t.g_y);
        t.g_w = G.g_screen[i].ob_width;
        t.g_h = G.g_screen[i].ob_height;
        act_chg(wh, root, i, rc_intersect(box, &t), TRUE);
    }
}

/* File -> Select all: every item the window lists, not only those in
 * view -- the listing's own flags, which is what Delete and a drag work
 * from, then the objects that are showing, drawn. */
void act_selall(WNODE *pw)
{
    FPTR(FNODE) pf = pw->w_path.p_flist;
    WORD i;

    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        FSET(FNODE, pf, f_flags, (WORD)(FGET(FNODE, pf, f_flags) | F_SELECTED));
    for (i = G.g_screen[pw->w_root].ob_head; i >= WOBS_START;
         i = G.g_screen[i].ob_next)
        act_chg(pw->w_id, pw->w_root, i, TRUE, TRUE);
}

/* File -> Cycle windows: the one at the bottom to the top, as a click on
 * it would, through the desktop's own WM_TOPPED -- ROOT's children are
 * in stacking order, bottom-most first (cnx_put). */
void win_cycle(void)
{
    WORD wob, msg[8];

    for (wob = G.g_screen[ROOT].ob_head; wob > ROOT; wob = G.g_screen[wob].ob_next) {
        WNODE *pw;

        if (wob == DROOT)
            continue;
        pw = &G.g_wlist[wob - (DROOT + 1)];
        if (pw->w_id <= 0 || pw == win_ontop())
            continue;
        msg[0] = WM_TOPPED;
        msg[1] = msg[2] = 0;
        msg[3] = pw->w_id;
        hndl_wmsg(msg);
        return;
    }
}

/* How many of a window's items are selected, and the first of them
 * (0 when none): what the File menu asks before it does anything. */
WORD act_count(WORD root, WORD *pfirst)
{
    WORD i, n = 0;

    *pfirst = 0;
    for (i = G.g_screen[root].ob_head; i >= WOBS_START; i = G.g_screen[i].ob_next)
        if (G.g_screen[i].ob_state & SELECTED) {
            if (!n)
                *pfirst = i;
            n++;
        }
    return n;
}

/* The window, and the window handle, an item is in. */
static WORD obj_parent(WORD obj)
{
    while (obj >= WOBS_START)
        obj = G.g_screen[obj].ob_next;
    return obj;
}

static WORD obj_wh(WORD parent)
{
    return parent == DROOT ? DESKWH : G.g_wlist[parent - (DROOT + 1)].w_id;
}

/* -- opening ----------------------------------------------------------- */

/* Where a window may go: x on a 16-pixel boundary, below the menu bar. */
static void do_xyfix(WORD *px, WORD *py)
{
    *px = (WORD)((*px + 8) & 0xFFF0);
    if (*py < G.g_desk.g_y)
        *py = G.g_desk.g_y;
}

/* Open the window at *pt, growing from the icon curr (which is
 * deselected) when there is one; a window already open moves nothing. */
static void do_wopen(WORD new_win, WORD wh, WORD curr, const GRECT *pt)
{
    GRECT t = *pt, c;

    do_xyfix(&t.g_x, &t.g_y);
    if (curr > 0) {
        WORD croot = obj_parent(curr);
        objc_offset(TREE_OF(G.g_screen), curr, &c.g_x, &c.g_y);
        c.g_w = G.g_screen[curr].ob_width;
        c.g_h = G.g_screen[curr].ob_height;
        graf_growbox(c.g_x, c.g_y, c.g_w, c.g_h, t.g_x, t.g_y, t.g_w, t.g_h);
        act_chg(obj_wh(croot), croot, curr, FALSE, new_win);
    }
    if (new_win)
        wind_open(wh, t.g_x, t.g_y, t.g_w, t.g_h);
}

/* The window between its full size and the size before that. */
void do_wfull(WORD wh)
{
    GRECT curr, prev, full;

    wind_get_grect(wh, WF_CURRXYWH, &curr);
    wind_get_grect(wh, WF_PREVXYWH, &prev);
    wind_get_grect(wh, WF_FULLXYWH, &full);
    if (curr.g_x == full.g_x && curr.g_y == full.g_y
     && curr.g_w == full.g_w && curr.g_h == full.g_h) {
        wind_set_grect(wh, WF_CURRXYWH, &prev);
        graf_shrinkbox(prev.g_x, prev.g_y, prev.g_w, prev.g_h,
                       full.g_x, full.g_y, full.g_w, full.g_h);
    } else {
        graf_growbox(curr.g_x, curr.g_y, curr.g_w, curr.g_h,
                     full.g_x, full.g_y, full.g_w, full.g_h);
        wind_set_grect(wh, WF_CURRXYWH, &full);
    }
}

/* List path in the window and show it: a new window opens at *pt, an
 * open one is redrawn where it is. */
static WORD do_diropen(WNODE *pw, WORD new_win, WORD curr, const char *path,
                       const GRECT *pt, WORD redraw)
{
    GRECT t;

    desk_busy(TRUE);
    if (!pn_open(&pw->w_path, path)) {
        desk_busy(FALSE);
        return FALSE;
    }
    pn_active(&pw->w_path);
    win_sname(pw);
    win_sinfo(pw);
    wind_set(pw->w_id, WF_NAME,
             (WORD)((uint32_t)pw->w_name >> 16),
             (WORD)(uint32_t)pw->w_name, 0, 0);
    do_wopen(new_win, pw->w_id, curr, pt);
    if (new_win)
        win_top(pw);
    desk_verify(pw->w_id);
    if (redraw && !new_win) {
        wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
        do_wredraw(pw->w_id, &t);
    }
    desk_busy(FALSE);
    return TRUE;
}

/* Every open window's items built again over its work area, and then
 * every one of them drawn: the donor's win_bdall and win_shwall, which
 * a change of view needs one after the other -- all the building
 * first, so that no window is drawn in the new view beside one still
 * standing in the old. */
void win_bdall(void)
{
    WORD i;

    for (i = 0; i < NUM_WNODES; i++)
        if (G.g_wlist[i].w_id)
            desk_verify(G.g_wlist[i].w_id);
}

void win_shwall(void)
{
    GRECT t;
    WORD i;

    for (i = 0; i < NUM_WNODES; i++)
        if (G.g_wlist[i].w_id) {
            wind_get_grect(G.g_wlist[i].w_id, WF_WORKXYWH, &t);
            do_wredraw(G.g_wlist[i].w_id, &t);
        }
}

/* The window's directory listed again, after something on the disk
 * changed it: the same place, the same view, the items rebuilt.  The
 * listing's DTA is put back first -- a delete's walk leaves its own
 * (deskfun.c). */
void win_rebld(WNODE *pw)
{
    GRECT t;

    desk_busy(TRUE);
    Fsetdta(G.g_dta);
    pn_active(&pw->w_path);
    win_sname(pw);
    win_sinfo(pw);
    wind_set(pw->w_id, WF_NAME,
             (WORD)((uint32_t)pw->w_name >> 16),
             (WORD)(uint32_t)pw->w_name, 0, 0);
    desk_verify(pw->w_id);
    wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
    do_wredraw(pw->w_id, &t);
    desk_busy(FALSE);
}

/* A drive icon: its root in a new window. */
static WORD do_dopen(WORD curr)
{
    WNODE *pw;
    char path[8];

    pw = win_alloc();
    if (!pw) {
        fun_alert(1, STNOWIND);
        act_chg(DESKWH, DROOT, curr, FALSE, TRUE);
        return FALSE;
    }
    path[0] = (char)icon_letter(curr);
    path[1] = ':';
    path[2] = '\\';
    path[3] = '*';
    path[4] = '.';
    path[5] = '*';
    path[6] = 0;
    if (!do_diropen(pw, TRUE, curr, path, (const GRECT *)&G.g_screen[pw->w_root].ob_x, TRUE)) {
        win_free(pw);
        act_chg(DESKWH, DROOT, curr, FALSE, TRUE);
        return FALSE;
    }
    return TRUE;
}

/* A folder in a window: its listing in the same window. */
static WORD do_fopen(WNODE *pw, WORD curr, FPTR(const char) name)
{
    char path[LEN_ZPATH];
    const char *spec = pw->w_path.p_spec;
    GRECT t;
    WORD n = 0, i;

    const char *mask;

    wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
    n = spec_dirlen(spec);                      /* "A:\SUB\" */
    mask = spec + n;                            /* the window's mask goes
                                                 * down with it */
    for (i = 0; i < n; i++)
        path[i] = spec[i];
    while (FDEREF(char, name) && i < LEN_ZPATH - 14)
        path[i++] = FNEXT(char, name);
    if (FDEREF(char, name))
        return FALSE;
    path[i++] = '\\';
    while (*mask && i < LEN_ZPATH - 1)
        path[i++] = *mask++;
    path[i] = 0;
    return do_diropen(pw, FALSE, curr, path, &t, TRUE);
}

/* File -> Set file mask: the window listed again, in the same place,
 * through its new mask -- "" means everything. */
void win_setmask(WNODE *pw, const char *mask)
{
    char path[LEN_ZPATH];
    const char *spec = pw->w_path.p_spec;
    GRECT t;
    WORD n = spec_dirlen(spec), i;

    for (i = 0; i < n; i++)
        path[i] = spec[i];
    if (!*mask)
        mask = "*.*";
    while (*mask && i < LEN_ZPATH - 1)
        path[i++] = *mask++;
    path[i] = 0;
    wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
    (void)do_diropen(pw, FALSE, 0, path, &t, TRUE);
}

/* A program in a window: its folder becomes the default directory and
 * the program the shell's next command (the donor's do_aopen, pro_run
 * and pro_exec).  TRUE when the shell took it -- the desktop's main
 * loop is then done, and the shell runs the program once the desktop
 * has exited.  The icon shrinks to the desk on the way out, deselected
 * but not redrawn, as the donor has it.
 *
 * Not static: the compiler inlines a static function with one call
 * site, and this one's path and tail (176 bytes) would then sit in
 * do_open's frame under every window it opens -- the desktop's deepest
 * stack, 164 bytes deeper (milestone 6).  External, it keeps its own
 * frame, paid only on the way out to a program. */
/* THE ONE WAY A PROGRAM IS RUN: `app_path` the program's whole path,
 * of which the first `dir` characters are its directory -- made the
 * current one, the TOS desktop's "default directory: application" --
 * and `args` its command tail, or none.  A double-click on a program, a
 * document of a type somebody installed, and a file dropped on a
 * program's icon all end here (docs/phase61.md).  pw and curr are the
 * window put back when the program is refused. */
static WORD run_prog(char *app_path, WORD dir, const char *args,
                     WNODE *pw, WORD curr)
{
    char tail[SH_TAILLEN];
    WORD i, k, ret;
    char keep = app_path[dir];

    app_path[dir] = 0;
    desk_busy(TRUE);                            /* set_default_path: disk i/o */
    Dsetdrv((WORD)(app_path[0] - 'A'));
    if (Dsetpath(app_path) < 0) {
        desk_busy(FALSE);
        fun_alert(1, STDEFDIR);
        return FALSE;
    }
    desk_busy(FALSE);
    app_path[dir] = keep;                       /* the full path again */
    for (i = 0; i < SH_TAILLEN; i++)            /* pro_run: no arguments, */
        tail[i] = 0;                            /* the CR after the NUL */
    tail[2] = 0x0D;
    /* ...UNLESS IT TAKES PARAMETERS.  A .TTP is a program that wants a
     * command line, which is the only thing the extension means, so the
     * desktop asks for one and passes it in the ST's shape: a length
     * byte, the characters, then the CR.  Cancelling the prompt runs it
     * with none rather than not running it, which is what the ST's
     * desktop does -- an empty line is a legitimate answer. */
    if (args && args[0]) {
        for (k = 0; args[k] && k < SH_TAILLEN - 3; k++)
            tail[k + 1] = args[k];
        tail[0] = (char)k;
        tail[k + 1] = 0x0D;
        tail[k + 2] = 0;
    }
    desk_busy(TRUE);                            /* pro_exec */
    ret = shel_write(SHW_EXEC, 1, 1, app_path, tail);
    if (!ret)
        desk_busy(FALSE);
    if (pw)
        do_wopen(FALSE, pw->w_id, curr, &G.g_desk);
    return ret;
}

/* THE CARTRIDGE ON THE DESK (phase 165): run as a program is, by the
 * name the AES knows it by, SH_CARTRIDGE -- GEM ends, the cartridge (or
 * the XL/XE's own BASIC) runs, and its DOS brings GEM back.  The name in
 * a buffer of this frame, not the literal: the desktop is a large-data
 * program and a far string does not reach the AES (phase 50's bounce). */
WORD do_cart(void)
{
    static const char FAR car[] = SH_CARTRIDGE;
    char cmd[8], tail[4];
    WORD i, ret;

    for (i = 0; i < 7 && car[i]; i++)
        cmd[i] = car[i];
    cmd[i] = 0;
    tail[0] = 0;                                /* pro_run: no arguments */
    tail[1] = 0x0D;
    tail[2] = 0;
    desk_busy(TRUE);
    ret = shel_write(SHW_EXEC, 0, 0, cmd, tail);
    if (!ret)
        desk_busy(FALSE);
    return ret;
}

/* A window's directory and a name in it, as one path: "A:\SUB\" and
 * "NAME.EXT" into `out`, LEN_ZPATH.  The directory's length, or -1 when
 * the whole will not fit. */
static WORD win_pathof(const WNODE *pw, FPTR(const char) name, char *out)
{
    const char *spec = pw->w_path.p_spec;
    WORD n = 0, k = 0, i;

    n = spec_dirlen(spec);                      /* "A:\SUB\", less the mask */
    while (FAT(char, name, k))
        k++;
    if (n + k >= LEN_ZPATH)
        return -1;
    for (i = 0; i < n; i++)
        out[i] = spec[i];
    for (k = 0; FAT(char, name, k); k++)
        out[i++] = FAT(char, name, k);
    out[i] = 0;
    return n;
}

WORD do_aopen(WNODE *pw, WORD curr, FPTR(const char) name,
              const char *args)
{
    char app_path[LEN_ZPATH];
    WORD dir = win_pathof(pw, name, app_path);

    if (dir < 0)                                /* the full path must fit */
        return FALSE;
    return run_prog(app_path, dir, args, pw, curr);
}

/* -- the desk's drive icons ---------------------------------------------- */

/* Options -> Install icon (phase 74): the drive icons on the desk, as a
 * person has chosen them -- which drives, and what each is called.  Until
 * somebody installs or removes one the desk shows the DOS's drive map, as
 * it always has; after, it shows this set, and DESKTOP.INF keeps it as
 * "#M" lines, EmuTOS's form ("#M 00 00 01 FF E DISK D5:@ @" -- the letter,
 * because a path is GEMDOS's).  An INF with no "#M" is the map again.
 *
 * Not in G, for the same reason as the installed applications below: a
 * desk nobody has changed is exactly the desk it was. */
#define N_DRVICONS 8                    /* D1: to D8: */
static char drv_names[N_DRVICONS][LABEL_LEN];   /* "" for no icon */
static WORD drv_own;                    /* the set is somebody's */

WORD drv_own_set(void)
{
    return drv_own;
}

/* The label of drive (0 for D1:) in the chosen set, or 0 for none. */
const char *drv_icon_label(WORD drive)
{
    if (drive < 0 || drive >= N_DRVICONS || !drv_names[drive][0])
        return 0;
    return drv_names[drive];
}

/* Take the set over from the desk as it is, the first time somebody
 * changes it: the map's icons, each with the label it shows. */
void drv_icon_seed(WORD drive, const char *label)
{
    WORD i;

    if (drive < 0 || drive >= N_DRVICONS)
        return;
    for (i = 0; label[i] && i < LABEL_LEN - 1; i++)
        drv_names[drive][i] = label[i];
    drv_names[drive][i] = 0;
}

void drv_icon_own(void)
{
    WORD i;

    if (drv_own)
        return;
    for (i = 0; i < N_DRVICONS; i++)
        drv_names[i][0] = 0;
    drv_own = TRUE;
}

void drv_icon_remove(WORD drive)
{
    if (drive >= 0 && drive < N_DRVICONS)
        drv_names[drive][0] = 0;
}

/* -- installed applications -------------------------------------------- */

/* Options -> Install application: a program, and the TYPE of document it
 * edits -- an extension -- so that opening such a document runs it with
 * the document's path as its command tail, the TOS desktop's own rule.
 * Kept in DESKTOP.INF as "#G" lines, which is also how they survive the
 * desktop exiting every time it runs a program.
 *
 * Deliberately NOT in G: tests/emu/m17 holds the desktop's G to its
 * model byte for byte, and a desk with nothing installed is exactly the
 * desk it was -- the same globals, the same INF text. */
#define N_APPS    8
#define APP_EXTLEN 4                    /* three and the NUL */
typedef struct {
    char ext[APP_EXTLEN];               /* "" for a free slot */
    char path[LEN_ZPATH];               /* the program's whole path */
} DAPP;
static DAPP desk_apps[N_APPS];

/* A name's extension, upper case as the DOS gives it, into ext; FALSE
 * when it has none. */
static WORD ext_of(FPTR(const char) name, char *ext)
{
    WORD k = 0;

    while (FDEREF(char, name) && FDEREF(char, name) != '.')
        FINC(char, name);
    if (FDEREF(char, name) != '.')
        return FALSE;
    FINC(char, name);
    while (FAT(char, name, k) && k < APP_EXTLEN - 1) {
        ext[k] = FAT(char, name, k);
        k++;
    }
    ext[k] = 0;
    return (WORD)(k != 0);
}

static WORD same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (WORD)(*a == *b);
}

/* The slot a document type is installed in, or -1. */
static WORD app_byext(const char *ext)
{
    WORD i;

    for (i = 0; i < N_APPS; i++)
        if (desk_apps[i].ext[0] && same(desk_apps[i].ext, ext))
            return i;
    return -1;
}

/* What a program is installed for, into ext ("" for nothing). */
void app_typeof(const char *path, char *ext)
{
    WORD i, k;

    ext[0] = 0;
    for (i = 0; i < N_APPS; i++)
        if (desk_apps[i].ext[0] && same(desk_apps[i].path, path)) {
            for (k = 0; k < APP_EXTLEN; k++)
                ext[k] = desk_apps[i].ext[k];
            return;
        }
}

/* Install a program for a document type, or with ext "" take it out.
 * A program has one type and a type one program: installing either
 * again replaces what was there.  FALSE when every slot is taken. */
WORD app_install(const char *path, const char *ext)
{
    WORD i, k, free_slot = -1;

    for (i = 0; i < N_APPS; i++) {              /* the old entries go */
        if (desk_apps[i].ext[0] && (same(desk_apps[i].path, path)
                                    || (ext[0] && same(desk_apps[i].ext, ext))))
            desk_apps[i].ext[0] = 0;
        if (!desk_apps[i].ext[0] && free_slot < 0)
            free_slot = i;
    }
    if (!ext[0])
        return TRUE;
    if (free_slot < 0)
        return FALSE;
    for (k = 0; k < APP_EXTLEN - 1 && ext[k]; k++)
        desk_apps[free_slot].ext[k] = ext[k];
    desk_apps[free_slot].ext[k] = 0;
    for (k = 0; k < LEN_ZPATH - 1 && path[k]; k++)
        desk_apps[free_slot].path[k] = path[k];
    desk_apps[free_slot].path[k] = 0;
    return TRUE;
}

/* A document opened: its type's program run with the document's path
 * as its command tail.  FALSE when no program is installed for it --
 * the caller then asks Show / Print / Cancel as before.  Not static,
 * for do_aopen's reason: inlined, its two paths would sit in do_open's
 * frame under every window the desktop opens. */
WORD do_docapp(WNODE *pw, WORD curr, FPTR(const char) name)
{
    char ext[APP_EXTLEN], doc[LEN_ZPATH], prog[LEN_ZPATH];
    WORD i, k, dir = 0;

    if (!ext_of(name, ext) || (i = app_byext(ext)) < 0)
        return FALSE;
    if (win_pathof(pw, name, doc) < 0)
        return FALSE;
    for (k = 0; desk_apps[i].path[k]; k++) {
        prog[k] = desk_apps[i].path[k];
        if (prog[k] == '\\')
            dir = (WORD)(k + 1);
    }
    prog[k] = 0;
    return run_prog(prog, dir, doc, pw, curr);
}

/* A program of the applications floppy's, `name` in \APPS\, run with
 * `args`: looked for on drive `first` (0 is A:) first, then on every
 * other drive the DOS has -- that floppy may be in any of them.  FALSE
 * when there is none. */
WORD do_apps(const char *name, WORD first, const char *args)
{
    char prog[LEN_ZPATH];
    UWORD map = (UWORD)Dsetdrv(Dgetdrv());
    WORD d, i, k;
    LONG h;

    prog[1] = ':';
    prog[2] = '\\';
    for (k = 0; k < 4; k++)
        prog[3 + k] = "APPS"[k];
    prog[7] = '\\';
    for (k = 0; name[k] && k < 12; k++)
        prog[8 + k] = name[k];
    prog[8 + k] = 0;
    for (i = -1; i < 16; i++) {
        d = i < 0 ? first : i;
        if ((i >= 0 && d == first) || d < 0 || d > 15 || !(map & (1U << d)))
            continue;
        prog[0] = (char)('A' + d);
        h = Fopen(prog, 0);
        if (h >= 0) {
            Fclose((WORD)h);
            return run_prog(prog, 8, args, 0, 0);   /* "A:\APPS\" */
        }
#ifdef __CALYPSI_TARGET_6502__
        /* the 6502's system floppy keeps its programs in the root */
        for (k = 0; name[k] && k < 12; k++)
            prog[3 + k] = name[k];
        prog[3 + k] = 0;
        h = Fopen(prog, 0);
        if (h >= 0) {
            Fclose((WORD)h);
            return run_prog(prog, 3, args, 0, 0);   /* "A:\" */
        }
        for (k = 0; k < 4; k++)                     /* \APPS\ for the next */
            prog[3 + k] = "APPS"[k];
        prog[7] = '\\';
        for (k = 0; name[k] && k < 12; k++)
            prog[8 + k] = name[k];
        prog[8 + k] = 0;
#endif
    }
    return FALSE;
}

/* EDIT.PRG on a document, from the viewer (deskcmd.c cmd_edit), looked
 * for first on the document's own drive. */
/* ...and the third (the 6502's banks, as above). */
BANK_TEXT("pb8")

WORD do_edit(const char *doc)
{
#ifdef __CALYPSI_TARGET_6502__
    return do_apps("EDIT.G6A", (WORD)(doc[0] - 'A'), doc);
#else
    return do_apps("EDIT.PRG", (WORD)(doc[0] - 'A'), doc);
#endif
}

/* Is this listing entry a program -- the extension says so? */
WORD win_isprog(FPTR(const FNODE) pf)
{
    return (WORD)(!(FGET(FNODE, pf, f_attr) & FA_SUBDIR) && win_which(pf) == IB_APPL);
}

/* A file dropped on a program's icon: that program run with the file's
 * path, whatever its type.  `src` is the window the file came from and
 * its first selected item is the file; `pd`/`dobj` the program.  FALSE
 * when dobj is not a program -- the drop is then a copy, as before. */
WORD do_dropopen(WNODE *src, WNODE *pd, WORD dobj)
{
    FPTR(FNODE) pf = win_fnode(pd, dobj);
    FPTR(FNODE) ps;
    char doc[LEN_ZPATH], prog[LEN_ZPATH];
    WORD i, dir;

    if (!pf || (FGET(FNODE, pf, f_attr) & FA_SUBDIR) || win_which(pf) != IB_APPL)
        return FALSE;
    ps = src->w_path.p_flist;
    for (i = 0; i < src->w_path.p_count; i++, FINC(FNODE, ps))
        if (FGET(FNODE, ps, f_flags) & F_SELECTED)
            break;
    if (i >= src->w_path.p_count || (FGET(FNODE, ps, f_attr) & FA_SUBDIR))
        return FALSE;
    if (win_pathof(src, FARR(FNODE, ps, f_name), doc) < 0
        || (dir = win_pathof(pd, FARR(FNODE, pf, f_name), prog)) < 0)
        return FALSE;
    return run_prog(prog, dir, doc, pd, dobj);
}


/* A DOCUMENT in a window: the GEM Desktop's Show / Print / Cancel.
 *
 * Until now this was the one thing the desktop knew about and did
 * nothing with -- win_which has answered IB_DOCU since it was written,
 * and do_open then returned FALSE, so a double-click on a text file was
 * indistinguishable from a double-click on nothing.  Knowing and staying
 * silent is worse than not knowing.
 *
 * Neither half inspects the file.  Show renders any byte safely
 * (deskcmd.c cmd_line) and Print sends it as it lies, which is what
 * makes the dialog honest for a document of any kind rather than only a
 * text one -- and is what the ST's does.
 *
 * Its own frame, like do_aopen's above and for the same reason: the path
 * would otherwise sit in do_open's frame under every window the desktop
 * opens. */
void do_docu(WNODE *pw, FPTR(const char) name)
{
    char path[LEN_ZPATH];
    const char *spec = pw->w_path.p_spec;
    WORD n = 0, k = 0, i;

    n = spec_dirlen(spec);                      /* "A:\SUB\", less the mask */
    while (FAT(char, name, k))
        k++;
    if (n + k >= LEN_ZPATH)
        return;
    for (i = 0; i < n; i++)
        path[i] = spec[i];
    for (k = 0; FAT(char, name, k); k++)
        path[i++] = FAT(char, name, k);
    path[i] = 0;

    switch (fun_alert(3, STDOCUMT)) {           /* Cancel is the default */
    case 1:
        if (!cmd_file(path, path + n))          /* the name, as it is in path */
            fun_alert(1, STCMDMEM);             /* no far memory, or no read */
        break;
    case 2:
        if (!cmd_print(path))
            fun_alert(1, STPRNERR);
        break;
    default:
        break;                                  /* Cancel */
    }
}

/* Open item obj of window wh (DESKWH: the desk): a drive icon in a new
 * window, a folder in its own, a program through the shell.  TRUE only
 * when a program ran, as the donor's do_open answers: the desktop is
 * done then. */
WORD do_open(WORD wh, WORD obj)
{
    WNODE *pw;
    FPTR(FNODE) pf;

    if (wh == DESKWH) {
        if (icon_letter(obj))
            do_dopen(obj);
        else if (icon_cart(obj))
            return do_cart();
        return FALSE;                           /* else the trash */
    }
    pw = win_find(wh);
    if (!pw)
        return FALSE;
    pf = win_fnode(pw, obj);
    if (!pf)
        return FALSE;
    if (FGET(FNODE, pf, f_attr) & FA_SUBDIR) {
        do_fopen(pw, obj, FARR(FNODE, pf, f_name));
        return FALSE;
    }
    if (win_which(pf) == IB_APPL) {
        char args[LEN_ZCMD];
        args[0] = 0;
        if (win_extof(pf) == WIN_TTP)           /* Takes Parameters */
            (void)fun_askline(args);
        return do_aopen(pw, obj, FARR(FNODE, pf, f_name), args);
    }
    if (do_docapp(pw, obj, FARR(FNODE, pf, f_name)))         /* a type somebody installed */
        return TRUE;
    do_docu(pw, FARR(FNODE, pf, f_name));
    return FALSE;                               /* a document: never a run */
}

/* Close the window, or -- close_window FALSE -- the folder it shows,
 * which lists the folder above it, or closes the window at the root. */
void win_close(WNODE *pw, WORD close_window)
{
    char path[LEN_ZPATH];
    const char *spec = pw->w_path.p_spec;
    GRECT t;
    WORD n = 0, last = 0, i;

    if (!close_window) {
        while (spec[n]) {                       /* the '\' before the "*.*" */
            if (spec[n] == '\\')
                last = n;
            n++;
        }
        for (i = last; i > 0 && spec[i - 1] != '\\'; i--)
            ;
        if (i > 0) {                            /* "A:\SUB\*.*" -> "A:\*.*",
                                                 * the mask kept */
            const char *mask = spec + spec_dirlen(spec);

            for (n = 0; n < i; n++)
                path[n] = spec[n];
            while (*mask && n < LEN_ZPATH - 1)
                path[n++] = *mask++;
            path[n] = 0;
            wind_get_grect(pw->w_id, WF_WORKXYWH, &t);
            do_diropen(pw, FALSE, 0, path, &t, TRUE);
            return;
        }
    }
    wind_close(pw->w_id);
    win_free(pw);
}

/* -- the windows between programs -------------------------------------- */

/* The desktop's DESKTOP.INF lives in the AES's shell buffer, after
 * CPDATA_LEN bytes: "#R 02" and a "#W" line per window slot -- the
 * view, the place in character cells, and the path, "@" ending it
 * (the donor's deskapp.c; the lines for the icons and the preferences
 * are later milestones).  app_save writes it from the slots when the
 * desktop exits to run a program, app_start reads it back into them
 * when the shell loads the desktop again, and cnx_put/cnx_get carry
 * the windows themselves to and from the slots (the donor's
 * deskmain.c).  The slots also give a new window its place. */

/* -- the background, and which screen it belongs to --------------------- */

/* Sixteen colours or two: what appl_init reported, which is the one
 * place the desktop learns the depth (src/sys/abi.c fills global[10]). */
WORD desk_screen(void)
{
    return (global[10] > 1) ? SCR_COLOUR : SCR_MONO;
}

/* The remembered pair onto the desk and every window's box.  The high
 * bytes are left as the resource built them -- they are the border and
 * text colours, which the chooser does not offer. */
void desk_patcol_apply(void)
{
    UWORD *pc = G.g_patcol[desk_screen()];
    WORD i;

    G.g_screen[DROOT].ob_spec.index =
        (G.g_screen[DROOT].ob_spec.index & ~PATCOL_MASK) | (LONG)pc[0];
    for (i = 1; i <= NUM_WNODES; i++)
        G.g_screen[DROOT + i].ob_spec.index =
            (G.g_screen[DROOT + i].ob_spec.index & ~PATCOL_MASK) | (LONG)pc[1];
}

void desk_patcol(UWORD deskpc, UWORD winpc)
{
    UWORD *pc = G.g_patcol[desk_screen()];

    pc[0] = deskpc;
    pc[1] = winpc;
    desk_patcol_apply();
}

static WORD hex_dig(char c)
{
    if (c >= 'A')
        c = (char)(c + 9);
    return (WORD)(c & 0x0F);
}

/* The donor's scan_2: past the spaces, two hex digits (0xFF is -1) or
 * nothing at a CR. */
static WORD scan_2(FPTR(const char) *pp)
{
    FPTR(const char) p = *pp;
    WORD v = 0;

    while (FDEREF(char, p) == ' ')
        FINC(char, p);
    if (FDEREF(char, p) != '\r') {
        v = (WORD)(hex_dig(FNEXT(char, p)) << 4);
        v |= hex_dig(FNEXT(char, p));
        if (v == 0xFF)
            v = -1;
    }
    *pp = p;
    return v;
}

static FPTR(char) put_hex2(FPTR(char) d, WORD v)
{
    static const char hex[] = "0123456789ABCDEF";

    FPUTN(char, d, ' ');
    FPUTN(char, d, hex[(v >> 4) & 0x0F]);
    FPUTN(char, d, hex[v & 0x0F]);
    return d;
}

static FPTR(char) put_far(FPTR(char) d, FPTR(const char) s)
{
    while (FDEREF(char, s))
        FPUTN(char, d, FNEXT(char, s));
    return d;
}
/* a near string or a far one alike (gem.h, FAR_ARG) */
#define put_far(d, s)   (put_far)((d), FAR_ARG(s))

/* WHERE THE LAYOUT LIVES (phase 90).  The donor keeps DESKTOP.INF in
 * the root of the boot drive (deskapp.c read_inf_file), and so did this
 * desktop until phase 90.  Now it is beside GEM4XE.CFG -- in \GEM\ on
 * the product media -- unless GEM4XE.CFG says otherwise:
 *
 *     DESKINF=D1:\GEM\DESKTOP.INF     ; or A:\..., \DIR\NAME, or NAME
 *
 * BY A NAME WITH NO PATH.  The system looks for GEM4XE.CFG as "D:GEM4XE.CFG",
 * the DOS's current directory (src/sys/config.h); and GEMDOS hands a name
 * with no path to the DOS as it is until a program sets a directory
 * (src/sys/gemdos.c gd_cioname) -- so "GEM4XE.CFG" and "DESKTOP.INF" are
 * the files beside the one the system read at boot.  The desktop sets a
 * directory only in run_prog, on its way out to a program; when that
 * fails, nothing was set.  GEM4XE.CFG is the system's file, read here for
 * the one key the system skips, and only when the layout file is read or
 * written: the first desktop after a boot, Save desktop, Read .INF file.
 *
 * A layout an older gem4xe saved in the root of the boot drive is still
 * read, once, when there is none beside GEM4XE.CFG and it names none; the
 * next Save desktop puts it in the new place. */
#define CFG_NAME    "GEM4XE.CFG"
#define CFG_KEY     "DESKINF"
#define CFG_CHUNK   128
static char cfg_buf[CFG_CHUNK];
static char cfg_line[LEN_ZPATH + 16];

static WORD up_char(WORD c)
{
    if (c >= 'a' && c <= 'z')
        c -= 32;
    return c;
}

/* `line`, a GEM4XE.CFG line: the path after DESKINF= into `name`, TRUE;
 * FALSE for any other line.  Spaces either side of the '=', the value to
 * the next space, ';' or '#'.  Every character a WORD (B21, tools/ccbug). */
static WORD cfg_deskinf(const char *line, char *name)
{
    WORD i = 0, j, k, c;

    while (line[i] == ' ' || line[i] == '\t')
        i++;
    for (k = 0; CFG_KEY[k]; k++, i++)
        if (up_char((WORD)(uint8_t)line[i]) != (WORD)(uint8_t)CFG_KEY[k])
            return FALSE;
    while (line[i] == ' ' || line[i] == '\t')
        i++;
    if (line[i] != '=')
        return FALSE;
    i++;
    while (line[i] == ' ' || line[i] == '\t')
        i++;
    j = 0;
    /* D1: to D9: are the desktop's names for A: to I: (phase 73) */
    if (up_char((WORD)(uint8_t)line[i]) == 'D' && line[i + 1] >= '1'
        && line[i + 1] <= '9' && line[i + 2] == ':') {
        name[j++] = (char)('A' + line[i + 1] - '1');
        i += 2;
    }
    for (; j < LEN_ZPATH - 1; i++) {
        c = (WORD)(uint8_t)line[i];
        if (!c || c == ' ' || c == '\t' || c == ';' || c == '#')
            break;
        name[j++] = (char)up_char(c);
    }
    name[j] = 0;
    return (WORD)(j > 0);
}

/* The layout's file: GEM4XE.CFG's DESKINF, or DESKTOP.INF beside it.
 * TRUE when GEM4XE.CFG named it. */
static WORD inf_name(char *name)
{
    LONG fd, got;
    WORD i, n = 0, found = FALSE;

    fd = Fopen(CFG_NAME, 0);
    if (fd >= 0) {
        while (!found && (got = Fread((WORD)fd, (LONG)CFG_CHUNK, cfg_buf)) > 0)
            for (i = 0; i < (WORD)got && !found; i++) {
                WORD c = (WORD)(uint8_t)cfg_buf[i];
                if (c == '\r' || c == '\n' || c == 0x9B) {
                    cfg_line[n] = 0;
                    found = cfg_deskinf(cfg_line, name);
                    n = 0;
                } else if (n < (WORD)sizeof cfg_line - 1) {
                    cfg_line[n++] = (char)c;
                }
            }
        if (!found && n) {                      /* a last line with no end */
            cfg_line[n] = 0;
            found = cfg_deskinf(cfg_line, name);
        }
        Fclose((WORD)fd);
    }
    if (!found)
        put_str(name, INF_NAME);
    return found;
}

/* The INF text from the slots; its length with the NUL. */
static WORD inf_write(void)
{
    FPTR(char) p = G.g_shelbuf + CPDATA_LEN;
    FPTR(WSAVE) pws = FARR(CSAVE, G.g_cnxsave, cs_wnode);
    WORD i;

    p = put_far(p, "#R");
    p = put_hex2(p, INF_REV_LEVEL);
    p = put_far(p, "\r\n");
    /* the environment, in the donor's first byte: bit 7 is the text
     * view, bits 6-5 the sort (deskapp.c INF_E1_VIEWTEXT).  The second
     * byte was the donor's date and clock formats, which are the
     * resource's here (deskrsc.py STFLINE); it carries what the desktop
     * does NOT ask since phase 65, zero when it asks everything. */
    p = put_far(p, "#E");
    p = put_hex2(p, (WORD)((G.g_iview == V_TEXT ? INF_E1_VIEWTEXT : 0)
                           | ((G.g_isort == S_NSRT ? 0 : G.g_isort) << 5)));
    p = put_hex2(p, (WORD)(~desk_confirm & CNF_ALL));   /* what is NOT asked */
    p = put_hex2(p, 0);
    p = put_hex2(p, 0);
    p = put_hex2(p, (WORD)((G.g_isort == S_NSRT ? INF_E5_NOSORT : 0)
                           | (G.g_ifit ? 0 : INF_E5_NOSIZE)));
    p = put_far(p, "\r\n");
    /* The backgrounds, the donor's "#Q" line (EmuTOS deskapp.c) with
     * gem4xe's pairs rather than its three: a desk byte and a window
     * byte per screen, the colour one first.  Written for BOTH screens
     * and not only the one that is up, so that a machine booted on the
     * ANTIC fallback and saved does not throw away what was chosen in
     * sixteen colours. */
    p = put_far(p, "#Q");
    for (i = 0; i < N_SCREENS; i++) {
        p = put_hex2(p, G.g_patcol[i][0]);
        p = put_hex2(p, G.g_patcol[i][1]);
    }
    p = put_far(p, "\r\n");
    /* The installed applications, one "#G" a program: the type, then
     * the path, each ended by "@" as the donor ends its strings.  None
     * installed, no lines -- the text is what it was before there were
     * any (tests/emu/m19 reads the file back). */
    for (i = 0; i < N_APPS; i++)
        if (desk_apps[i].ext[0]) {
            p = put_far(p, "#G ");
            p = put_far(p, desk_apps[i].ext);
            p = put_far(p, "@ ");
            p = put_far(p, desk_apps[i].path);
            p = put_far(p, "@\r\n");
        }
    /* The desk's own drive icons, when somebody has chosen them: one
     * "#M" a drive, EmuTOS's columns -- place (unused here, the desk
     * lays them out), the icon, FF, the drive's letter, the label. */
    if (drv_own)
        for (i = 0; i < N_DRVICONS; i++)
            if (drv_names[i][0]) {
                char c[2];
                p = put_far(p, i > 1 ? "#M 00 00 00 FF " : "#M 00 00 01 FF ");
                c[0] = (char)('A' + i);
                c[1] = 0;
                p = put_far(p, c);
                p = put_far(p, " ");
                p = put_far(p, drv_names[i]);
                p = put_far(p, "@ @\r\n");
            }
    for (i = 0; i < NUM_WNODES; i++, FINC(WSAVE, pws)) {
        p = put_far(p, "#W");
        p = put_hex2(p, FGET(WSAVE, pws, hsl_save));
        p = put_hex2(p, FGET(WSAVE, pws, vsl_save));
        p = put_hex2(p, (WORD)(FGET(WSAVE, pws, x_save) / G.g_wchar));
        p = put_hex2(p, (WORD)(FGET(WSAVE, pws, y_save) / G.g_hchar));
        p = put_hex2(p, (WORD)(FGET(WSAVE, pws, w_save) / G.g_wchar));
        p = put_hex2(p, (WORD)(FGET(WSAVE, pws, h_save) / G.g_hchar));
        p = put_hex2(p, 0);
        FPUTN(char, p, ' ');
        p = put_far(p, FARR(WSAVE, pws, pth_save));
        p = put_far(p, "@\r\n");
    }
    FPUT(char, p, 0, 0);
    return (WORD)((uint32_t)p - (uint32_t)G.g_shelbuf + 1);
}

/* The text after CPDATA_LEN, and how long it is without the NUL. */
static WORD inf_len(WORD len)
{
    return (WORD)(len - CPDATA_LEN - 1);
}

/* The file into the shell buffer, FALSE when there is none to read or
 * what is there is not INF text. */
static WORD inf_load(void)
{
    char name[LEN_ZPATH];
    FPTR(char) buf = G.g_shelbuf + CPDATA_LEN;
    LONG fd, got;

    if (!inf_name(name)) {
        fd = Fopen(name, 0);
        if (fd < 0) {                           /* an older gem4xe's, in the
                                                 * boot drive's root: read
                                                 * once, saved beside
                                                 * GEM4XE.CFG next time */
            name[0] = (char)('A' + Dgetdrv());
            name[1] = ':';
            name[2] = '\\';
            put_str(name + 3, INF_NAME);
            fd = Fopen(name, 0);
        }
    } else {
        fd = Fopen(name, 0);
    }
    if (fd < 0)
        return FALSE;
    got = Fread((WORD)fd, (LONG)(SIZE_SHELBUF - CPDATA_LEN - 1), buf);
    Fclose((WORD)fd);
    if (got < 0)
        got = 0;
    FPUT(char, buf, got, 0);
    return (WORD)(FAT(char, buf, 0) == '#');
}

/* ...and the buffer out to it.  `len` is inf_write's, so the NUL and
 * the copy/paste bytes in front of the text are not written: what goes
 * on the disk is the text a person could read. */
static WORD inf_store(WORD len)
{
    char name[LEN_ZPATH];
    LONG fd, put, n = (LONG)inf_len(len);

    inf_name(name);
    fd = Fcreate(name, 0);
    if (fd < 0)
        return FALSE;
    put = Fwrite((WORD)fd, n, G.g_shelbuf + CPDATA_LEN);
    Fclose((WORD)fd);
    return (WORD)(put == n);
}

/* No INF text yet: the donor's desk_inf_data1 windows, each lower
 * than the one before, as text for app_start to read like any other. */
static void build_inf(void)
{
    FPTR(WSAVE) pws = FARR(CSAVE, G.g_cnxsave, cs_wnode);
    WORD i;

    for (i = 0; i < NUM_WNODES; i++, FINC(WSAVE, pws)) {
        FSET(WSAVE, pws, x_save, (WORD)(WIN_XCELL * G.g_wchar));
        FSET(WSAVE, pws, y_save, (WORD)(win_ycell[i] * G.g_hchar));
        FSET(WSAVE, pws, w_save, (WORD)(WIN_WCELL * G.g_wchar));
        FSET(WSAVE, pws, h_save, (WORD)(WIN_HCELL * G.g_hchar));
        FSET(WSAVE, pws, hsl_save, 0);
        FSET(WSAVE, pws, vsl_save, 0);
        FPUT(char, FARR(WSAVE, pws, pth_save), 0, 0);
    }
    inf_write();
}

/* The slots from the "#W" lines of INF text. */
static void inf_parse(FPTR(const char) pcurr)
{
    FPTR(WSAVE) pws;
    WORD wincnt = 0, rev, i;

    drv_own = FALSE;                    /* the map, unless "#M" says */

    while (FDEREF(char, pcurr)) {
        if (FNEXT(char, pcurr) != '#')
            continue;
        switch (FDEREF(char, pcurr)) {
        case 'R':
            FINC(char, pcurr);
            rev = scan_2(&pcurr);
            (void)rev;
            break;
        case 'E': {
            WORD e1, e5;

            FINC(char, pcurr);
            e1 = scan_2(&pcurr);
            desk_setasks((WORD)(~scan_2(&pcurr) & CNF_ALL));    /* what is not
                                                 * asked (desk_asks); the rest
                                                 * are the donor's date and clock */
            scan_2(&pcurr);                     /* formats, and its video     */
            scan_2(&pcurr);                     /* words: the resource's here */
            e5 = scan_2(&pcurr);
            desk_view((WORD)((e1 & INF_E1_VIEWTEXT) ? V_TEXT : V_ICON));
            desk_sort((WORD)((e5 & INF_E5_NOSORT) ? S_NSRT
                             : (UWORD)(e1 & INF_E1_SORTMASK) >> 5));  /* B12 */
            desk_fit(!(e5 & INF_E5_NOSIZE));
            break;
        }
        case 'Q':                       /* the backgrounds: see inf_write */
            FINC(char, pcurr);
            for (i = 0; i < N_SCREENS; i++) {
                G.g_patcol[i][0] = (UWORD)scan_2(&pcurr);
                G.g_patcol[i][1] = (UWORD)scan_2(&pcurr);
            }
            desk_patcol_apply();
            break;
        case 'M': {                     /* a drive icon (EmuTOS's form) */
            WORD k, drive;
            char label[LABEL_LEN];

            FINC(char, pcurr);
            for (k = 0; k < 4; k++)             /* x, y, the icon, FF */
                (void)scan_2(&pcurr);
            while (FDEREF(char, pcurr) == ' ')
                FINC(char, pcurr);
            drive = (WORD)((FDEREF(char, pcurr) & 0x5F) - 'A');
            if (FDEREF(char, pcurr))
                FINC(char, pcurr);
            while (FDEREF(char, pcurr) == ' ')
                FINC(char, pcurr);
            for (i = 0; FDEREF(char, pcurr) && FDEREF(char, pcurr) != '@' && i < LABEL_LEN - 1; i++)
                label[i] = FNEXT(char, pcurr);
            label[i] = 0;
            if (drive >= 0 && drive < N_DRVICONS) {
                drv_icon_own();
                drv_icon_seed(drive, label[0] ? label : " ");
            }
            break;
        }
        case 'G': {                     /* an installed application */
            char ext[APP_EXTLEN], path[LEN_ZPATH];

            FINC(char, pcurr);
            while (FDEREF(char, pcurr) == ' ')
                FINC(char, pcurr);
            for (i = 0; FDEREF(char, pcurr) && FDEREF(char, pcurr) != '@' && i < APP_EXTLEN - 1; i++)
                ext[i] = FNEXT(char, pcurr);
            ext[i] = 0;
            while (FDEREF(char, pcurr) && FDEREF(char, pcurr) != '@')
                FINC(char, pcurr);
            if (FDEREF(char, pcurr))
                FINC(char, pcurr);
            while (FDEREF(char, pcurr) == ' ')
                FINC(char, pcurr);
            for (i = 0; FDEREF(char, pcurr) && FDEREF(char, pcurr) != '@' && i < LEN_ZPATH - 1; i++)
                path[i] = FNEXT(char, pcurr);
            path[i] = 0;
            if (ext[0] && path[0])
                (void)app_install(path, ext);
            break;
        }
        case 'W':
            FINC(char, pcurr);
            if (wincnt < NUM_WNODES) {
                pws = FIDX(WSAVE, FARR(CSAVE, G.g_cnxsave, cs_wnode), wincnt);
                FSET(WSAVE, pws, hsl_save, scan_2(&pcurr));
                FSET(WSAVE, pws, vsl_save, scan_2(&pcurr));
                FSET(WSAVE, pws, x_save, (WORD)(scan_2(&pcurr) * G.g_wchar));
                FSET(WSAVE, pws, y_save, (WORD)(scan_2(&pcurr) * G.g_hchar));
                FSET(WSAVE, pws, w_save, (WORD)(scan_2(&pcurr) * G.g_wchar));
                FSET(WSAVE, pws, h_save, (WORD)(scan_2(&pcurr) * G.g_hchar));
                pcurr += 4;                     /* " 00 ", then the path */
                for (i = 0; FDEREF(char, pcurr) != '@' && i < LEN_ZPATH - 1; i++)
                    FPUT(char, FARR(WSAVE, pws, pth_save), i, FNEXT(char, pcurr));
                FPUT(char, FARR(WSAVE, pws, pth_save), i, 0);
                wincnt++;
            }
            break;
        default:
            break;
        }
    }
}

/* Where the desktop's layout comes from at start-up, in the order the
 * donor looks: what the shell buffer holds -- which is how a desktop
 * that has just run a program gets its windows back -- then the file,
 * which is how it gets them back after the machine has been off, and
 * then the built-in default. */
void app_start(void)
{
    WORD i;

    /* The defaults FIRST, for both screens, so that an INF written
     * before there was a "#Q" line -- or none at all -- leaves the desk
     * the green it has always been rather than pattern 0 in colour 0.
     * A "#Q" in the text overwrites them a moment later; without this
     * the next Save desktop would write the zeros out as if they were
     * somebody's choice. */
    for (i = 0; i < N_SCREENS; i++) {
        G.g_patcol[i][0] = (UWORD)(DESK_SPEC & PATCOL_MASK);
        G.g_patcol[i][1] = (UWORD)(WINDOW_SPEC & PATCOL_MASK);
    }
    shel_get(G.g_shelbuf, SIZE_SHELBUF);
    if (FAT(char, G.g_shelbuf, CPDATA_LEN) != '#' && !inf_load())
        build_inf();
    inf_parse(G.g_shelbuf + CPDATA_LEN);
}

/* Options -> Save desktop: the windows as they are now, into the slots,
 * into the text, onto the disk. */
WORD inf_save(void)
{
    cnx_put();
    return inf_store(inf_write());
}

/* Options -> Read .INF file: the file back, and the windows with it --
 * what is open is closed first, so that what comes up is what was
 * saved and not what was saved on top of what is there. */
WORD inf_read(void)
{
    WORD i;

    if (!inf_load())
        return FALSE;
    inf_parse(G.g_shelbuf + CPDATA_LEN);
    for (i = 0; i < NUM_WNODES; i++)
        if (G.g_wlist[i].w_id > 0)
            win_close(&G.g_wlist[i], TRUE);
    cnx_get();
    return TRUE;
}

/* The slots into the shell buffer, for the next desktop. */
void app_save(void)
{
    WORD len = inf_write();

    shel_put(G.g_shelbuf, len);
}

/* The open windows into the slots, bottom-most first (ROOT's children
 * are in stacking order), the rest cleared: the order cnx_get opens
 * them in puts them back as they were. */
void cnx_put(void)
{
    FPTR(WSAVE) pws = FARR(CSAVE, G.g_cnxsave, cs_wnode);
    WORD wob, n = 0, i;
    GRECT r;

    for (wob = G.g_screen[ROOT].ob_head; wob > ROOT; wob = G.g_screen[wob].ob_next) {
        WNODE *pw;
        if (wob == DROOT)
            continue;
        pw = &G.g_wlist[wob - (DROOT + 1)];
        if (pw->w_id <= 0)
            continue;
        wind_get_grect(pw->w_id, WF_CURRXYWH, &r);
        do_xyfix(&r.g_x, &r.g_y);
        FSET(WSAVE, pws, x_save, r.g_x);
        FSET(WSAVE, pws, y_save, r.g_y);
        FSET(WSAVE, pws, w_save, r.g_w);
        FSET(WSAVE, pws, h_save, r.g_h);
        FSET(WSAVE, pws, hsl_save, 0);
        FSET(WSAVE, pws, vsl_save, pw->w_cvrow);
        for (i = 0; pw->w_path.p_spec[i]; i++)
            FPUT(char, FARR(WSAVE, pws, pth_save), i, pw->w_path.p_spec[i]);
        FPUT(char, FARR(WSAVE, pws, pth_save), i, 0);
        FINC(WSAVE, pws);
        n++;
    }
    for (; n < NUM_WNODES; n++, FINC(WSAVE, pws))
        FPUT(char, FARR(WSAVE, pws, pth_save), 0, 0);
}

/* The windows back from the slots, each in its place -- on the desk,
 * at least -- and its view, growing from its drive's icon. */
void cnx_get(void)
{
    FPTR(WSAVE) pws = FARR(CSAVE, G.g_cnxsave, cs_wnode);
    WNODE *pw;
    WORD nw, obid, i;
    char path[LEN_ZPATH];
    GRECT r;

    for (nw = 0; nw < NUM_WNODES; nw++, FINC(WSAVE, pws)) {
        if (FGET(WSAVE, pws, x_save) >= G.g_desk.g_w)
            FSET(WSAVE, pws, x_save, (WORD)(G.g_desk.g_w / 2));
        if (FGET(WSAVE, pws, y_save) >= G.g_desk.g_h)
            FSET(WSAVE, pws, y_save, (WORD)(G.g_desk.g_h / 2));
        if (FGET(WSAVE, pws, w_save) <= 0 || FGET(WSAVE, pws, w_save) > G.g_desk.g_w)
            FSET(WSAVE, pws, w_save, G.g_desk.g_w);
        if (FGET(WSAVE, pws, h_save) <= 0 || FGET(WSAVE, pws, h_save) > G.g_desk.g_h)
            FSET(WSAVE, pws, h_save, G.g_desk.g_h);
        if (!FAT(char, FARR(WSAVE, pws, pth_save), 0))
            continue;
        obid = obj_get_obid(FAT(char, FARR(WSAVE, pws, pth_save), 0));
        pw = win_alloc();
        if (!pw)
            continue;
        pw->w_cvrow = FGET(WSAVE, pws, vsl_save);
        r.g_x = FGET(WSAVE, pws, x_save);
        r.g_y = FGET(WSAVE, pws, y_save);
        do_xyfix(&r.g_x, &r.g_y);
        FSET(WSAVE, pws, x_save, r.g_x);
        FSET(WSAVE, pws, y_save, r.g_y);
        r.g_w = FGET(WSAVE, pws, w_save);
        r.g_h = FGET(WSAVE, pws, h_save);
        for (i = 0; FAT(char, FARR(WSAVE, pws, pth_save), i); i++)
            path[i] = FAT(char, FARR(WSAVE, pws, pth_save), i);
        path[i] = 0;
        if (!do_diropen(pw, TRUE, obid, path, &r, TRUE))
            win_free(pw);
    }
}

/* -- the window manager's messages ------------------------------------- */

void hndl_wmsg(const WORD *msg)
{
    WORD wh = msg[3];
    WNODE *pw = win_find(wh);
    GRECT t;

    switch (msg[0]) {
    case WM_REDRAW:
        t.g_x = msg[4];
        t.g_y = msg[5];
        t.g_w = msg[6];
        t.g_h = msg[7];
        do_wredraw(wh, &t);
        break;
    case WM_TOPPED:
        wind_set(wh, WF_TOP, 0, 0, 0, 0);
        /* falls through */
    case WM_NEWTOP:
        if (pw)
            win_top(pw);
        break;
    case WM_CLOSED:                             /* the closer is File -> Close:
                                                 * out of the folder, and the
                                                 * window at the root closes */
        if (pw)
            win_close(pw, FALSE);
        break;
    case WM_FULLED:
        do_wfull(wh);
        desk_verify(wh);
        break;
    case WM_ARROWED:
        if (pw)
            win_arrow(pw, msg[4]);
        break;
    case WM_VSLID:
        if (pw)
            win_slide(pw, msg[4]);
        break;
    case WM_HSLID:
        if (pw)
            win_hslide(pw, msg[4]);
        break;
    case WM_SIZED:
    case WM_MOVED:
        if (!pw)
            break;
        t.g_x = msg[4];
        t.g_y = msg[5];
        t.g_w = msg[6];
        t.g_h = msg[7];
        do_xyfix(&t.g_x, &t.g_y);
        wind_set_grect(wh, WF_CURRXYWH, &t);
        if (msg[0] == WM_SIZED) {
            WORD cols = pw->w_pncol;
            desk_verify(wh);
            if (pw->w_pncol != cols) {          /* the items moved: the AES
                                                 * redraws only what it uncovered */
                wind_get_grect(wh, WF_WORKXYWH, &t);
                do_wredraw(wh, &t);
            }
        } else {                                /* the items keep their places
                                                 * in the box: move the box */
            wind_get_grect(wh, WF_WORKXYWH, &t);
            obj_wfree(pw->w_root, t.g_x, t.g_y, t.g_w, t.g_h);
            desk_verify(wh);
        }
        break;
    default:
        break;
    }
}
