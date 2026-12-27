/* deskfun.c -- what the File menu does to files: a new folder, and
 * delete.
 *
 * The shape is the donor's deskfun.c (fun_mkdir, fun_del) and
 * deskdir.c (d_doop): one path buffer, mutated in place as the walk
 * goes down and back up, and a DTA per level.  Our GEMDOS keeps a
 * search's state in a slot owned by the DTA that started it
 * (src/sys/gemdos.c), exactly as the ST keeps it in the DTA itself, so
 * a folder inside a folder is a nested Fsfirst/Fsnext and the outer
 * search survives it -- provided each level sets its own DTA, which is
 * what the donor allocates one for.  MAX_DELLEVEL of them are in the
 * far arena (deskwin.c); the walk refuses to go deeper, as the donor
 * does at eight.
 *
 * A delete counts first and then deletes, so the dialog can say what
 * it is about to do and count down as it does it -- the donor's
 * OP_COUNT pass followed by OP_DELETE, with its ADCPALER dialog.
 *
 * Show info (fun_info, the donor's deskinf.c inf_file_folder) is the
 * same dialog machinery pointed at one item: what it is, and the two
 * things about it a person can change here -- its name, which makes
 * this the desktop's rename, and its read-only bit.
 */
#include "portab.h"
#include "desk.h"

/* The path an operation works on: "A:\SUB\*.*", the "*.*" replaced by
 * the name being worked on and put back afterwards.  One, and near,
 * because an operation is never nested and the stack is the desktop's
 * scarcest memory (docs/phase14.md, milestone 6). */
static char op_path[LEN_ZPATH];

/* -- what the desktop says --------------------------------------------- */

/* An alert whose text is a free string of DESKTOP.RSC, by index (the
 * donor's fun_alert).  No string a person reads is in the C: a literal
 * cannot be translated, and the resource is where a translator can
 * reach it -- rsrc_gaddr answers a bank-$00 address, which is what
 * form_alert wants (docs/shipping.md).  The one exception is the alert
 * that says the resource is missing (desktop.c). */
WORD fun_alert(WORD defbut, WORD stnum)
{
    FPTR(char) str;

    rsrc_gaddr(R_STRING, stnum, (GEMADDR *)&str);
    return form_alert(defbut, str);
}

/* -- strings ----------------------------------------------------------- */

static char *put_str(char *d, const char *s)
{
    while ((*d = *s++) != 0)
        d++;
    return d;
}

/* Two paths, the same or not.  The listings and the specs are the
 * DOS's own upper case, so a plain comparison is the right one. */
static WORD same_path(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (WORD)(*a == *b);
}

static char *put_far(char *d, FPTR(const char) s)
{
    while ((*d = FNEXT(char, s)) != 0)
        d++;
    return d;
}

/* -- the dialogs' fields (the donor's deskinf.c) ------------------------ */

static FPTR(TEDINFO) ted_of(GEMTREE tree, WORD obj)
{
    return FP_OF(TEDINFO, (uint32_t)TGET(tree, obj, ob_spec.index));
}

static void inf_sset(GEMTREE tree, WORD obj, const char *str)
{
    FPTR(TEDINFO) ted = ted_of(tree, obj);
    FPTR(char) text = FP_OF(char, (uint32_t)FGET(TEDINFO, ted, te_ptext));
    WORD len = FGET(TEDINFO, ted, te_txtlen);   /* its own local, then the
                                                 * arithmetic: cc65816 drops
                                                 * the load otherwise
                                                 * (tools/ccbug, rule 5) */
    WORD n = (WORD)(len - 1);

    while (n-- > 0 && *str)
        FPUTN(char, text, *str++);
    FPUT(char, text, 0, 0);
}

static void inf_sget(GEMTREE tree, WORD obj, char *str)
{
    put_far(str, FP_OF(const char, (uint32_t)FGET(TEDINFO, ted_of(tree, obj), te_ptext)));
}

/* The number at the right of the field, the donor's "%*lu". */
static void inf_numset(GEMTREE tree, WORD obj, LONG value)
{
    FPTR(TEDINFO) ted = ted_of(tree, obj);
    FPTR(char) text = FP_OF(char, (uint32_t)FGET(TEDINFO, ted, te_ptext));
    WORD len = FGET(TEDINFO, ted, te_txtlen);   /* rule 5, as above: the
                                                 * field into a local, then
                                                 * the subtraction */
    WORD i = (WORD)(len - 1);

    FPUT(char, text, i, 0);
    do {
        --i;
        FPUT(char, text, i, (char)('0' + (WORD)(value % 10)));
        value /= 10;
    } while (value && i > 0);
    while (i > 0) {
        --i;
        FPUT(char, text, i, ' ');
    }
}

/* Two digits at `at`, as a date's fields are written. */
static void inf_two(char *at, WORD v)
{
    at[0] = (char)('0' + (WORD)((v / 10) % 10));
    at[1] = (char)('0' + (WORD)(v % 10));
}

/* The stamp a directory entry carries, into the ten places its field
 * scatters: day, month, year, hour, minute.  The ORDER is the one thing
 * in the line a translation cannot move -- the separators are the
 * resource's, the order is here -- where the donor picks it from the
 * country the ROM was built for (deskinf.c inf_dttm, datestr). */
static void inf_dttm(GEMTREE tree, WORD obj, UWORD date, UWORD time)
{
    char places[11];

    inf_two(places + 0, (WORD)(date & 0x1F));           /* day */
    inf_two(places + 2, (WORD)((date >> 5) & 0x0F));    /* month */
    inf_two(places + 4, (WORD)(((date >> 9) + 80) % 100));
    inf_two(places + 6, (WORD)((time >> 11) & 0x1F));   /* hour */
    inf_two(places + 8, (WORD)((time >> 5) & 0x3F));    /* minute */
    places[10] = 0;
    inf_sset(tree, obj, places);
}

/* "ONE.TXT" -> the eleven places "________.___" scatters, "ONE     TXT"
 * (the donor's fmt_str, util/optimize.c).  A name with no extension is
 * NOT padded out -- "SUB" stays three characters -- because the places
 * left over are where the edit cursor then sits, ready to be typed
 * into rather than backspaced through. */
static void fmt_name(FPTR(const char) name, char *places)
{
    WORD i, j = 0;

    for (i = 0; FAT(const char, name, i) && FAT(const char, name, i) != '.'; i++)
        if (j < 8)
            places[j++] = FAT(const char, name, i); /* excess before the dot is eaten */
    if (FAT(const char, name, i) == '.') {
        i++;
        while (j < 8)
            places[j++] = ' ';
        while (j < 11 && FAT(const char, name, i))
            places[j++] = FAT(const char, name, i++);
    }
    places[j] = 0;
}

/* ...and back (unfmt_str): a blank place is not part of the name, in
 * the extension as well as in the name, and an extension of nothing but
 * blanks takes its dot with it. */
static void unfmt_name(const char *places, char *name)
{
    WORD i, j = 0, dot;

    for (i = 0; places[i] && i < 8; i++)
        if (places[i] != ' ')
            name[j++] = places[i];
    if (places[i]) {
        dot = j;
        name[j++] = '.';
        for (; places[i]; i++)
            if (places[i] != ' ')
                name[j++] = places[i];
        if (j == (WORD)(dot + 1))
            j = dot;
    }
    name[j] = 0;
}

