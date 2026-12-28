/* EDIT's commands: the file, the selection and its clipboard, find and
 * replace, go to line (docs/edit.md).  The window, the keys and the menu
 * are src/apps/edit.c; on the 6502 the two are in banks of their own.
 *
 * THE CLIPBOARD IS EDIT'S OWN: a second EDBUF in a block from Malloc,
 * just big enough for what was copied, which remembers the kind of line
 * end it came with -- so lines copied from an ST file and pasted into an
 * Atari one end as the Atari one's do (ed_paste). */
#include "gem.h"
#include "edbuf.h"
#include "edit.h"
#include "editrsc.h"

static EDUNDO undo;                 /* the text's journal: edundo.c */
EDBUF clip;                         /* cap 0: nothing copied yet */
static uint8_t want[FIND_W + 1];    /* what Find looks for ... */
static uint8_t with[FIND_W + 1];    /* ... and what replaces it */
static uint16_t nwant, nwith;
static WORD anycase = TRUE;

static WORD op_row;                 /* op_begin's */
static uint16_t op_lines;

/* -- the file ----------------------------------------------------------------- */

static void reset_view(void)
{
    cur = goal = curline = top = topline = left = 0;
    mark = ED_NONE;
    marking = FALSE;
    typing = FALSE;
}

/* The journal of the text just loaded.  Its block is taken once, as long
 * as the text's so that any cut can be undone, or shorter where memory
 * is; with none at all, EDIT works and has no undo. */
static void undo_start(void)
{
    LONG m;
    uint16_t n = ED_CAP;

    while (!undo.cap && n >= 2048) {
        m = Malloc((LONG)(uint32_t)n);
        if (m > 0) {
            undo.b = (ed_ptr)(uint32_t)m;
            undo.cap = n;
        }
        n >>= 1;
    }
    if (undo.cap)
        ed_undo_init(&ed, &undo, undo.b, undo.cap);
}

/* Read `p` into the buffer; FALSE (and an alert) if it is not taken.  A
 * name that is not there is a new, empty file. */
WORD load(const char *p)
{
    LONG h, n;

    scpy(path, FP_NEAR(const char, p), PATHLEN);
    ed_init(&ed, ed.b, ED_CAP);
    reset_view();
    h = Fopen(path, 0);
    if (h == EFILNF) {
        ed_loaded(&ed, 0);
        undo_start();
        return TRUE;
    }
    if (h < 0) {
        alert(ST_NOOPEN, 0);
        path[0] = 0;
        return FALSE;
    }
    graf_mouse(BUSYBEE, 0);
    n = Fread((WORD)h, ED_MAX + 1, ed.b);
    Fclose((WORD)h);
    graf_mouse(ARROW, 0);
    if (n > ED_MAX) {
        alert(ST_TOOBIG, (uint32_t)(ED_MAX / 1024));
        path[0] = 0;
        ed_loaded(&ed, 0);
        return FALSE;
    }
    if (n < 0) {
        alert(ST_NOOPEN, 0);
        path[0] = 0;
        ed_loaded(&ed, 0);
        return FALSE;
    }
    ed_loaded(&ed, (uint16_t)n);
    undo_start();
    return TRUE;
}

/* The text written to `name`; FALSE if any of it was not. */
static WORD write_to(const char *name)
{
    uint16_t n1, n2;
    ed_ptr p2;
    LONG h, a, b = 0;

    h = Fcreate(name, 0);
    if (h < 0)
        return FALSE;
    ed_span(&ed, &n1, &p2, &n2);
    a = n1 ? Fwrite((WORD)h, (LONG)n1, ed.b) : 0;
    if (a == (LONG)n1 && n2)
        b = Fwrite((WORD)h, (LONG)n2, p2);
    Fclose((WORD)h);
    return (WORD)(a == (LONG)n1 && b == (LONG)n2);
}

/* Save: written beside the file as EDIT.TMP, and only then put in its
 * place, so a full disk leaves the file as it was.  A DOS that cannot
 * rename (SpartaDOS X 4.49e, docs/edit.md) has the text written over the
 * file instead -- the copy in EDIT.TMP is already safe -- and the copy is
 * kept only if that fails too. */
