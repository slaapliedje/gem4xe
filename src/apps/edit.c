/* EDIT: a small text editor, opened from the desktop's Show (docs/edit.md).
 *
 * One window on one file.  The text and its line ends are
 * src/apps/edbuf.c, which tests/host/test_edit.py runs on the host; this
 * file is the GEM program around it: the window, the keys, and the file
 * read and written through GEMDOS.
 *
 * AN ATARI FILE IS DRAWN IN THE ATARI'S CHARACTERS.  The system font is
 * the ST's, which has the ASCII the two share and its own glyphs for the
 * rest; ATASCII's graphics ($00-$1F, $60, $7B and $7D-$7F) would come
 * out as the wrong pictures and inverse video (bit 7) as accented
 * letters.  So the OS's character set is read out of the machine at
 * start-up -- never shipped: it is Atari's -- into a one-plane form, and
 * a graphic is copied from it with vrt_cpyfm.  Everything else is the
 * system font through v_gtext, a run at a time, with inverse video drawn
 * as white on a black bar.  An ST or PC file is drawn in the system
 * font, byte for byte, as QED draws it.
 *
 * Built --data-model=large: the text and the glyphs come from Malloc,
 * the resource goes far, and what must be in bank $00 is on the stack --
 * the file selector's two buffers and the MFDBs vrt_cpyfm is handed
 * (src/app/gem.h).  Every word a person reads is in EDIT.RSC
 * (tools/editrsc.py). */
#include "gem.h"
#include "edbuf.h"
#include "edit.h"
#include "editrsc.h"

#define MAXCOLS   100               /* a row of the window, at most */
#define MARGIN    4                 /* pixels left of the text: even, so a
                                     * glyph copy stays on the fast path */
#define KEY_UP    0x4800
#define KEY_DOWN  0x5000
#define KEY_LEFT  0x4B00
#define KEY_RIGHT 0x4D00
#define KEY_RET   0x1C0D
#define KEY_BS    0x0E08
#define KEY_DEL   0x537F
#define KEY_TAB   0x0F09
#define KEY_ESC   0x011B
#define ATASCII_TAB 0x7F

/* Globals, not statics, where a gate reads them by name
 * (tests/emu/edit.py): the work area, the cursor and the glyphs. */
static WORD vh, wh = -1, wchar, hchar;
WORD wx, wy;                        /* the window's work area ... */
static WORD ww, whh;                /* ... and its size */
static WORD rows, cols;             /* text cells it holds */
static GEMTREE menu;

EDBUF ed;
uint16_t cur;                       /* the cursor */
uint16_t mark = ED_NONE;            /* the selection's other end */
WORD marking;                       /* ^B: the arrows stretch it */
WORD typing;                        /* the last key was typed, too */
static uint16_t drawn = ED_NONE;    /* the mark the window shows */

/* WHAT IS STILL TO DRAW.  A key that stays on its row is put in the text
 * at once and drawn when no other is waiting: on a 6502 a row and the
 * information line take half a second, and a typist's next keys came
 * meanwhile, filled the AES's queue of eight and were lost (seen on a
 * MiSTer, 2026-12-30).  The row goes first, from the leftmost column
 * touched; the information line when there is still nothing to do. */
#define LATE_INFO 1
#define LATE_ROW  2
#define LATE_MOST 8                 /* keys at most before a row is drawn */
static WORD late, late_n, late_row;
static uint16_t late_col;           /* text columns, not the window's */
static uint16_t col_was;            /* the cursor's, or 0: not known */
static uint16_t from_col;           /* draw_row's first, 0 for all of it */
uint16_t goal;               /* the column up and
                                     * down aim for */
uint16_t curline;                   /* the cursor's line, from 0 */
uint16_t top, topline;       /* the first row's line: where, which */
uint16_t left;               /* the first column shown */
FPTR(uint8_t) glyphs;               /* the Atari's characters, 0 if none */

char path[PATHLEN];          /* the file's, "" for none */
char lastdir[PATHLEN];
static char title[PATHLEN + 6];
static char info[100];
char msg[300];
static char run[MAXCOLS + 1];       /* a run of one row, for v_gtext */

static WORD work_in[11] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2 };
static WORD work_out[57];

/* -- small things ------------------------------------------------------------ */

FPTR(const char) str(WORD i)
{
    GEMADDR s = 0;

    rsrc_gaddr(R_STRING, i, &s);
    return FP_OF(const char, s);
}

static uint16_t slen(FPTR(const char) s)
{
    uint16_t n = 0;

    while (FAT(char, s, n))
        n++;
    return n;
}

uint16_t nlen(const char *s)
{
    uint16_t n = 0;

    while (s[n])
        n++;
    return n;
}