/* Which of the two buttons after ok is selected: 0 for it, 1 for the
 * next (the donor's inf_what through inf_gindex), the state cleared. */
static WORD inf_what(GEMTREE tree, WORD ok)
{
    WORD i;

    for (i = 0; i < 2; i++)
        if (TGET(tree, ok + i, ob_state) & SELECTED) {
            TSET(tree, ok + i, ob_state, NORMAL);
            return (WORD)(i == 0);
        }
    return 0;
}

/* -- the dialog on the screen ------------------------------------------ */

static GRECT dlg;

static void fun_start(GEMTREE tree)
{
    form_center(tree, &dlg.g_x, &dlg.g_y, &dlg.g_w, &dlg.g_h);
    form_dial(FMD_START, 0, 0, 0, 0, dlg.g_x, dlg.g_y, dlg.g_w, dlg.g_h);
    objc_draw(tree, ROOT, MAX_DEPTH, dlg.g_x, dlg.g_y, dlg.g_w, dlg.g_h);
}

static void fun_end(void)
{
    form_dial(FMD_FINISH, 0, 0, 0, 0, dlg.g_x, dlg.g_y, dlg.g_w, dlg.g_h);
}

/* One field of a dialog already on the screen (the donor's draw_fld). */
#ifdef __CALYPSI_TARGET_6502__
/* 0, and volatile: cc6502 5.18 and 5.19 pass fun_fld's own tree on to
 * objc_offset with _Zp still its scratch, beside the addresses of t's
 * fields (b6asm found it once it scanned the desktop; src/aes/objc.c's
 * ob_zero and src/apps/fujinet.c's fj_zero are the same cure). */
static volatile uint8_t fun_zero;
#define FUN_FWD(t)  ((GEMTREE)((uint32_t)(t) | fun_zero))
#else
#define FUN_FWD(t)  (t)
#endif

static void fun_fld(GEMTREE tree, WORD obj)
{
    GRECT t;

    objc_offset(FUN_FWD(tree), obj, &t.g_x, &t.g_y);
    t.g_w = TGET(tree, obj, ob_width);
    t.g_h = TGET(tree, obj, ob_height);
    objc_draw(tree, obj, MAX_DEPTH, t.g_x, t.g_y, t.g_w, t.g_h);
}

/* -- the path, down and back up (the donor's deskdir.c) ---------------- */

/* The last component of the path: "A:\SUB\*.*" -> the "*.*". */
static char *path_tail(char *path)
{
    char *p = path, *last = path;

    while (*p)
        if (*p++ == '\\')
            last = p;
    return last;
}

/* "A:\SUB\*.*" -> "A:\SUB\NAME", and the tail to put "*.*" back at. */
static char *add_fname(char *path, FPTR(const char) name)
{
    char *tail = path_tail(path);

    put_far(tail, name);
    return tail;
}

/* ...and the same from a name in bank $00, which is where a name typed
 * into a dialog is. */
static char *add_name(char *path, const char *name)
{
    char *tail = path_tail(path);

    put_str(tail, name);
    return tail;
}

static void set_all_files(char *tail)
{
    put_str(tail, "*.*");
}

/* "A:\SUB\*.*" -> "A:\SUB\NAME\*.*", FALSE if that will not fit. */
static WORD add_path(char *path, FPTR(const char) name)
{
    char *tail = path_tail(path);
    char *end = put_far(tail, name);

    if ((WORD)(end - path) + 5 > LEN_ZPATH) {
        set_all_files(tail);
        return FALSE;
    }
    *end++ = '\\';
    set_all_files(end);
    return TRUE;
}

/* ...and back: "A:\SUB\NAME\*.*" -> "A:\SUB\*.*". */
static void sub_path(char *path)
{
    char *p = path_tail(path);

    if (p - path > 3) {                         /* not "A:\" itself */
        p--;                                    /* over the separator */
        while (p > path && p[-1] != '\\')
            p--;
        set_all_files(p);
    }
}

/* -- the walk ----------------------------------------------------------- */

/* One of the dialog's two counters, ticked down as the walk goes. */
static void op_count(WORD field, LONG left)
{
    inf_numset(G.a_delete, field, left);
    fun_fld(G.a_delete, field);
}

/* Delete one file, alerting when the DOS refuses. */
static WORD del_file(void)
{
    if (Fdelete(op_path) == E_OK)
        return TRUE;
    fun_alert(1, STDELFIL);
    return FALSE;
}

/* -- copying and moving (the donor's deskfun.c and deskdir.c) ---------- */

/* Where the operation is going: the same shape as op_path, kept in step
 * with it as the walk goes down and back up.  A copy is two paths, and
 * that is the only difference between it and the delete above. */
static char dst_path[LEN_ZPATH];

/* The directory dst_path names, without the "*.*" on the end.  Made
 * when a copy walks into a folder that is not there yet; a folder that
 * IS there is not an error -- copying over an existing tree is what a
 * second copy of the same thing means. */
static WORD make_dir(void)
{
    char *tail = path_tail(dst_path);
    LONG ret;

    /* "A:\\DIR\\*.*" -> "A:\\DIR": the separator goes as well, since a
     * DOS takes a directory by its name and not as a path to nothing. */
    tail[-1] = 0;
    ret = Dcreate(dst_path);
    tail[-1] = '\\';
    set_all_files(tail);
    if (ret == E_OK || ret == EACCDN)        /* it was already there */
        return TRUE;
    fun_alert(1, STFOFAIL);
    return FALSE;
}

/* One file, op_path to dst_path, through the arena's buffer.  A copy
 * that stops half way leaves nothing behind: a truncated file looks
 * like a whole one to everything that reads it afterwards. */
/* THE NAME IS TAKEN: what to do about it.  Set preferences' Overwrite
 * off, it is replaced, as it always was; on, the TOS desktop's NAME
 * CONFLICT -- the name there, the copy's name to edit, and Copy (under
 * the name in the field: the same one replaces), Skip or Stop.  Tested
 * with Fopen rather than Fsfirst, which would take the walk's DTA.
 *
 * The dialog is PREFS.RSC's, loaded over the desktop's for as long as
 * it is up, and the operation's own dialog -- DESKTOP.RSC's, on the
 * screen under it -- is drawn again after.  CF_COPY, CF_SKIP, CF_STOP. */