static WORD save(void)
{
    char temp[PATHLEN];
    uint16_t k;
    FPTR(const char) t = str(ST_TEMP);
    char c;

    dir_of(path, temp);
    for (k = 0; temp[k]; k++)
        ;
    while ((c = FNEXT(char, t)) != 0 && k < PATHLEN - 1)
        temp[k++] = c;
    temp[k] = 0;
    graf_mouse(BUSYBEE, 0);
    if (!write_to(temp)) {
        Fdelete(temp);
        graf_mouse(ARROW, 0);
        alert(ST_NOSAVE, 0);
        return FALSE;
    }
    Fdelete(path);
    if (Frename(temp, path) < 0) {
        if (!write_to(path)) {
            graf_mouse(ARROW, 0);
            alert(ST_INTEMP, 0);
            return FALSE;
        }
        Fdelete(temp);
    }
    graf_mouse(ARROW, 0);
    ed_saved(&ed);
    set_title();
    return TRUE;
}

/* Save as: another name for the text, and written there. */
WORD do_saveas(void)
{
    char p[PATHLEN], old[PATHLEN];
    LONG h;

    if (!fsel_ask(p, ST_TSAVE))
        return FALSE;
    scpy(old, FP_NEAR(const char, path), PATHLEN);
    scpy(path, FP_NEAR(const char, p), PATHLEN);
    h = Fopen(path, 0);
    if (h >= 0) {
        Fclose((WORD)h);
        if (alert(ST_EXISTS, 0) != 1)
            h = -1;
        else
            h = 0;
    } else {
        h = 0;
    }
    if (h < 0 || !save()) {
        scpy(path, FP_NEAR(const char, old), PATHLEN);
        set_title();
        return FALSE;
    }
    return TRUE;
}

WORD do_save(void)
{
    if (!path[0])
        return do_saveas();
    return save();
}

/* Changed: ask.  TRUE when it is all right to let the text go. */
WORD let_go(void)
{
    if (!ed.dirty)
        return TRUE;
    switch (alert(ST_CHANGED, 0)) {
    case 1:  return do_save();
    case 2:  return TRUE;
    default: return FALSE;
    }
}

/* The file selector, in lastdir: the path chosen, or FALSE. */
WORD fsel_ask(char *out, WORD what)
{
    char p[PATHLEN], s[16], t[40];
    WORD button = 0;
    uint16_t k, j;

    scpy(p, FP_NEAR(const char, lastdir), PATHLEN - 4);
    k = nlen(p);
    p[k++] = '*';
    p[k++] = '.';
    p[k++] = '*';
    p[k] = 0;
    s[0] = 0;
    if (what == ST_TSAVE)               /* the name it has now */
        scpy(s, FP_NEAR(const char, name_of(path)), 13);
    scpy(t, str(what), sizeof t);   /* the title near: the 6502 binding's */
    fsel_exinput(p, s, &button, t);
    if (button != 1 || !s[0])
        return FALSE;
    dir_of(p, lastdir);
    scpy(out, FP_NEAR(const char, lastdir), PATHLEN);
    k = nlen(out);
    for (j = 0; s[j] && k < PATHLEN - 1; j++)
        out[k++] = s[j];
    out[k] = 0;
    return TRUE;
}

static void opened(void)
{
    set_title();
    set_info();
    set_slider();
    redraw_all();
}

void do_open(void)
{
    char p[PATHLEN];

    if (!let_go() || !fsel_ask(p, ST_TOPEN))
        return;
    if (!load(p))
        undo_start();                   /* an empty, untitled text */
    opened();
}

void do_new(void)
{
    if (!let_go())
        return;
    path[0] = 0;
    ed_init(&ed, ed.b, ED_CAP);
    ed_loaded(&ed, 0);
    undo_start();
    reset_view();
    opened();
}

/* -- the cursor sent somewhere, the text changed ------------------------------ */

/* Around a command: what the window showed before it, and what it touched
 * drawn after it. */
void op_begin(void)
{
    typing = FALSE;
    ed_step(&ed);                       /* what it changes is one ^Z */
    op_row = cur_row();
    op_lines = ed.lines;
}

void op_end(void)
{
    goal = ed_col(&ed, ed_bol(&ed, cur), cur);
    set_title();
    touched(op_row, op_lines);
}

/* Text above the view changed, so where the view starts is not where it
 * was: found again from the top, and all of it drawn. */
static void op_end_all(void)
{
    top = topline = 0;
    op_end();
    redraw_all();
}

/* The cursor to p.  Its line is moved by the line ends between, not
 * counted from the top, which in a long text takes the 6502 seconds. */