void scpy(char *d, FPTR(const char) s, uint16_t max)
{
    uint16_t k;
    char c;

    for (k = 0; k < max - 1 && (c = FAT(char, s, k)) != 0; k++)
        d[k] = c;
    d[k] = 0;
}

static uint16_t udec(char *d, uint32_t v)
{
    char t[12];
    uint16_t n = 0, k = 0;

    do {
        t[n++] = (char)('0' + (uint16_t)(v % 10));
        v /= 10;
    } while (v);
    while (n)
        d[k++] = t[--n];
    d[k] = 0;
    return k;
}

/* A resource string with each '#' the next of `nums` and '@' `name`. */
static void fill(char *d, uint16_t max, WORD which, const uint32_t *nums,
                 FPTR(const char) name)
{
    FPTR(const char) s = str(which);
    uint16_t k = 0, j;
    char c, t[12];

    while ((c = FNEXT(char, s)) != 0 && k < max - 12) {
        if (c == '#' && nums) {
            udec(t, *nums++);
            for (j = 0; t[j]; j++)
                d[k++] = t[j];
        } else if (c == '@' && name) {
            for (j = 0; FAT(char, name, j) && k < max - 1; j++)
                d[k++] = FAT(char, name, j);
        } else {
            d[k++] = c;
        }
    }
    d[k] = 0;
}

/* The name part of a path. */
const char *name_of(const char *p)
{
    uint16_t k, cut = 0;

    for (k = 0; p[k]; k++)
        if (p[k] == '\\' || p[k] == ':')
            cut = (uint16_t)(k + 1);
    return p + cut;
}

WORD alert(WORD which, uint32_t n)
{
    FPTR(const char) who = str(ST_UNTITLED);

    if (path[0])                        /* not a ?:, as in set_title */
        who = FP_NEAR(const char, name_of(path));
    fill(msg, sizeof msg, which, &n, who);
    return form_alert(1, msg);
}

void dir_of(const char *p, char *dir)
{
    uint16_t k, cut = (uint16_t)(name_of(p) - p);

    for (k = 0; k < cut; k++)
        dir[k] = p[k];
    dir[cut] = 0;
}

/* -- the Atari's characters --------------------------------------------------- */

/* The OS's set, read where every XL OS keeps it -- found, not assumed: a
 * space must be blank and an A must not be, or there is no set to read
 * (a machine whose $E000 is something else draws graphics as text).
 * Copied into a form 1024 pixels wide, ATASCII order: character c's row r
 * at byte r * 128 + c.  The OS keeps them in its internal order, which
 * puts $20-$5F first, then $00-$1F, then $60-$7F. */
#define OS_CHARSET 0xE000UL

static void glyphs_read(void)
{
#ifdef __CALYPSI_TARGET_6502__
    /* A 6502 program runs with the OS ROM switched out, its own data
     * under it, so $E000 is not the set: no glyphs, and graphics drawn
     * as the ASCII they share a code with, as on a machine without the
     * set. */
    return;
#else
    const uint8_t FAR *rom = (const uint8_t FAR *)OS_CHARSET;
    uint16_t c, r, in, blank = 0, ink = 0;
    LONG a;

    if (wchar != 8 || hchar < 8)
        return;                         /* cells the glyphs do not fill */
    for (r = 0; r < 8; r++) {
        blank |= rom[r];                /* internal 0, the space */
        ink |= rom[0x21 * 8 + r];       /* internal $21, the A */
    }
    if (blank || !ink)
        return;
    a = Malloc(1024L);
    if (a <= 0)
        return;
    glyphs = (uint8_t FAR *)(uint32_t)a;
    for (c = 0; c < 128; c++) {
        if (c < 0x20)
            in = (uint16_t)(c + 0x40);
        else if (c < 0x60)
            in = (uint16_t)(c - 0x20);
        else
            in = c;
        for (r = 0; r < 8; r++)
            glyphs[(uint16_t)(r * 128 + c)] = rom[(uint16_t)(in * 8 + r)];
    }
#endif
}

/* Is ATASCII c (bit 7 off) a picture the system font has no glyph for? */
static WORD graphic(uint16_t c)
{
    return (WORD)(c < 0x20 || c == 0x60 || c == 0x7B || c >= 0x7D);
}