#define CF_COPY 0
#define CF_SKIP 1
#define CF_STOP 2
static WORD copy_conflict(void)
{
    GEMTREE tree;
    GRECT d;
    char places[LEN_ZFNAME], name[LEN_ZFNAME], *tail;
    LONG fd;
    WORD ret;

    for (;;) {
        fd = Fopen(dst_path, 0);
        if (fd < 0)
            return CF_COPY;                     /* free: copy */
        Fclose((WORD)fd);
        if (!desk_asks(CNF_OVERWRITE))
            return CF_COPY;                     /* replaced, unasked */
        if (!rsrc_load("PREFS.RSC"))
            return CF_STOP;
        rsrc_gaddr(R_TREE, ADCNFBOX, (GEMADDR *)&tree);
        tail = path_tail(dst_path);
        fmt_name(FP_NEAR(const char, tail), places);
        inf_sset(tree, NCOLD, places);
        inf_sset(tree, NCNEW, places);
        form_center(tree, &d.g_x, &d.g_y, &d.g_w, &d.g_h);
        form_dial(FMD_START, 0, 0, 0, 0, d.g_x, d.g_y, d.g_w, d.g_h);
        objc_draw(tree, ROOT, MAX_DEPTH, d.g_x, d.g_y, d.g_w, d.g_h);
        ret = (WORD)(form_do(tree, NCNEW) & 0x7FFF);
        TSET(tree, ret, ob_state, NORMAL);
        inf_sget(tree, NCNEW, places);
        form_dial(FMD_FINISH, 0, 0, 0, 0, d.g_x, d.g_y, d.g_w, d.g_h);
        rsrc_free();                            /* the nested one */
        objc_draw(G.a_delete, ROOT, MAX_DEPTH, dlg.g_x, dlg.g_y,
                  dlg.g_w, dlg.g_h);           /* the operation's, again */
        if (ret == NCSKIP)
            return CF_SKIP;
        if (ret != NCCOPY)
            return CF_STOP;
        unfmt_name(places, name);
        if (!name[0])
            return CF_SKIP;
        if (same_path(name, tail))
            return CF_COPY;                     /* the same name: replace */
        put_str(tail, name);                    /* a new one: ask again if
                                                 * that is taken too */
    }
}

static WORD copy_file(void)
{
    LONG in, out, got, put;
    FPTR(char) buf = G.g_copybuf;
    WORD ok = TRUE;

    in = Fopen(op_path, 0)      /* read */;
    if (in < 0) {
        fun_alert(1, STCPYFIL);
        return FALSE;
    }
    out = Fcreate(dst_path, 0);
    if (out < 0) {
        Fclose((WORD)in);
        fun_alert(1, STCPYFIL);
        return FALSE;
    }
    for (;;) {
        got = Fread((WORD)in, (LONG)COPY_BUF, buf);
        if (got <= 0) {
            if (got < 0)
                ok = FALSE;
            break;
        }
        put = Fwrite((WORD)out, got, buf);
        if (put != got) {
            fun_alert(1, STDISKFU);
            ok = FALSE;
            break;
        }
        if (got < (LONG)COPY_BUF)               /* that was the end of it */
            break;
    }
    Fclose((WORD)in);
    Fclose((WORD)out);
    if (!ok) {
        Fdelete(dst_path);          /* half a file is worse than none */
        return FALSE;
    }
    return TRUE;
}

/* The file at op_path, copied to dst_path and -- for a move -- taken
 * away afterwards.  A move that comes here is a copy and a delete:
 * SpartaDOS renames nothing into another directory, and two drives are
 * not one.  On one G4DOS drive move_name renames it instead (phase 152),
 * and comes here only when the name is taken there. */
static WORD copy_one(WORD op)
{
    switch (copy_conflict()) {                  /* the name taken? */
    case CF_SKIP:
        return TRUE;                            /* nothing copied, and for a
                                                 * move nothing taken away */
    case CF_STOP:
        return FALSE;
    default:
        break;
    }
    if (!copy_file())
        return FALSE;
    if (op == OP_MOVE && !del_file())
        return FALSE;
    return TRUE;
}

/* One level of the walk.  op_path ends in "*.*", and for a copy or a
 * move dst_path does too, kept in step with it step for step.
 *
 *   OP_COUNT    add the entries up, so the dialog can say what it will do
 *   OP_DELETE   delete them, a folder after its contents
 *   OP_COPY     copy them, a folder BEFORE its contents (it has to be
 *               there to copy into)
 *   OP_MOVE     the same, and take the original away behind it
 *
 * FALSE when something stopped it, and then the paths are left where
 * they stopped -- the caller is stopping too. */
static WORD walk(WORD level, WORD op)
{
    FPTR(DTA) dta;
    LONG ret;
    char *tail, *dtail;

    if (level >= MAX_DELLEVEL) {
        fun_alert(1, STFO8DEE);
        return FALSE;
    }
    dta = FIDX(DTA, G.g_opdta, level);
    Fsetdta(dta);
    ret = Fsfirst(op_path, FA_SUBDIR);
    while (ret == E_OK) {
        if (FAT(char, FARR(DTA, dta, d_fname), 0) != '.') {           /* "." and ".." */
            if (FGET(DTA, dta, d_attrib) & FA_SUBDIR) {
                if (!add_path(op_path, FARR(DTA, dta, d_fname))) {
                    fun_alert(1, STDEEPPA);
                    return FALSE;
                }
                if (op == OP_COPY || op == OP_MOVE) {
                    if (!add_path(dst_path, FARR(DTA, dta, d_fname))) {
                        fun_alert(1, STDEEPPA);
                        return FALSE;
                    }
                    if (!make_dir())
                        return FALSE;
                }
                if (!walk((WORD)(level + 1), op))
                    return FALSE;
                sub_path(op_path);
                if (op == OP_COPY || op == OP_MOVE)
                    sub_path(dst_path);
                Fsetdta(dta);                   /* this level's own again */
                tail = add_fname(op_path, FARR(DTA, dta, d_fname));
                if (op == OP_COUNT) {
                    G.g_ndirs++;
                } else if (op == OP_COPY) {
                    G.g_ndirs--;
                    op_count(CDFOLDS, G.g_ndirs);
                } else {                        /* delete, and move's tail */
                    if (Ddelete(op_path) != E_OK) {
                        fun_alert(1, STDELDIR);
                        return FALSE;
                    }
                    G.g_ndirs--;
                    op_count(CDFOLDS, G.g_ndirs);
                }
                set_all_files(tail);
            } else {
                tail = add_fname(op_path, FARR(DTA, dta, d_fname));
                if (op == OP_COUNT) {
                    G.g_nfiles++;
                    G.g_opsize += FGET(DTA, dta, d_length);    /* what Show info calls
                                                     * a folder's size */
                } else if (op == OP_DELETE) {
                    if (!del_file())
                        return FALSE;
                    G.g_nfiles--;
                    op_count(CDFILES, G.g_nfiles);
                } else {
                    dtail = add_fname(dst_path, FARR(DTA, dta, d_fname));
                    if (!copy_one(op))
                        return FALSE;
                    set_all_files(dtail);
                    G.g_nfiles--;
                    op_count(CDFILES, G.g_nfiles);
                }
                set_all_files(tail);
            }
        }
        ret = Fsnext();
    }
    return TRUE;
}

/* -- moving by name (phase 152) ---------------------------------------- */

/* What the drive `spec` is on can do with folders: GEMDOS's Dcaps, which
 * a gem4xe before phase 152 does not have -- nothing, then. */
static WORD drive_caps(const char *spec)
{
    LONG c = Dcaps((WORD)(spec[0] - 'A' + 1));

    return (WORD)(c < 0 ? 0 : c);
}

/* A FOLDER RENAMED OR MOVED: every window open on it or inside it follows,
 * `from` and `to` the folder's paths with no "*.*" -- "A:\OLD" and
 * "A:\NEW\OLD".  The prefix is put right in place.  A window whose path
 * would no longer fit is left, and reads as gone. */