static void jump(uint16_t p)
{
    if (p >= cur)
        curline = (uint16_t)(curline + ed_lines_in(&ed, cur, p));
    else
        curline = (uint16_t)(curline - ed_lines_in(&ed, p, cur));
    cur = p;
}

static void busy(WORD on)
{
    graf_mouse(on ? BUSYBEE : ARROW, 0);
}

/* -- the selection ------------------------------------------------------------- */

/* What is selected, deleted; TRUE if there was any.  No selection is left
 * either way. */
WORD sel_delete(void)
{
    uint16_t a, z;

    sel_span(&a, &z);
    mark = ED_NONE;
    marking = FALSE;
    if (a == z)
        return FALSE;
    jump(a);
    ed_delete(&ed, a, (uint16_t)(z - a));
    return TRUE;
}

/* What is selected, copied; FALSE with nothing selected or no memory for
 * it, and then the clipboard keeps what it had. */
WORD sel_copy(void)
{
    uint16_t a, z, n;
    static uint16_t end;                /* not a local's address: C4 */
    LONG m;

    sel_span(&a, &z);
    if (a == z)
        return FALSE;
    n = (uint16_t)(z - a);
    m = Malloc((LONG)(uint32_t)n);
    if (m <= 0) {
        alert(ST_NOCOPY, 0);
        return FALSE;
    }
    busy(1);
    if (clip.cap)
        Mfree(clip.b);
    ed_init(&clip, (ed_ptr)(uint32_t)m, n);
    clip.eol = ed.eol;
    ed_paste(&clip, 0, &ed, a, n, &end);
    marking = FALSE;                    /* the arrows let it go again */
    busy(0);
    return TRUE;
}

/* The clipboard put in place of the selection: in after it first, so a
 * text too full to take it loses nothing. */
void do_paste(void)
{
    uint16_t a, z;
    static uint16_t end;

    if (!clip.cap)
        return;
    sel_span(&a, &z);
    op_begin();
    busy(1);
    if (!ed_paste(&ed, z, &clip, 0, ed_len(&clip), &end)) {
        busy(0);
        alert(ST_FULL, 0);
        return;
    }
    jump(a);
    mark = ED_NONE;
    marking = FALSE;
    if (a != z)
        ed_delete(&ed, a, (uint16_t)(z - a));
    jump((uint16_t)(end - (uint16_t)(z - a)));
    busy(0);
    if (a < top)
        op_end_all();
    else
        op_end();
}

/* ^Z and ^Y.  More than one change, or one above the view, and the whole
 * window is drawn: which rows they were in is not kept. */
void do_undo(WORD redo)
{
    static EDDONE done;
    uint16_t n;

    op_begin();
    busy(1);
    n = ed_undo(&ed, redo, &done);
    if (n) {
        mark = ED_NONE;
        marking = FALSE;
        cur = done.cur;
        curline = ed_line_of(&ed, cur);
    }
    busy(0);
    if (!n)
        return;
    if (done.low < top) {
        op_end_all();
    } else {
        op_end();
        if (n > 1)
            redraw_all();
    }
}

/* ^B: a selection begun here for the arrows to stretch, or let go. */
void do_mark(void)
{
    op_begin();
    marking = !marking;
    mark = ED_NONE;
    if (marking)
        mark = cur;
    op_end();
}

void do_all(void)
{
    op_begin();
    marking = FALSE;
    busy(1);
    jump(ed_len(&ed));
    busy(0);
    mark = 0;
    op_end();
}

/* -- dialogs ------------------------------------------------------------------- */

static FPTR(char) field(GEMTREE t, WORD obj)
{
    FPTR(TEDINFO) ted = FP_OF(TEDINFO, (uint32_t)TGET(t, obj, ob_spec.index));

    return FP_OF(char, (uint32_t)FGET(TEDINFO, ted, te_ptext));
}

/* A dialog run, its cursor in field `first`: the object that ended it. */
WORD dialog(WORD which, WORD first, GEMTREE *tree)
{
    GEMTREE t;
    WORD x, y, w, h, r;

    rsrc_gaddr(R_TREE, which, (GEMADDR *)&t);
    form_center(t, &x, &y, &w, &h);
    form_dial(FMD_START, 0, 0, 0, 0, x, y, w, h);
    objc_draw(t, 0, 8, x, y, w, h);
    r = (WORD)(form_do(t, first) & 0x7FFF);
    TSET(t, r, ob_state, (UWORD)(TGET(t, r, ob_state) & ~SELECTED));
    form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, w, h);
    *tree = t;
    return r;
}