static void glyph_draw(uint16_t c, WORD x, WORD y, WORD inverse)
{
    MFDB src, scr;
    WORD pxy[8], col[2];

    src.fd_addr = (uint32_t)glyphs;
    src.fd_w = 1024;
    src.fd_h = 8;
    src.fd_wdwidth = 64;
    src.fd_stand = 0;
    src.fd_nplanes = 1;
    src.fd_r1 = src.fd_r2 = src.fd_r3 = 0;
    scr.fd_addr = 0;
    pxy[0] = (WORD)(c * 8);
    pxy[1] = 0;
    pxy[2] = (WORD)(c * 8 + 7);
    pxy[3] = 7;
    pxy[4] = x;
    pxy[5] = y;
    pxy[6] = (WORD)(x + 7);
    pxy[7] = (WORD)(y + 7);
    col[0] = inverse ? 0 : 1;
    col[1] = inverse ? 1 : 0;
    vrt_cpyfm(vh, MD_REPLACE, pxy, &src, &scr, col);
}

/* The selection, from the mark to the cursor: sa up to sz, equal when
 * there is none. */
void sel_span(uint16_t *sa, uint16_t *sz)
{
    uint16_t m = mark, c = cur;

    if (m == ED_NONE)
        m = c;
    if (m < c) {
        *sa = m;
        *sz = c;
    } else {
        *sa = c;
        *sz = m;
    }
}

/* -- drawing ------------------------------------------------------------------ */

static void bar(WORD x, WORD y, WORD w, WORD color)
{
    WORD pxy[4];

    vsf_color(vh, color);
    pxy[0] = x;
    pxy[1] = y;
    pxy[2] = (WORD)(x + w - 1);
    pxy[3] = (WORD)(y + hchar - 1);
    vr_recfl(vh, pxy);
}

/* The run so far, from column `at`, n cells. */
static void flush(WORD at, uint16_t n, WORD inverse, WORD y)
{
    WORD x = (WORD)(wx + MARGIN + at * wchar);

    if (!n)
        return;
    run[n] = 0;
    if (inverse) {
        bar(x, y, (WORD)(n * wchar), 1);
        vst_color(vh, 0);
    }
    v_gtext(vh, x, y, run);
    if (inverse)
        vst_color(vh, 1);
}

/* Row r of the window, its line starting at p -- or past the text's last
 * line, when `p` is 0xFFFF, a blank row. */
static void draw_row(WORD r, uint16_t p)
{
    WORD y = (WORD)(wy + r * hchar), inv = 0, cinv, at = 0;
    WORD atari = ed.eol == ED_ATARI;
    uint16_t col = 0, n = 0, len = ed_len(&ed), w, c, shown, sa, sz;

    sel_span(&sa, &sz);
    if (from_col > left) {
        w = (uint16_t)(MARGIN + (from_col - left) * wchar);
        bar((WORD)(wx + w), y, (WORD)(ww - w), 0);
    } else {
        bar(wx, y, ww, 0);
    }
    if (p == 0xFFFF)
        return;
    for (;;) {
        WORD end = p >= len || ed_eol_at(&ed, p);
        WORD here = p == cur && (sa == sz), sel;  /* no block beside a selection */

        if (end)
            c = ' ';
        else
            c = ed_at(&ed, p);
        w = end ? 1 : ed_width(&ed, (uint8_t)c, col);
        cinv = 0;
        if (atari) {
            cinv = (WORD)((c & 0x80) != 0);
            c &= 0x7F;
        } else if (c < 0x20) {
            c = ' ';                    /* a tab is spaces, a control too */
        }
        sel = p >= sa && p < sz;
        if (sel)
            cinv = !cinv;
        if (here)
            cinv = !cinv;
        while (w--) {
            if (col >= left && col >= from_col && col < (uint16_t)(left + cols)) {
                shown = (uint16_t)(col - left);
                if (atari && graphic(c) && glyphs) {
                    flush(at, n, inv, y);
                    n = 0;
                    glyph_draw(c, (WORD)(wx + MARGIN + shown * wchar), y, cinv);
                    at = (WORD)(shown + 1);
                } else {
                    if (n && cinv != inv) {
                        flush(at, n, inv, y);
                        n = 0;
                    }
                    if (!n) {
                        at = (WORD)shown;
                        inv = cinv;
                    }
                    /* no glyphs: the ASCII a graphic shares a code
                     * with, and a blank for a control character */
                    run[n++] = (char)(atari && c < 0x20 ? ' ' : c);
                }
            }
            col++;
            c = ' ';                    /* a tab's other columns */
            if (here)
                cinv = sel, here = 0;
        }
        if (end || col >= (uint16_t)(left + cols))
            break;
        p++;
    }
    flush(at, n, inv, y);
}

/* The line starting at p, k lines further down: its start, or 0xFFFF. */
static uint16_t lines_down(uint16_t p, uint16_t k)
{
    uint16_t q;

    while (k--) {
        q = ed_eolpos(&ed, p);
        if (!ed_eol_at(&ed, q))
            return 0xFFFF;
        p = (uint16_t)(q + ed_eol_at(&ed, q));
    }
    return p;
}