static void win_follow(const char *from, const char *to)
{
    WORD i, k, n, m, len;

    for (n = 0; from[n]; n++)
        ;
    for (m = 0; to[m]; m++)
        ;
    for (i = 0; i < NUM_WNODES; i++) {
        WNODE *pw = &G.g_wlist[i];
        char *s = pw->w_path.p_spec;

        if (pw->w_id <= 0)
            continue;
        for (k = 0; k < n && s[k] == from[k]; k++)
            ;
        if (k < n || s[n] != '\\')
            continue;                           /* not in that folder */
        for (len = n; s[len]; len++)
            ;
        if (len - n + m >= LEN_ZPATH)
            continue;
        if (m > n)                              /* the rest moves right, */
            for (k = len; k >= n; k--)          /* its NUL first */
                s[k + m - n] = s[k];
        else if (m < n)                         /* ...or left */
            for (k = n; k <= len; k++)
                s[k + m - n] = s[k];
        for (k = 0; k < m; k++)
            s[k] = to[k];
        win_rebld(pw);
    }
}

/* Is `dest` (a path ending in "*.*") the folder `name` of `spec`'s
 * directory, or inside it?  The donor's source_is_parent.  op_path is the
 * scratch, as everywhere here. */
static WORD in_itself(const char *spec, FPTR(const char) name, const char *dest)
{
    WORD k, n;

    put_str(op_path, spec);
    if (!add_path(op_path, name))
        return FALSE;                           /* too deep to be a prefix */
    n = (WORD)(path_tail(op_path) - op_path);   /* "A:\SUB\NAME\" */
    for (k = 0; k < n && dest[k] == op_path[k]; k++)
        ;
    return (WORD)(k == n);
}

/* A MOVE BY NAME: op_path's directory and dst_path's are on one drive that
 * moves (Dcaps), so the item goes in one Frename -- a folder and all it
 * holds, where the walk would copy every file and delete it after.  TRUE
 * when it went; FALSE to copy instead: the name is taken there, which the
 * copy's own questions deal with, or the DOS would not.  The counters go
 * down by what went, a folder's contents counted again where they are
 * now. */
static WORD move_name(FPTR(const FNODE) pf)
{
    LONG files, dirs;
    WORD n;

    add_fname(op_path, FARR(FNODE, pf, f_name));
    add_fname(dst_path, FARR(FNODE, pf, f_name));
    Fsetdta(FIDX(DTA, G.g_opdta, 0));
    if (Fsfirst(dst_path, FA_SUBDIR) == E_OK)
        return FALSE;                           /* taken: the copy asks */
    if (Frename(op_path, dst_path) != E_OK)
        return FALSE;
    if (!(FGET(FNODE, pf, f_attr) & FA_SUBDIR)) {
        G.g_nfiles--;
        op_count(CDFILES, G.g_nfiles);
        return TRUE;
    }
    win_follow(op_path, dst_path);
    files = G.g_nfiles;
    dirs = G.g_ndirs;
    G.g_nfiles = 0;
    G.g_ndirs = 0;
    put_str(op_path, dst_path);                 /* "A:\DEST\NAME\*.*" */
    for (n = 0; op_path[n]; n++)
        ;
    if (n + 5 <= LEN_ZPATH) {
        op_path[n] = '\\';
        set_all_files(op_path + n + 1);
        walk(0, OP_COUNT);
    }
    G.g_nfiles = files - G.g_nfiles;
    G.g_ndirs = dirs - G.g_ndirs - 1;
    op_count(CDFILES, G.g_nfiles);
    op_count(CDFOLDS, G.g_ndirs);
    return TRUE;
}

/* -- the two operations ------------------------------------------------- */

/* A dialog's title, from a free string of the resource, and centred on
 * the box then rather than placed in the file: the donor's align_title
 * (deskmain.c), which moves the object rather than padding the string,
 * so a title of any length -- a translated one included -- sits in the
 * middle.  Only ob_x moves; the width the resource gave it is the
 * longest title's, so nothing clips. */
static void dlg_title(GEMTREE tree, WORD obj, WORD stnum)
{
    FPTR(char) str;
    WORD len;

    rsrc_gaddr(R_STRING, stnum, (GEMADDR *)&str);
    TSET(tree, obj, ob_spec.index, (LONG)(uint32_t)FP_OF(char, str));
    for (len = 0; FAT(char, str, len); len++)
        ;
    len = (WORD)(len * G.g_wchar);
    if (len > TGET(tree, ROOT, ob_width))
        len = TGET(tree, ROOT, ob_width);
    TSET(tree, obj, ob_x, (WORD)((TGET(tree, ROOT, ob_width) - len) / 2));
}

/* The operation dialog serves all three and says which one it is from a
 * string of the resource -- a title in the C could not be translated
 * (docs/shipping.md).  The donor has a dialog each; one and a title is
 * the same dialog with less of DESKTOP.RSC spent on it. */
/* ON THE 6502 the rest of this file is a second bank: the whole is ~17 KB
 * of 6502 code with its veneers (docs/6502.md, 5c-3).  Nothing elsewhere. */
BANK_TEXT("pb7")

static void op_title(WORD op)
{
    WORD stnum = (op == OP_COPY) ? STCPYTTL
               : (op == OP_MOVE) ? STMOVTTL : STDELTTL;

    dlg_title(G.a_delete, CDTITLE, stnum);
}

/* Where a drop landed, as a path ending in "*.*": a window's own
 * directory, a folder in one, or a drive's root on the desk.  FALSE if
 * it landed on nothing that can hold a file. */
static WORD drop_path(WORD dst_wh, WORD dst_obj, char *path)
{
    WNODE *pd;
    FPTR(FNODE) pf;

    if (dst_wh == DESKWH) {
        WORD drive = (WORD)icon_letter(dst_obj);

        if (!drive)
            return FALSE;                       /* the trash: not a place */
        path[0] = (char)drive;
        path[1] = ':';
        path[2] = '\\';
        path[3] = 0;
        set_all_files(path + 3);
        return TRUE;
    }
    pd = win_find(dst_wh);
    if (!pd)
        return FALSE;
    put_str(path, pd->w_path.p_spec);
    if (!dst_obj)                               /* the window's own directory */
        return TRUE;
    pf = win_fnode(pd, dst_obj);
    if (!pf || !(FGET(FNODE, pf, f_attr) & FA_SUBDIR))       /* onto a file: no */
        return FALSE;
    return add_path(path, FARR(FNODE, pf, f_name));
}

/* An item dragged out of pw and let go somewhere.  SHIFT makes it a
 * move: the ST does that with CONTROL, which POKEY cannot see unless a
 * key is down with it (SKSTAT reports the shift key alone and nothing
 * else), so the one modifier this machine can be asked about while the
 * button is held is the one it uses.
 *
 * The shape is fun_del's, because it is the same three passes: count
 * what is selected, ask, then do it with the counters ticking down. */