static uint16_t get_field(GEMTREE t, WORD obj, uint8_t *d)
{
    FPTR(char) s = field(t, obj);
    uint16_t n = 0;
    char c;

    while (n < FIND_W && (c = FAT(char, s, n)) != 0)
        d[n++] = (uint8_t)c;
    d[n] = 0;
    return n;
}

/* A field as the program has it: it loads as a row of '@', there to give
 * it its length. */
static void clear_field(WORD which, WORD obj)
{
    GEMTREE t;
    FPTR(char) s;

    rsrc_gaddr(R_TREE, which, (GEMADDR *)&t);
    s = field(t, obj);
    FPUT(char, s, 0, 0);
}

/* The next one from the cursor on, else from the top; selected. */
static WORD find_next(void)
{
    uint16_t p;

    busy(1);
    p = ed_find(&ed, cur, want, nwant, anycase);
    if (p == ED_NONE)
        p = ed_find(&ed, 0, want, nwant, anycase);
    if (p != ED_NONE) {
        op_begin();
        jump((uint16_t)(p + nwant));
        mark = p;
        marking = FALSE;
        op_end();
    }
    busy(0);
    if (p == ED_NONE)
        alert(ST_NOTFOUND, 0);
    return p != ED_NONE;
}

static void replace_all(void)
{
    uint16_t p = 0;
    uint32_t n = 0;
    WORD full = FALSE;

    op_begin();
    busy(1);
    mark = ED_NONE;
    marking = FALSE;
    while ((p = ed_find(&ed, p, want, nwant, anycase)) != ED_NONE) {
        if (nwith > nwant && ed_room(&ed) < (uint16_t)(nwith - nwant)) {
            full = TRUE;
            break;
        }
        jump(p);
        ed_delete(&ed, p, nwant);
        ed_insert(&ed, p, with, nwith);
        p = (uint16_t)(p + nwith);
        jump(p);
        n++;
    }
    busy(0);
    if (n)
        op_end_all();
    if (full)
        alert(ST_FULL, 0);
    alert(n ? ST_REPLACED : ST_NOTFOUND, n);
}

void do_find(void)
{
    static WORD begun;
    GEMTREE t;
    WORD r;

    if (!begun) {
        clear_field(ADFIND, FNWANT);
        clear_field(ADFIND, FNWITH);
        begun = TRUE;
    }
    r = dialog(ADFIND, FNWANT, &t);
    if (r == FNCANCEL)
        return;
    nwant = get_field(t, FNWANT, want);
    nwith = get_field(t, FNWITH, with);
    anycase = (WORD)((TGET(t, FNCASE, ob_state) & SELECTED) != 0);
    if (!nwant)
        return;
    if (r == FNALL)
        replace_all();
    else
        find_next();
}

void do_next(void)
{
    if (nwant)
        find_next();
    else
        do_find();
}

/* The one that is selected replaced, and the next one found; with none
 * selected, only found. */
void do_replace(void)
{
    uint16_t a, z;

    if (!nwant) {
        do_find();
        return;
    }
    sel_span(&a, &z);
    if ((uint16_t)(z - a) == nwant
        && ed_find(&ed, a, want, nwant, anycase) == a) {
        if (nwith > nwant && ed_room(&ed) < (uint16_t)(nwith - nwant)) {
            alert(ST_FULL, 0);
            return;
        }
        op_begin();
        sel_delete();
        ed_insert(&ed, cur, with, nwith);
        jump((uint16_t)(cur + nwith));
        op_end();
    }
    find_next();
}

void do_line(void)
{
    static uint8_t num[FIND_W + 1];
    GEMTREE t;
    uint32_t v = 0;
    uint16_t i;

    clear_field(ADLINE, LNNUM);         /* not the last one, to type after */
    if (dialog(ADLINE, LNNUM, &t) != LNGO || !get_field(t, LNNUM, num))
        return;
    for (i = 0; num[i] >= '0' && num[i] <= '9'; i++)
        v = v * 10 + (uint16_t)(num[i] - '0');
    if (v > ed.lines)
        v = ed.lines;
    if (v)
        v--;
    op_begin();
    busy(1);
    mark = ED_NONE;
    marking = FALSE;
    jump(ed_line_at(&ed, (uint16_t)v));
    busy(0);
    op_end();
}