static void draw_rows(WORD from, WORD to)
{
    uint16_t p = lines_down(top, (uint16_t)from);
    WORD r;

    for (r = from; r < to; r++) {
        draw_row(r, p);
        if (p != 0xFFFF)
            p = lines_down(p, 1);
    }
}

/* Rows from..to (excluded) drawn, through the window's rectangle list. */
static void redraw_rows(WORD from, WORD to, WORD x, WORD y, WORD w, WORD h)
{
    WORD rx, ry, rw, rh, pxy[4];

    graf_mouse(M_OFF, 0);
    wind_update(BEG_UPDATE);
    vswr_mode(vh, MD_TRANS);
    vsf_interior(vh, FIS_SOLID);
    vst_color(vh, 1);
    wind_get(wh, WF_FIRSTXYWH, &rx, &ry, &rw, &rh);
    while (rw && rh) {
        WORD ax = rx > x ? rx : x, ay = ry > y ? ry : y;
        WORD bx = (rx + rw < x + w) ? rx + rw : x + w;
        WORD by = (ry + rh < y + h) ? ry + rh : y + h;

        if (bx > ax && by > ay) {
            WORD f = (WORD)((ay - wy) / hchar), t = (WORD)((by - wy + hchar - 1) / hchar);

            if (f < from)
                f = from;
            if (t > to)
                t = to;
            pxy[0] = ax;
            pxy[1] = ay;
            pxy[2] = (WORD)(bx - 1);
            pxy[3] = (WORD)(by - 1);
            vs_clip(vh, 1, pxy);
            bar(wx, (WORD)(wy + rows * hchar), ww, 0);  /* below the last row */
            if (f < t)
                draw_rows(f, t);
        }
        wind_get(wh, WF_NEXTXYWH, &rx, &ry, &rw, &rh);
    }
    vs_clip(vh, 0, pxy);
    wind_update(END_UPDATE);
    graf_mouse(M_ON, 0);
}

static void redraw(WORD x, WORD y, WORD w, WORD h)
{
    redraw_rows(0, rows, x, y, w, h);
}

void redraw_all(void)
{
    col_was = 0;                        /* a command may have moved the cursor */
    redraw(wx, wy, ww, whh);
}

void set_slider(void)
{
    uint16_t n = ed.lines;
    WORD size = 1000, pos = 0;

    if (n > (uint16_t)rows) {
        size = (WORD)((uint32_t)rows * 1000UL / n);
        pos = (WORD)((uint32_t)topline * 1000UL / (n - rows));
    }
    wind_set(wh, WF_VSLSIZ, size, 0, 0, 0);
    wind_set(wh, WF_VSLIDE, pos, 0, 0, 0);
}

void set_title(void)
{
    uint16_t k;
    FPTR(const char) s = str(ST_UNTITLED);

    /* not a ?: -- its arms differed only in const, and cc65816 makes
     * such a ?: NEAR, bank byte and all (B27, tools/ccbug) */
    if (path[0])
        s = FP_NEAR(const char, path);

    title[0] = ' ';
    scpy(title + 1, s, PATHLEN);
    k = nlen(title);
    if (ed.dirty) {
        title[k++] = ' ';
        title[k++] = '*';
    }
    title[k++] = ' ';
    title[k] = 0;
    wind_set_str(wh, WF_NAME, title);
}

void set_info(void)
{
    uint32_t n[2];

    n[0] = (uint32_t)curline + 1;
    n[1] = (uint32_t)ed_col(&ed, ed_bol(&ed, cur), cur) + 1;
    fill(info, sizeof info, ST_INFO, n, str((WORD)(ST_EATARI + ed.eol)));
    wind_set_str(wh, WF_INFO, info);
}

static void work_area(void)
{
    wind_get(wh, WF_WORKXYWH, &wx, &wy, &ww, &whh);
    rows = (WORD)(whh / hchar);
    cols = (WORD)((ww - MARGIN) / wchar);
    if (rows < 1)
        rows = 1;
    if (cols < 1)
        cols = 1;
    if (cols > MAXCOLS)
        cols = MAXCOLS;
}

/* -- the cursor and the view -------------------------------------------------- */

/* The cursor's row on screen, or -1 when it is off it. */
WORD cur_row(void)
{
    if (curline < topline || curline >= (uint16_t)(topline + rows))
        return -1;
    return (WORD)(curline - topline);
}