void fun_file2any(WNODE *pw, WORD dst_wh, WORD dst_obj, WORD kstate)
{
    GEMTREE tree = G.a_delete;
    FPTR(FNODE) pf;
    char dest[LEN_ZPATH];
    WORD i, ok, op, chose = FALSE, byname;

    op = (kstate & (MODE_LSHIFT | MODE_RSHIFT)) ? OP_MOVE : OP_COPY;
    if (dst_wh == DESKWH && icon_trash(dst_obj)) {
        fun_del(pw);                            /* the trash */
        return;
    }
    if (!drop_path(dst_wh, dst_obj, dest))
        return;

    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        if (FGET(FNODE, pf, f_flags) & F_SELECTED)
            chose = TRUE;
    if (!chose) {
        fun_alert(1, STNOTHIN);
        return;
    }
    if (same_path(dest, pw->w_path.p_spec)) {   /* where it already is */
        fun_alert(1, STSAMEPL);
        return;
    }
    pf = pw->w_path.p_flist;                    /* ...or inside itself */
    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        if ((FGET(FNODE, pf, f_flags) & F_SELECTED) && (FGET(FNODE, pf, f_attr) & FA_SUBDIR)
            && in_itself(pw->w_path.p_spec, FARR(FNODE, pf, f_name), dest)) {
            fun_alert(1, STINSELF);
            return;
        }
    /* A move on one drive that moves goes by name (move_name), item by
     * item, and an item that will not falls back on the copy. */
    byname = (WORD)(op == OP_MOVE && dest[0] == pw->w_path.p_spec[0]
                    && (drive_caps(dest) & DC_MOVE));

    desk_busy(TRUE);                            /* what it will do */
    G.g_nfiles = 0;
    G.g_ndirs = 0;
    ok = TRUE;
    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count && ok; i++, FINC(FNODE, pf)) {
        if (!(FGET(FNODE, pf, f_flags) & F_SELECTED))
            continue;
        put_str(op_path, pw->w_path.p_spec);
        if (FGET(FNODE, pf, f_attr) & FA_SUBDIR) {
            if (!add_path(op_path, FARR(FNODE, pf, f_name))) {
                fun_alert(1, STDEEPPA);
                ok = FALSE;
                break;
            }
            ok = walk(0, OP_COUNT);
            G.g_ndirs++;
        } else {
            G.g_nfiles++;
        }
    }
    desk_busy(FALSE);
    if (!ok)
        return;

    op_title(op);                               /* ...and ask -- unless
                                                 * Set preferences said not
                                                 * to, when the counts are
                                                 * shown and it goes ahead */
    inf_numset(tree, CDFILES, G.g_nfiles);
    inf_numset(tree, CDFOLDS, G.g_ndirs);
    fun_start(tree);
    if (desk_asks(CNF_COPY)) {
        form_do(tree, 0);
        ok = inf_what(tree, CDOK);
        if (!ok) {
            fun_end();
            op_title(OP_DELETE);
            return;
        }
    }

    desk_busy(TRUE);                            /* ...and do it */
    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count && ok; i++, FINC(FNODE, pf)) {
        char *tail, *dtail;

        if (!(FGET(FNODE, pf, f_flags) & F_SELECTED))
            continue;
        put_str(op_path, pw->w_path.p_spec);
        put_str(dst_path, dest);
        if (byname) {
            if (move_name(pf))
                continue;
            put_str(op_path, pw->w_path.p_spec);    /* the copy, then */
            put_str(dst_path, dest);
        }
        if (FGET(FNODE, pf, f_attr) & FA_SUBDIR) {
            add_path(op_path, FARR(FNODE, pf, f_name));      /* both fitted at the count */
            if (!add_path(dst_path, FARR(FNODE, pf, f_name)) || !make_dir())
                break;
            ok = walk(0, op);
            if (!ok)
                break;
            sub_path(op_path);
            sub_path(dst_path);
            tail = add_fname(op_path, FARR(FNODE, pf, f_name));
            if (op == OP_MOVE && Ddelete(op_path) != E_OK) {
                fun_alert(1, STDELDIR);
                break;
            }
            G.g_ndirs--;
            op_count(CDFOLDS, G.g_ndirs);
            set_all_files(tail);
        } else {
            tail = add_fname(op_path, FARR(FNODE, pf, f_name));
            dtail = add_fname(dst_path, FARR(FNODE, pf, f_name));
            if (!copy_one(op))
                break;
            set_all_files(dtail);
            set_all_files(tail);
            G.g_nfiles--;
            op_count(CDFILES, G.g_nfiles);
        }
    }
    desk_busy(FALSE);
    fun_end();
    op_title(OP_DELETE);                        /* as the resource has it */
    win_rebld(pw);
    {                                           /* and the other end of it */
        WNODE *pd = (dst_wh == DESKWH) ? 0 : win_find(dst_wh);
        if (pd && pd != pw)
            win_rebld(pd);
    }
}

/* File -> New folder: the name in a dialog, Dcreate, the window read
 * again.  Nothing is returned: an operation on files never ends the
 * desktop's loop -- only a program run from an icon does (do_open). */
void fun_mkdir(WNODE *pw)
{
    GEMTREE tree = G.a_mkdir;
    char name[LEN_ZFNAME], made[LEN_ZFNAME];
    WORD i;

    put_str(op_path, pw->w_path.p_spec);
    inf_sset(tree, MKNAME, "");
    fun_start(tree);
    form_do(tree, 0);
    fun_end();
    if (!inf_what(tree, MKOK))                  /* Cancel */
        return;

    inf_sget(tree, MKNAME, name);
    unfmt_name(name, made);                     /* the places, then a dot
                                                 * before the extension */
    if (!made[0])
        return;

    add_name(op_path, made);
    desk_busy(TRUE);
    i = (WORD)(Dcreate(op_path) == E_OK);
    desk_busy(FALSE);
    if (!i) {
        fun_alert(1, STFOFAIL);
        return;
    }
    win_rebld(pw);
}

/* File -> DOS command: a line for the DOS's command processor, typed
 * into the dialog that lives beside the chooser in PREFS.RSC (desktop.c
 * do_prefs says why that file), and run by deskcmd.c, which shows what
 * it printed.  Nothing is returned: the desktop's loop goes on. */
/* ASK FOR ONE LINE, in the dialog that lives beside the chooser in
 * PREFS.RSC.  Two callers want exactly this and they want it identically:
 * File -> DOS command, and a .TTP, which by definition is a program that
 * Takes Parameters and so must be asked for them before it runs.
 *
 * `line` is LEN_ZCMD.  TRUE when OK was pressed and something was typed;
 * the trailing blanks the edit field pads with are cut here, so a caller
 * never sees them.  The resource is loaded over the desktop's and freed
 * again before returning, which is why the dialog costs the pool nothing
 * at rest (src/aes/rsrc.c nests it). */
WORD fun_askline(char *line)
{
    GEMTREE tree;
    WORD ok, n;

    if (!rsrc_load("PREFS.RSC")) {
        fun_alert(1, STNOPREF);
        return FALSE;
    }
    rsrc_gaddr(R_TREE, ADCMDBOX, (GEMADDR *)&tree);
    inf_sset(tree, CMLINE, "");
    fun_start(tree);
    form_do(tree, CMLINE);
    fun_end();
    ok = inf_what(tree, CMOK);
    if (ok)
        inf_sget(tree, CMLINE, line);
    rsrc_free();                                /* the nested one */
    if (!ok)
        return FALSE;
    for (n = 0; line[n]; n++)                   /* less the field's padding */
        ;
    while (n > 0 && line[n - 1] == ' ')
        line[--n] = 0;
    return (WORD)(n != 0);
}