/* Bring the cursor into view; TRUE if the view moved. */
static WORD follow(void)
{
    uint16_t c = ed_col(&ed, ed_bol(&ed, cur), cur);
    WORD moved = FALSE;

    if (curline < topline) {
        top = ed_bol(&ed, cur);
        topline = curline;
        moved = TRUE;
    } else if (curline >= (uint16_t)(topline + rows)) {
        uint16_t k = (uint16_t)(curline - topline - rows + 1);
        top = lines_down(top, k);
        topline = (uint16_t)(topline + k);
        moved = TRUE;
    }
    if (c < left) {
        left = (uint16_t)(c - c % 8);
        moved = TRUE;
    } else if (c >= (uint16_t)(left + cols)) {
        left = (uint16_t)((c - cols + 8) & ~7U);
        moved = TRUE;
    }
    return moved;
}

/* The view from line n, and the cursor kept in it. */
static void view_from(long n)
{
    long most = (long)ed.lines - rows;
    uint16_t t;

    if (n > most)
        n = most;
    if (n < 0)
        n = 0;
    t = (uint16_t)n;
    if (t == topline)
        return;
    top = lines_down(0, t);
    topline = t;
    if (curline < topline) {
        cur = ed_atcol(&ed, top, goal);
        curline = topline;
    } else if (curline >= (uint16_t)(topline + rows)) {
        uint16_t last = (uint16_t)(topline + rows - 1);
        cur = ed_atcol(&ed, lines_down(top, (uint16_t)(last - topline)), goal);
        curline = last;
    }
    set_slider();
    set_info();
    redraw_all();
}

/* -- keys --------------------------------------------------------------------- */

/* The cursor moved or the text changed: draw what that touched.  `row`
 * is the cursor's row before, `lines` the text's line count.  A selection
 * begun or let go redraws the window; one stretched, the rows between
 * where its end was and where it is. */
static void touched_rows(WORD row, uint16_t lines)
{
    WORD now, was, t;

    late = 0;                           /* what waited is among these rows */
    col_was = 0;
    if (mark == cur && !marking)
        mark = ED_NONE;
    was = drawn != mark && !(drawn == ED_NONE && mark == cur);
    drawn = mark;
    if (follow() || was) {
        set_slider();
        redraw_all();
    } else if (lines != ed.lines) {
        now = cur_row();
        if (row < 0 || (now >= 0 && now < row))
            row = now;
        if (row < 0)
            row = 0;
        set_slider();
        redraw_rows(row, rows, wx, wy, ww, whh);
    } else if (mark != ED_NONE && row >= 0) {
        now = cur_row();
        if (now < row) {
            t = row;
            row = now;
            now = t;
        }
        redraw_rows(row, (WORD)(now + 1), wx, wy, ww, whh);
    } else {
        now = cur_row();
        if (row >= 0)
            redraw_rows(row, (WORD)(row + 1), wx, wy, ww, whh);
        if (now >= 0 && now != row)
            redraw_rows(now, (WORD)(now + 1), wx, wy, ww, whh);
    }
}

void touched(WORD row, uint16_t lines)
{
    touched_rows(row, lines);
    set_info();
}

/* The next of what is still to draw. */
static void late_step(void)
{
    if (late == LATE_ROW) {
        late = LATE_INFO;
        if (follow()) {
            set_slider();
            redraw_all();
        } else {
            from_col = late_col;
            redraw_rows(late_row, (WORD)(late_row + 1), wx, wy, ww, whh);
            from_col = 0;
        }
    } else if (late) {
        late = 0;
        set_info();
    }
}

/* All of it, before anything but a key that types. */
static void late_all(void)
{
    while (late)
        late_step();
}

/* A character typed; what is selected gives way to it. */
static void typed(uint8_t c)
{
    if (!typing)                        /* a run of typing is one ^Z */
        ed_step(&ed);
    typing = TRUE;
    sel_delete();
    if (!ed_insert(&ed, cur, &c, 1)) {
        alert(ST_FULL, 0);
        return;
    }
    cur++;
}

static void up(WORD n)
{
    while (n-- && ed_bol(&ed, cur) != 0) {
        cur = ed_up(&ed, cur, goal);
        curline--;
    }
}

static void down(WORD n)
{
    uint16_t q;

    while (n--) {
        q = ed_down(&ed, cur, goal);
        if (q == cur && !ed_eol_at(&ed, ed_eolpos(&ed, cur)))
            break;
        cur = q;
        curline++;
    }
}

static WORD do_menu(WORD title_obj, WORD item);