/* Options -> Install application: the program selected in the top
 * window, and the type of document it edits (src/desk/deskwin.c keeps
 * the list and saves it in DESKTOP.INF).  The dialog lives in PREFS.RSC,
 * loaded over the desktop's while it is up.  Install with an empty type
 * is Remove. */
void fun_install(WNODE *pw)
{
    GEMTREE tree;
    FPTR(FNODE) pf = 0;
    char places[LEN_ZFNAME], path[LEN_ZPATH], ext[4];
    const char *spec;
    WORD i, n, k, ret;

    if (!rsrc_load("PREFS.RSC")) {
        fun_alert(1, STNOPREF);
        return;
    }
    if (pw) {
        pf = pw->w_path.p_flist;
        for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
            if (FGET(FNODE, pf, f_flags) & F_SELECTED)
                break;
        if (i >= pw->w_path.p_count || !win_isprog(pf))
            pf = 0;
    }
    if (!pf) {
        fun_alert(1, STAPPSEL);                 /* PREFS.RSC's own string */
        rsrc_free();
        return;
    }
    spec = pw->w_path.p_spec;                   /* "A:\SUB\*.*": the path */
    n = spec_dirlen(spec);
    for (k = 0; FAT(char, FARR(FNODE, pf, f_name), k); k++)
        ;
    if (n + k >= LEN_ZPATH) {
        rsrc_free();
        return;
    }
    for (i = 0; i < n; i++)
        path[i] = spec[i];
    for (k = 0; FAT(char, FARR(FNODE, pf, f_name), k); k++)
        path[i++] = FAT(char, FARR(FNODE, pf, f_name), k);
    path[i] = 0;

    rsrc_gaddr(R_TREE, ADAPPBOX, (GEMADDR *)&tree);
    fmt_name(FARR(FNODE, pf, f_name), places);
    inf_sset(tree, AANAME, places);
    app_typeof(path, ext);
    inf_sset(tree, AATYPE, ext);
    fun_start(tree);
    ret = (WORD)(form_do(tree, AATYPE) & 0x7FFF);
    fun_end();
    TSET(tree, ret, ob_state, NORMAL);
    if (ret == AAOK || ret == AARMV) {
        ext[0] = 0;
        if (ret == AAOK) {
            inf_sget(tree, AATYPE, places);
            for (i = 0, k = 0; places[i] && k < 3; i++)
                if (places[i] != ' ')
                    ext[k++] = places[i];
            ext[k] = 0;
        }
        if (!app_install(path, ext))
            fun_alert(1, STAPPFUL);
    }
    rsrc_free();                                /* the nested one */
}

/* File -> Show info with a DRIVE selected on the desk (the TOS desktop's
 * disk information): its folders, its files and the bytes they hold,
 * counted by the walk a delete counts with, and what GEMDOS says is
 * free.  A DOS that cannot say leaves Free at nothing rather than making
 * a number up.
 *
 * THE WALK FIRST, then the dialog: the walk puts up the desktop's own
 * alerts when a path is too deep, and an alert's string comes from
 * whichever resource is current -- which, once PREFS.RSC is loaded over
 * DESKTOP.RSC, is the wrong one. */
void fun_dinfo(WORD obj)
{
    GEMTREE tree;
    DISKINFO di;
    LONG freeb = -1;
    WORD drive = (WORD)(icon_letter(obj) - 'A');
    char label[LABEL_LEN];
    WORD ok, k;

    if (drive < 0 || drive > 25)
        return;                                 /* the trash */
    /* padded to the field's width: a template shows its underscores
     * wherever the text stops short of it */
    for (k = 0; obj_info(obj)->i.label[k] && k < LABEL_LEN - 1; k++)
        label[k] = obj_info(obj)->i.label[k];
    for (; k < LABEL_LEN - 1; k++)
        label[k] = ' ';
    label[k] = 0;
    put_str(op_path, "A:\\*.*");
    op_path[0] = (char)('A' + drive);
    desk_busy(TRUE);
    G.g_nfiles = 0;
    G.g_ndirs = 0;
    G.g_opsize = 0;
    ok = walk(0, OP_COUNT);
    /* THE LISTINGS' DTA BACK: the walk leaves its own set, and every
     * window listed after this would read an empty one -- five nameless
     * items and "0 bytes", which is what test-m41 caught */
    Fsetdta(G.g_dta);
    if (Dfree((DISKINFO FAR *)&di, (WORD)(drive + 1)) == E_OK)
        freeb = di.b_free * di.b_secsiz * di.b_clsiz;
    desk_busy(FALSE);
    if (!ok)
        return;

    if (!rsrc_load("PREFS.RSC")) {
        fun_alert(1, STNOPREF);
        return;
    }
    rsrc_gaddr(R_TREE, ADDRVBOX, (GEMADDR *)&tree);
    inf_sset(tree, DRNAME, label);
    inf_numset(tree, DRFOLDS, G.g_ndirs);
    inf_numset(tree, DRFILES, G.g_nfiles);
    inf_numset(tree, DRUSED, G.g_opsize);
    if (freeb >= 0)
        inf_numset(tree, DRFREE, freeb);
    else
        inf_sset(tree, DRFREE, "");
    fun_start(tree);
    form_do(tree, 0);
    fun_end();
    TSET(tree, DROK, ob_state, NORMAL);
    rsrc_free();                                /* the nested one */
}

/* File -> Set file mask: which of the top window's files it lists,
 * typed the way a name is, in its eight places and three.  Its folders
 * are listed whatever the mask is (src/desk/deskwin.c pn_active). */
void fun_mask(WNODE *pw)
{
    GEMTREE tree;
    char places[LEN_ZFNAME], mask[LEN_ZFNAME];
    const char *spec;
    WORD ret;

    if (!pw)
        return;
    if (!rsrc_load("PREFS.RSC")) {
        fun_alert(1, STNOPREF);
        return;
    }
    rsrc_gaddr(R_TREE, ADMASKBOX, (GEMADDR *)&tree);
    spec = pw->w_path.p_spec;
    fmt_name(FP_NEAR(const char, (spec + spec_dirlen(spec))), places);
    inf_sset(tree, MSMASK, places);
    fun_start(tree);
    ret = (WORD)(form_do(tree, MSMASK) & 0x7FFF);
    fun_end();
    TSET(tree, ret, ob_state, NORMAL);
    if (ret == MSOK) {
        inf_sget(tree, MSMASK, places);
        unfmt_name(places, mask);
    }
    rsrc_free();                                /* the nested one */
    if (ret == MSOK)
        win_setmask(pw, mask);
}

void fun_command(void)
{
    char line[LEN_ZCMD];

    if (fun_askline(line))
        cmd_run(line);
}

/* FORMAT AND COPY A DISK (phase 158, docs/disk-plan.md step 4): DISKUTIL,
 * the program that does both, run with what it is to do -- "F 2" formats
 * D2:, "C 1 2" copies D1: to D2:, and its own dialog asks.  TOS's desktop
 * does them in its own code; this one's must fit three banks of a 512 KB
 * machine with little to spare, and the program is on the applications
 * floppy.  `a` and `b` are drive numbers, 1 for D1:; 0 leaves the choice
 * to DISKUTIL.  Where it is not on any disk an alert says where it is. */
WORD fun_disk(WORD copy, WORD a, WORD b)
{
    char args[6];
    WORD k = 0;

    args[k++] = (char)(copy ? 'C' : 'F');
    if (a >= 1 && a <= 8) {
        args[k++] = ' ';
        args[k++] = (char)('0' + a);
    }
    if (b >= 1 && b <= 8) {
        args[k++] = ' ';
        args[k++] = (char)('0' + b);
    }
    args[k] = 0;
    if (do_apps("DISKUTIL.PRG", Dgetdrv(), args))
        return TRUE;
    fun_alert(1, STNODISK);
    return FALSE;
}


/* File -> Show info: the selected item, what the listing knows about
 * it, and the two things this dialog can change -- the name, which is
 * where the desktop's rename lives, and the read-only bit.
 *
 * The donor shows the dialog once per selected item and has a Skip
 * button for the ones the person does not want after all; this desktop
 * selects one item at a time, so there is nothing to skip and the
 * button is not in the tree.  The loop is the donor's other one: a
 * rename the DOS refuses comes back to the dialog with the name still
 * in it, so it can be corrected rather than typed again. */
void fun_info(WNODE *pw)
{
    GEMTREE tree = G.a_finfo;
    FPTR(FNODE) pf;
    char places[LEN_ZFNAME], name[LEN_ZFNAME], was[LEN_ZFNAME];
    WORD i, folder, attr, ok, changed = FALSE, named;

    pf = pw->w_path.p_flist;                    /* what is selected */
    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        if (FGET(FNODE, pf, f_flags) & F_SELECTED)
            break;
    if (i >= pw->w_path.p_count)
        return;
    folder = (WORD)((FGET(FNODE, pf, f_attr) & FA_SUBDIR) != 0);
    dlg_title(tree, FITITLE, folder ? STFOINFO : STFIINFO);

    fmt_name(FARR(FNODE, pf, f_name), places);
    inf_sset(tree, FINAME, places);
    unfmt_name(places, was);                    /* what the field started
                                                 * as, which is what a
                                                 * changed name is compared
                                                 * with -- not the entry's
                                                 * name, because eleven
                                                 * places cannot hold every
                                                 * name a file system can */
    inf_dttm(tree, FIDATE, FGET(FNODE, pf, f_date), FGET(FNODE, pf, f_time));

    /* A FOLDER's name is not every DOS's to change: XIO 32 renames a
     * file, and asked for a directory both SpartaDOS 3.2 and SpartaDOS X
     * answer "file not found" -- measured, tests/emu/m15_gdos.py.  So
     * there the field is shown and not editable, rather than editable and
     * always refused.  G4DOS's file system renames one, and GEMDOS's Dcaps
     * says so (phase 152). */
    named = (WORD)(!folder || (drive_caps(pw->w_path.p_spec) & DC_RENDIR));
    if (!named)
        TSET(tree, FINAME, ob_flags, (UWORD)(TGET(tree, FINAME, ob_flags) & ~EDITABLE));
    else
        TSET(tree, FINAME, ob_flags, (UWORD)(TGET(tree, FINAME, ob_flags) | EDITABLE));
    if (folder) {
        /* a folder is as big as what it holds, which is the count pass
         * a delete runs -- and it can refuse, on a path too deep */
        put_str(op_path, pw->w_path.p_spec);
        if (!add_path(op_path, FARR(FNODE, pf, f_name))) {
            fun_alert(1, STDEEPPA);
            return;
        }
        G.g_nfiles = 0;
        G.g_ndirs = 0;
        G.g_opsize = 0;
        desk_busy(TRUE);
        ok = walk(0, OP_COUNT);
        desk_busy(FALSE);
        if (!ok)
            return;
        inf_numset(tree, FISIZE, G.g_opsize);
        inf_numset(tree, FIFILES, G.g_nfiles);
        inf_numset(tree, FIFOLDS, G.g_ndirs);
    } else {
        inf_numset(tree, FISIZE, FGET(FNODE, pf, f_size));
        inf_sset(tree, FIFILES, "");            /* a file holds nothing: the
                                                 * places stay as the
                                                 * template has them */
        inf_sset(tree, FIFOLDS, "");
    }
    TSET(tree, FIFILES, ob_state, (UWORD)(folder ? NORMAL : DISABLED));
    TSET(tree, FIFOLDS, ob_state, (UWORD)(folder ? NORMAL : DISABLED));

    for (;;) {
        if (folder) {                           /* not a folder's to change */
            TSET(tree, FIRDWR, ob_state, DISABLED);
            TSET(tree, FIRONLY, ob_state, DISABLED);
        } else if (FGET(FNODE, pf, f_attr) & FA_RDONLY) {
            TSET(tree, FIRDWR, ob_state, NORMAL);
            TSET(tree, FIRONLY, ob_state, SELECTED);
        } else {
            TSET(tree, FIRDWR, ob_state, SELECTED);
            TSET(tree, FIRONLY, ob_state, NORMAL);
        }
        TSET(tree, FIOK, ob_state, NORMAL);
        fun_start(tree);
        form_do(tree, 0);
        fun_end();
        if (!inf_what(tree, FIOK))              /* Cancel: nothing changes */
            break;

        desk_busy(TRUE);
        put_str(op_path, pw->w_path.p_spec);
        add_fname(op_path, FARR(FNODE, pf, f_name));
        if (!folder) {
            attr = FGET(FNODE, pf, f_attr);
            if (TGET(tree, FIRONLY, ob_state) & SELECTED)
                attr = (WORD)(attr | FA_RDONLY);
            else
                attr = (WORD)(attr & ~FA_RDONLY);
            if (attr != FGET(FNODE, pf, f_attr)) {
                Fattrib(op_path, 1, attr);      /* the DOS's lock, and like
                                                 * the ST we do not ask what
                                                 * it thought of it */
                FSET(FNODE, pf, f_attr, attr);
                changed = TRUE;
            }
        }
        inf_sget(tree, FINAME, places);
        unfmt_name(places, name);
        if (!named || !name[0] || same_path(name, was)) {
            desk_busy(FALSE);                   /* the name it already had */
            break;
        }
        put_str(dst_path, pw->w_path.p_spec);
        add_name(dst_path, name);
        ok = (WORD)(Frename(op_path, dst_path) == E_OK);
        desk_busy(FALSE);
        if (ok) {
            if (folder)                         /* windows inside it follow */
                win_follow(op_path, dst_path);
            changed = TRUE;
            break;
        }
        if (fun_alert(1, STRENAME) == 2)        /* Cancel: give it up */
            break;
    }

    if (changed)
        win_rebld(pw);
}

/* File -> Delete: what is selected in the window, counted, confirmed
 * and then deleted, folders and all. */