/* A key; TRUE to quit. */
static WORD do_key(WORD ks, WORD kr)
{
    WORD row = cur_row(), page = (WORD)((ks & (K_LSHIFT | K_RSHIFT)) != 0);
    WORD keep = FALSE, was = ed.dirty;
    uint16_t lines = ed.lines, c = (uint16_t)(kr & 0xFF), k;

    if ((UWORD)kr == KEY_ESC || ((ks & K_CTRL) && c >= 1 && c <= 26))
        late_all();                     /* a command, not typing */
    /* A selection stays while ^B is stretching it; otherwise a move lets
     * it go. */
    switch ((UWORD)kr) {
    case KEY_UP: case KEY_DOWN: case KEY_LEFT: case KEY_RIGHT:
        typing = FALSE;
        if (!marking)
            mark = ED_NONE;
        break;
    case KEY_RET: case KEY_BS: case KEY_DEL:
        typing = FALSE;
        ed_step(&ed);
        break;
    default:
        break;
    }
    switch ((UWORD)kr) {
    case KEY_UP:
        up(page ? rows : 1);
        keep = TRUE;
        break;
    case KEY_DOWN:
        down(page ? rows : 1);
        keep = TRUE;
        break;
    case KEY_LEFT:
        if (page) {
            cur = ed_bol(&ed, cur);
        } else if (cur) {
            k = ed_eol_before(&ed, cur);
            if (k)
                curline--;
            cur = ed_left(&ed, cur);
        }
        break;
    case KEY_RIGHT:
        if (page) {
            cur = ed_eolpos(&ed, cur);
        } else {
            if (ed_eol_at(&ed, cur))
                curline++;
            cur = ed_right(&ed, cur);
        }
        break;
    case KEY_RET:
        sel_delete();
        if (!ed_newline(&ed, cur)) {
            alert(ST_FULL, 0);
            break;
        }
        cur = ed_right(&ed, cur);
        curline++;
        break;
    case KEY_BS:
        if (sel_delete())
            break;
        if (!cur)
            return FALSE;
        if (ed_eol_before(&ed, cur))
            curline--;
        cur = ed_del_left(&ed, cur);
        break;
    case KEY_DEL:
        if (sel_delete())
            break;
        cur = ed_del_right(&ed, cur);
        break;
    case KEY_TAB:
        typed((uint8_t)(ed.eol == ED_ATARI ? ATASCII_TAB : '\t'));
        break;
    case KEY_ESC:
        if (mark == ED_NONE)
            return do_menu(0, QUITITEM);
        mark = ED_NONE;
        marking = FALSE;
        break;
    default:
        if ((ks & K_CTRL) && c >= 1 && c <= 26) {
            switch (c + 'A' - 1) {
            case 'N': return do_menu(0, NEWITEM);
            case 'Z': return do_menu(0, UNDOITEM);
            case 'Y': return do_menu(0, REDOITEM);
            case 'X': return do_menu(0, CUTITEM);
            case 'C': return do_menu(0, COPYITEM);
            case 'V': return do_menu(0, PASTITEM);
            case 'B': return do_menu(0, MARKITEM);
            case 'A': return do_menu(0, ALLITEM);
            case 'F': return do_menu(0, FINDITEM);
            case 'G': return do_menu(0, NEXTITEM);
            case 'R': return do_menu(0, REPLITEM);
            case 'L': return do_menu(0, LINEITEM);
            case 'O': return do_menu(0, OPENITEM);
            case 'S': return do_menu(0, SAVEITEM);
            case 'Q': return do_menu(0, QUITITEM);
            default:  return FALSE;
            }
        }
        if (c < 0x20 || c == 0x7F)
            return FALSE;
        typed((uint8_t)c);
        break;
    }
    if (!keep)
        goal = ed_col(&ed, ed_bol(&ed, cur), cur);
    if (ed.dirty != was)
        set_title();
    if (!keep && row >= 0 && lines == ed.lines && mark == ED_NONE
        && drawn == ED_NONE && cur_row() == row) {
        k = goal < col_was ? goal : col_was;
        if (late != LATE_ROW) {
            late = LATE_ROW;
            late_row = row;
            late_n = 0;
            late_col = k;
        } else if (k < late_col) {
            late_col = k;
        }
        col_was = goal;
        if (++late_n >= LATE_MOST)
            late_step();
        return FALSE;
    }
    touched(row, lines);
    if (!keep)
        col_was = goal;
    return FALSE;
}

/* The cursor to the character at mx my; FALSE past the last line. */
static WORD point_to(WORD mx, WORD my)
{
    WORD r = (WORD)((my - wy) / hchar);
    uint16_t p = lines_down(top, (uint16_t)r), col;

    if (p == 0xFFFF)
        return FALSE;
    mx = (WORD)(mx - wx - MARGIN);
    if (mx < 0)
        mx = 0;
    col = (uint16_t)(left + mx / wchar);
    cur = ed_atcol(&ed, p, col);
    curline = (uint16_t)(topline + r);
    goal = ed_col(&ed, p, cur);
    return TRUE;
}

/* A click in the text: the cursor there; with Shift, the selection
 * stretched to there.  Dragged, it selects, and past the window's top or
 * bottom the text scrolls under it. */
static void click(WORD mx, WORD my, WORD ks)
{
    WORD row = cur_row(), mb, lastx = mx, lasty = my;
    uint16_t was;

    if (mx < wx || mx >= wx + ww || my < wy || my >= wy + whh)
        return;
    was = cur;
    if (!point_to(mx, my))
        return;
    marking = typing = FALSE;
    if (!(ks & (K_LSHIFT | K_RSHIFT)))
        mark = ED_NONE;
    else if (mark == ED_NONE)
        mark = was;
    touched(row, ed.lines);
    wind_update(BEG_MCTRL);
    for (;;) {
        graf_mkstate(&mx, &my, &mb, &ks);
        if (!(mb & 1))
            break;
        row = cur_row();
        was = cur;
        if (my < wy)
            up(1);
        else if (my >= wy + rows * hchar)
            down(1);
        else if (mx != lastx || my != lasty)
            point_to(mx, my);
        lastx = mx;
        lasty = my;
        if (cur != was) {
            if (mark == ED_NONE)
                mark = was;
            touched(row, ed.lines);
        }
        evnt_timer(20, 0);
    }
    wind_update(END_MCTRL);
}

static void about(void)
{
    GEMTREE t;

    dialog(ADABOUT, 0, &t);
}

/* A menu item; TRUE to quit. */
static WORD do_menu(WORD title_obj, WORD item)
{
    WORD quit = FALSE;

    switch (item) {
    case ABOUITEM: about(); break;
    case OPENITEM: do_open(); break;
    case NEWITEM:  do_new(); break;
    case SAVEITEM: do_save(); break;
    case SVASITEM: do_saveas(); break;
    case UNDOITEM: do_undo(FALSE); break;
    case REDOITEM: do_undo(TRUE); break;
    case CUTITEM:  if (sel_copy()) { op_begin(); sel_delete(); op_end(); } break;
    case COPYITEM: sel_copy(); break;
    case PASTITEM: do_paste(); break;
    case MARKITEM: do_mark(); break;
    case ALLITEM:  do_all(); break;
    case FINDITEM: do_find(); break;
    case NEXTITEM: do_next(); break;
    case REPLITEM: do_replace(); break;
    case LINEITEM: do_line(); break;
    case QUITITEM: quit = let_go(); break;
    default: break;
    }
    if (title_obj)
        menu_tnormal(menu, title_obj, 1);
    return quit;
}

static void arrowed(WORD how)
{
    switch (how) {
    case WA_UPPAGE: view_from((long)topline - rows); break;
    case WA_DNPAGE: view_from((long)topline + rows); break;
    case WA_UPLINE: view_from((long)topline - 1); break;
    case WA_DNLINE: view_from((long)topline + 1); break;
    default: break;
    }
}

/* The window put at x y w h: x even, so a move is one blit (as the
 * desktop's do_xyfix keeps its own), and never over the menu bar. */
static void place(WORD x, WORD y, WORD w, WORD h, WORD dy)
{
    x = (WORD)((x + 1) & ~1);
    if (y < dy)
        y = dy;
    wind_set(wh, WF_CURRXYWH, x, y, w, h);
    work_area();
}