void fun_del(WNODE *pw)
{
    GEMTREE tree = G.a_delete;
    FPTR(FNODE) pf;
    WORD i, ok;

    ok = FALSE;
    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count; i++, FINC(FNODE, pf))
        if (FGET(FNODE, pf, f_flags) & F_SELECTED)
            ok = TRUE;
    if (!ok)                                    /* nothing chosen */
        return;

    desk_busy(TRUE);                            /* what it will do (OP_COUNT) */
    G.g_nfiles = 0;
    G.g_ndirs = 0;
    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count && ok; i++, FINC(FNODE, pf)) {
        if (!(FGET(FNODE, pf, f_flags) & F_SELECTED))
            continue;
        put_str(op_path, pw->w_path.p_spec);
        if (FGET(FNODE, pf, f_attr) & FA_SUBDIR) {
            if (!add_path(op_path, FARR(FNODE, pf, f_name))) {
                fun_alert(1, STDEEPPA);
                ok = FALSE;
                break;
            }
            ok = walk(0, OP_COUNT);
            G.g_ndirs++;
        } else {
            G.g_nfiles++;
        }
    }
    desk_busy(FALSE);
    if (!ok)
        return;

    inf_numset(tree, CDFILES, G.g_nfiles);      /* ...and ask, if asked to */
    inf_numset(tree, CDFOLDS, G.g_ndirs);
    fun_start(tree);
    if (desk_asks(CNF_DELETE)) {
        form_do(tree, 0);
        ok = inf_what(tree, CDOK);
        if (!ok) {
            fun_end();
            return;
        }
    }

    desk_busy(TRUE);                            /* ...and do it */
    pf = pw->w_path.p_flist;
    for (i = 0; i < pw->w_path.p_count && ok; i++, FINC(FNODE, pf)) {
        char *tail;

        if (!(FGET(FNODE, pf, f_flags) & F_SELECTED))
            continue;
        put_str(op_path, pw->w_path.p_spec);
        if (FGET(FNODE, pf, f_attr) & FA_SUBDIR) {
            add_path(op_path, FARR(FNODE, pf, f_name));      /* it fitted at the count */
            ok = walk(0, OP_DELETE);
            if (!ok)
                break;
            sub_path(op_path);
            tail = add_fname(op_path, FARR(FNODE, pf, f_name));
            if (Ddelete(op_path) != E_OK) {
                fun_alert(1, STDELDIR);
                break;
            }
            G.g_ndirs--;
            inf_numset(tree, CDFOLDS, G.g_ndirs);
            fun_fld(tree, CDFOLDS);
            set_all_files(tail);
        } else {
            add_fname(op_path, FARR(FNODE, pf, f_name));
            if (!del_file())
                break;
            G.g_nfiles--;
            inf_numset(tree, CDFILES, G.g_nfiles);
            fun_fld(tree, CDFILES);
        }
    }
    desk_busy(FALSE);
    fun_end();
    win_rebld(pw);
}

/* Take the drive icons over from the desk as it stands -- the DOS's map,
 * with the labels it shows -- the first time somebody changes them, so
 * that a change adds to what is there rather than replacing it. */
static void drv_take_over(void)
{
    WORD i;

    if (drv_own_set())
        return;
    drv_icon_own();
    for (i = 0; i < 8; i++) {
        WORD o = obj_get_obid((WORD)('A' + i));
        if (o)
            drv_icon_seed(i, obj_info(o)->i.label);
    }
}

/* "DISK D5:", the label a drive icon has when nobody gave it one: the
 * resource's word for a disk, as the desk's own icons spell it
 * (desktop.c desk_build). */
static void drv_default_label(WORD drive, char *label)
{
    FPTR(char) disk;
    WORD i;

    rsrc_gaddr(R_STRING, STDISK, (GEMADDR *)&disk);
    for (i = 0; FAT(char, disk, i) && i < LABEL_LEN - 5; i++)
        label[i] = FAT(char, disk, i);
    label[i++] = ' ';
    label[i++] = 'D';
    label[i++] = (char)('1' + drive);
    label[i++] = ':';
    label[i] = 0;
}

/* Options -> Install devices: EmuTOS's ins_devices.  Every drive that
 * answers gets an icon if it has none, and every icon whose drive does
 * not answer goes; the ones that stay keep their labels.  Asking is
 * gem4xe's Dprobe -- a SpartaDOS has no drive map, and Dsetdrv guesses
 * D1: and D2: until somebody asks -- and costs about a second for each
 * drive that is not there, so the pointer is busy meanwhile.  Save
 * desktop keeps the set, as it keeps Install icon's. */
void fun_devices(void)
{
    char label[LABEL_LEN];
    LONG map;
    WORD i;

    desk_busy(TRUE);
    map = Dprobe();
    desk_busy(FALSE);
    if (map < 0)                                /* a gem4xe before 0.13 */
        map = Dsetdrv(Dgetdrv());
    drv_take_over();
    for (i = 0; i < 8; i++) {
        if (!(map & (1L << i)))
            drv_icon_remove(i);
        else if (!drv_icon_label(i)) {
            drv_default_label(i, label);
            drv_icon_seed(i, label);
        }
    }
    desk_rebuild();
}

/* Options -> Install icon (phase 74): a drive icon on the desk, its drive
 * and its label.  With a drive icon selected the dialog is that icon's,
 * and Remove takes it away; with none it is a new one.  The drive is
 * typed as its digit -- D5: is 5 -- and a label left empty is "DISK D5:".
 *
 * The first change takes the set over from the desk as it stands -- the
 * DOS's map, with the labels it shows -- so installing D5: adds to D1:
 * and D2: rather than replacing them (src/desk/deskwin.c drv_icon_own).
 * The desk is built again after; Save desktop keeps the set. */
void fun_icon(WORD sel)
{
    GEMTREE tree;
    char digit[4], label[LABEL_LEN];
    WORD was, ret, drive, i;

    was = sel ? icon_letter(sel) : 0;
    if (!was)
        sel = 0;                                /* the trash is not a drive */
    if (!rsrc_load("PREFS.RSC")) {
        fun_alert(1, STNOPREF);
        return;
    }
    rsrc_gaddr(R_TREE, ADICNBOX, (GEMADDR *)&tree);
    digit[0] = was ? (char)('1' + was - 'A') : 0;
    digit[1] = 0;
    inf_sset(tree, ICDRIVE, digit);
    inf_sset(tree, ICLABEL, sel ? obj_info(sel)->i.label : "");
    TSET(tree, ICREMV, ob_state, (UWORD)(sel ? NORMAL : DISABLED));
    fun_start(tree);
    ret = (WORD)(form_do(tree, ICDRIVE) & 0x7FFF);
    fun_end();
    TSET(tree, ret, ob_state, NORMAL);
    inf_sget(tree, ICDRIVE, digit);
    inf_sget(tree, ICLABEL, label);
    rsrc_free();                                /* the nested one */
    if (ret != ICINST && ret != ICREMV)
        return;

    drv_take_over();                            /* the desk as it stands */
    if (ret == ICREMV) {
        drv_icon_remove((WORD)(was - 'A'));
    } else {
        drive = (WORD)(digit[0] - '1');
        if (drive < 0 || drive > 7)
            return;                             /* no drive, nothing done */
        for (i = 0; label[i]; i++)
            ;
        while (i > 0 && label[i - 1] == ' ')
            label[--i] = 0;
        if (!label[0])
            drv_default_label(drive, label);    /* "DISK D5:" */
        if (was && was - 'A' != drive)
            drv_icon_remove((WORD)(was - 'A')); /* the icon moved drive */
        drv_icon_seed(drive, label);
    }
    desk_rebuild();
}