int main(void)
{
    char cmd[130], tail[132], p[PATHLEN];
    WORD wbox, hbox, dx, dy, dw, dh, a, b;
    WORD msgb[8], mx, my, mb, ks, kr, br, ev, done = FALSE, n;
    LONG m;

    cmd[0] = 0;
    tail[0] = 0;
    appl_init();
    shel_write(SWM_NEWMSG, NM_APTERM, 0, 0, 0);    /* AP_TERM: below */
    shel_read(cmd, tail);
    if (!rsrc_load("EDIT.RSC")) {
        appl_exit();
        return 1;
    }
    m = Malloc((LONG)ED_CAP);
    if (m <= 0) {
        form_alert(1, str(ST_NOMEM));
        rsrc_free();
        appl_exit();
        return 1;
    }
    ed_init(&ed, (ed_ptr)(uint32_t)m, ED_CAP);
    ed_loaded(&ed, 0);

    vh = graf_handle(&wchar, &hchar, &wbox, &hbox);
    v_opnvwk(work_in, &vh, work_out);
    vst_alignment(vh, 0, 5, &a, &b);    /* text hangs from its top */
    glyphs_read();
    rsrc_gaddr(R_TREE, ADMENU, (GEMADDR *)&menu);
    menu_bar(menu, 1);

    Dgetpath(lastdir + 2, 0);
    lastdir[0] = (char)('A' + Dgetdrv());
    lastdir[1] = ':';
    n = (WORD)nlen(lastdir);
    if (n < 3 || lastdir[n - 1] != '\\') {
        lastdir[n++] = '\\';
        lastdir[n] = 0;
    }

    /* The file: handed over in the command tail -- from the desktop's
     * Show, a drop on EDIT.PRG, or a type installed for it -- or asked
     * for.  One that will not open ends EDIT, back where it came from. */
    p[0] = 0;
    n = (WORD)(uint8_t)tail[0];
    if (n > 0 && n < 128) {
        WORD i = 1, k = 0;
        while (i <= n && tail[i] == ' ')
            i++;
        while (i <= n && tail[i] && tail[i] != ' ' && tail[i] != '\r'
               && k < PATHLEN - 1)
            p[k++] = tail[i++];
        p[k] = 0;
    }
    if (!p[0] && !fsel_ask(p, ST_TOPEN))
        done = TRUE;
    if (!done && !load(p))
        done = TRUE;
    if (!done) {
        dir_of(path, lastdir);
        wind_get(0, WF_WORKXYWH, &dx, &dy, &dw, &dh);
        wh = wind_create(NAME | INFO | CLOSER | MOVER | FULLER | SIZER
                         | UPARROW | DNARROW | VSLIDE, dx, dy, dw, dh);
        if (wh < 0) {
            done = TRUE;
        } else {
            set_title();
            wind_open(wh, dx, dy, dw, dh);
            work_area();
            set_info();
            set_slider();
        }
    }

    while (!done) {
        ev = evnt_multi_moblk((WORD)(MU_MESAG | MU_KEYBD | MU_BUTTON | (late ? MU_TIMER : 0)),
                              1, 1, 1, 0, 0,
                              msgb, 0, 0, &mx, &my, &mb, &ks, &kr, &br);
        if (ev & (MU_MESAG | MU_BUTTON))
            late_all();
        else if (!(ev & MU_KEYBD))
            late_step();
        if (ev & MU_MESAG) {
            switch (msgb[0]) {
            case MN_SELECTED:
                done = do_menu(msgb[3], msgb[4]);
                break;
            case WM_REDRAW:
                if (msgb[3] == wh)
                    redraw(msgb[4], msgb[5], msgb[6], msgb[7]);
                break;
            case WM_TOPPED:
                if (msgb[3] == wh)
                    wind_set(wh, WF_TOP, 0, 0, 0, 0);
                break;
            case WM_CLOSED:
                if (msgb[3] == wh)
                    done = let_go();
                break;
            case AP_TERM:
                /* Asked to end by a shutdown: the same question closing
                 * the window asks -- and Cancel is a refusal the one that
                 * asked is told about, AP_TFAIL (phase 123). */
                done = let_go();
                if (!done) {
                    WORD f[8] = { AP_TFAIL, 1, 0, 0, 0, 0, 0, 0 };
                    shel_write(SWM_AESMSG, 0, 0, (const char *)f, 0);
                }
                break;
            case WM_MOVED:
            case WM_SIZED:
                if (msgb[3] == wh) {
                    WORD was = rows, wasc = cols;
                    place(msgb[4], msgb[5], msgb[6], msgb[7], dy);
                    if (follow() || rows != was || cols != wasc)
                        redraw_all();
                    set_slider();
                }
                break;
            case WM_FULLED:
                if (msgb[3] == wh) {
                    WORD cx, cy, cw, ch;
                    wind_get(wh, WF_CURRXYWH, &cx, &cy, &cw, &ch);
                    if (cx == dx && cy == dy && cw == dw && ch == dh)
                        wind_get(wh, WF_PREVXYWH, &cx, &cy, &cw, &ch);
                    else
                        cx = dx, cy = dy, cw = dw, ch = dh;
                    place(cx, cy, cw, ch, dy);
                    follow();
                    set_slider();
                    redraw_all();
                }
                break;
            case WM_ARROWED:
                if (msgb[3] == wh)
                    arrowed(msgb[4]);
                break;
            case WM_VSLID:
                if (msgb[3] == wh && ed.lines > (uint16_t)rows)
                    view_from((long)msgb[4] * (long)(ed.lines - rows) / 1000L);
                break;
            default:
                break;
            }
        }
        if ((ev & MU_KEYBD) && !done)
            done = do_key(ks, kr);
        if ((ev & MU_BUTTON) && !done && wind_find(mx, my) == wh)
            click(mx, my, ks);
    }
    if (wh >= 0) {
        wind_close(wh);
        wind_delete(wh);
    }
    menu_bar(menu, 0);
    v_clsvwk(vh);
    rsrc_free();
    appl_exit();
    return 0;
}
