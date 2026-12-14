/* FUJINET: the FujiNet's hosts and drives (docs/fujinet-plan.md, step 4).
 *
 * One window, three views of it:
 *
 *   - the HOSTS, the FujiNet's eight host slots.  Opening one mounts the
 *     host and lists its root;
 *   - a FOLDER of a host.  Opening a folder goes down into it; opening a
 *     disk image asks which drive to put it in, and how (the Mount
 *     dialog); Up a level, Backspace or the close box goes back up;
 *   - the DRIVES, D1: to D8: as the FujiNet has them, where Eject takes
 *     the selected one's disk out.
 *
 * And two dialogs from the Options menu (step 5): the HOSTS, the eight
 * host slots edited and written back; and WI-FI, the network the FujiNet
 * is on, its address and firmware, the networks a scan finds, and a
 * password to join one.  THE PASSWORD IS NEVER KEPT: the program never
 * asks the FujiNet for the stored one (Get SSID answers with it), and
 * the one typed is sent once and then wiped, from the frame's buffer and
 * from the dialog's field both.
 *
 * A click selects a line, a double-click or Return opens it, and the
 * arrow keys move the selection.  The FujiNet keeps what is mounted
 * itself: Set device full path and Unmount image both save its config
 * (fujiDevice.cpp), so nothing is written back from here.
 *
 * WHICH DRIVES A DISK MAY GO IN.  D1: holds the running system -- the
 * Atari boots from it, and it is every DOS's default drive -- so its
 * disk is never changed: its button in the Mount dialog is greyed and
 * Eject refuses it.  A drive the system already has (its drive map,
 * Dsetdrv's answer: a real drive, or another emulated one) is greyed too
 * unless the FujiNet holds it, because two devices answering as one
 * drive is a bus collision.  The map is the system's guess (D1: and D2:)
 * until the desktop's Install devices has asked every drive; asking here
 * (Dprobe) would cost a second for each drive that is not there.
 *
 * Every frame goes through fujicmd.c and the kernel's Dsio.  ONE SOURCE
 * FOR BOTH CPUs: the folder's entries are far (Malloc, read and written
 * with fa_*), everything else is a near array of bytes, and the
 * resource's trees and strings are reached through GEMTREE and FPTR.
 * Every word a person reads is in FUJINET.RSC (tools/fujirsc.py). */
#include "gem.h"
#include "fujicmd.h"
#include "fujirsc.h"

#define KIND      (NAME | INFO | CLOSER | MOVER | UPARROW | DNARROW | VSLIDE)
#define MAXENT    256

/* An entry as kept, far: its flags, its size, its name. */
#define ENT_FLAGS 0
#define ENT_ISDIR 1
#define ENT_CUT   2                     /* the FujiNet cut its name short */
#define ENT_SIZE  1                     /* 4 bytes, low first */
#define ENT_NAME  5
#define ENT_NAMEW (FN_ENT_LEN - FN_ENT_DETAILS)    /* 51, with its NUL */
#define ENT_LEN   (ENT_NAME + ENT_NAMEW)

#define V_HOSTS   0
#define V_DIR     1
#define V_DRIVES  2

#define LINEW     100

/* Globals, not statics, where a gate reads them by name
 * (tests/emu/fujinet.py). */
WORD view = V_HOSTS, nrows, sel = -1, host = -1, bootdrv = 0;
UWORD dmap;                             /* the system's drives, bit 0 D1: */
WORD wh = -1, wx, wy, ww, whh, hchar;
uint8_t hosts[FN_HOSTS_LEN];
uint8_t devs[FN_DEVS_LEN];
char path[FN_PATH_LEN];                 /* the folder's, "/" for the root */
FPTR(uint8_t) ents;                     /* MAXENT entries, far */

static WORD vh, wchar;
static GEMTREE menu;
static uint16_t top;                    /* the first line shown */
static uint8_t ebuf[FN_ENT_LEN];
static char pbuf[FN_PATH_LEN];          /* a path as a frame sends it */
static char line[LINEW], info[LINEW + 40], title[24], mname[MT_NAMEW + 1];
static char msg[300];
static char wl1[48], wl2[48], wl3[32];  /* the Wi-Fi dialog's lines */
static char nets[8][WF_LABELW + 1];     /* ...its network buttons' labels */
static char ssids[8][FN_SSID_LEN];      /* ...and the networks' names whole */
static uint8_t acbuf[FN_AC_LEN];
uint8_t netcfg[FN_NETCFG_LEN];          /* Set SSID's frame: wiped once sent */

static WORD work_in[11] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2 };
static WORD work_out[57];

/* -- small things ------------------------------------------------------------ */

static FPTR(char) str(WORD i)
{
    FPTR(char) s = 0;

    rsrc_gaddr(R_STRING, i, (GEMADDR *)&s);
    return s;
}

/* A resource string into d, at most max - 1 of it. */
static uint16_t rcpy(char *d, WORD which, uint16_t max)
{
    FPTR(char) s = str(which);
    uint16_t k;
    char c;

    for (k = 0; k < max - 1 && (c = FAT(char, s, k)) != 0; k++)
        d[k] = c;
    d[k] = 0;
    return k;
}

static uint16_t slen(const char *s)
{
    uint16_t n = 0;

    while (s[n])
        n++;
    return n;
}

/* s onto the end of d, which holds max: the length after. */
static uint16_t cat(char *d, uint16_t k, const char *s, uint16_t max)
{
    while (*s && k < max - 1)
        d[k++] = *s++;
    d[k] = 0;
    return k;
}

/* A number in decimal, right-aligned in w places (0 for as it comes). */
static uint16_t udec(char *d, uint32_t v, uint16_t w)
{
    char t[12];
    uint16_t n = 0, k = 0;

    do {
        t[n++] = (char)('0' + (uint16_t)(v % 10));
        v /= 10;
    } while (v);
    while (k + n < w)
        d[k++] = ' ';
    while (n)
        d[k++] = t[--n];
    d[k] = 0;
    return k;
}

/* A resource string with each '#' the next of nums and '@' name. */
static void fill(char *d, uint16_t max, WORD which, const uint32_t *nums,
                 const char *name)
{
    FPTR(char) s = str(which);
    uint16_t k = 0, i = 0, j;
    char c, t[12];

    while ((c = FAT(char, s, i)) != 0 && k < max - 12) {
        i++;
        if (c == '#' && nums) {
            udec(t, *nums++, 0);
            for (j = 0; t[j]; j++)
                d[k++] = t[j];
        } else if (c == '@' && name) {
            for (j = 0; name[j] && k < max - 13; j++)
                d[k++] = name[j];
        } else {
            d[k++] = c;
        }
    }
    d[k] = 0;
}

static WORD alert(WORD which, uint32_t n, const char *name)
{
    uint32_t v[2];

    v[0] = v[1] = n;
    fill(msg, sizeof msg, which, v, name);
    return form_alert(1, msg);
}

/* A host slot's name, NUL-padded in the frame: "" for an empty slot. */
static void host_name(WORD h, char *d)
{
    const uint8_t *s = hosts + h * FN_HOST_LEN;
    uint16_t k;

    for (k = 0; k < FN_HOST_LEN && s[k]; k++)
        d[k] = (char)s[k];
    d[k] = 0;
}

static FPTR(uint8_t) ent_at(uint16_t i)
{
    return FIDX(uint8_t, ents, (uint32_t)i * ENT_LEN);
}

static void ent_name(uint16_t i, char *d)
{
    fa_get(d, FIDX(uint8_t, ent_at(i), ENT_NAME), ENT_NAMEW);
    d[ENT_NAMEW - 1] = 0;
}

static uint8_t ent_flags(uint16_t i)
{
    return fa_rd8(FIDX(uint8_t, ent_at(i), ENT_FLAGS));
}

/* -- the FujiNet's state ------------------------------------------------------ */

static void read_hosts(void)
{
    uint16_t k;

    if (fn_read_hosts(hosts) != 0)
        for (k = 0; k < FN_HOSTS_LEN; k++)
            hosts[k] = 0;
}

static void read_devs(void)
{
    uint16_t k;

    if (fn_read_devs(devs) != 0)
        for (k = 0; k < FN_DEVS_LEN; k++)
            devs[k] = (uint8_t)((k % FN_DEV_LEN) == FN_DEV_HOST ? FN_NO_HOST : 0);
}

static WORD dev_empty(WORD d)
{
    const uint8_t *s = devs + d * FN_DEV_LEN;

    return s[FN_DEV_HOST] == FN_NO_HOST || !s[FN_DEV_NAME];
}

/* -- the lines ------------------------------------------------------------------ */

static void host_line(WORD h)
{
    uint16_t k;

    k = udec(line, (uint32_t)(h + 1), 0);
    k = cat(line, k, "  ", LINEW);
    host_name(h, line + k);
    if (!line[k])
        rcpy(line + k, ST_EMPTY, (uint16_t)(LINEW - k));
}

static void dir_line(uint16_t i)
{
    uint32_t size;
    uint16_t k;

    ent_name(i, line);
    k = slen(line);
    if (ent_flags(i) & ENT_ISDIR)
        return;
    while (k < 40)
        line[k++] = ' ';
    fa_get(&size, FIDX(uint8_t, ent_at(i), ENT_SIZE), 4);
    udec(line + k, size, 10);
}

static void drive_line(WORD d)
{
    const uint8_t *s = devs + d * FN_DEV_LEN;
    uint16_t k, j;

    line[0] = 'D';
    k = udec(line + 1, (uint32_t)(d + 1), 0) + 1;
    k = cat(line, k, ":  ", LINEW);
    if (dev_empty(d)) {
        rcpy(line + k, ST_EMPTY, (uint16_t)(LINEW - k));
        return;
    }
    if (s[FN_DEV_HOST] < FN_HOSTS) {
        host_name(s[FN_DEV_HOST], line + k);
        k = slen(line);
        k = cat(line, k, ":", LINEW);
    }
    for (j = 0; j < FN_DEV_NAMELEN && s[FN_DEV_NAME + j] && k < LINEW - 16; j++)
        line[k++] = (char)s[FN_DEV_NAME + j];
    k = cat(line, k, "  (", LINEW);
    k += rcpy(line + k, (s[FN_DEV_MODE] & FN_MODE_WRITE) ? ST_RW : ST_RO,
              (uint16_t)(LINEW - k - 1));
    cat(line, k, ")", LINEW);
}

static void line_of(uint16_t i)
{
    if (view == V_HOSTS)
        host_line((WORD)i);
    else if (view == V_DRIVES)
        drive_line((WORD)i);
    else
        dir_line(i);
}

/* -- the window ------------------------------------------------------------------ */

static uint16_t rows(void)
{
    WORD r = (WORD)(whh / hchar);

    return r > 0 ? (uint16_t)r : 1;
}

static void set_info(void)
{
    static char where[FN_HOST_LEN + FN_PATH_LEN + 2];
    uint32_t n;
    uint16_t k;

    if (view == V_HOSTS) {
        rcpy(info, ST_HOSTS, sizeof info);
    } else if (view == V_DRIVES) {
        rcpy(info, ST_DRIVES, sizeof info);
    } else {
        host_name(host, where);
        k = slen(where);
        k = cat(where, k, ":", sizeof where);
        cat(where, k, path, sizeof where);
        n = (uint32_t)nrows;
        fill(info, sizeof info, ST_FOLDER, &n, where);
    }
    wind_set_str(wh, WF_INFO, info);
}

static void set_slider(void)
{
    uint16_t r = rows();
    WORD size = 1000, pos = 0;

    if ((uint16_t)nrows > r) {
        size = (WORD)((uint32_t)r * 1000UL / (uint16_t)nrows);
        pos = (WORD)((uint32_t)top * 1000UL / ((uint16_t)nrows - r));
    }
    wind_set(wh, WF_VSLSIZ, size, 0, 0, 0);
    wind_set(wh, WF_VSLIDE, pos, 0, 0, 0);
}

static void draw_list(void)
{
    WORD pxy[4], y;
    uint16_t i, r = rows();

    vswr_mode(vh, MD_REPLACE);
    vsf_interior(vh, FIS_SOLID);
    vsf_color(vh, 0);
    pxy[0] = wx;
    pxy[1] = wy;
    pxy[2] = (WORD)(wx + ww - 1);
    pxy[3] = (WORD)(wy + whh - 1);
    vr_recfl(vh, pxy);
    vst_color(vh, 1);
    vswr_mode(vh, MD_TRANS);            /* the text over the bar, or the white */
    y = wy;
    for (i = top; i < (uint16_t)nrows && i < top + r; i++, y = (WORD)(y + hchar)) {
        line_of(i);
        if ((WORD)i == sel) {
            vsf_color(vh, 1);
            pxy[0] = wx;
            pxy[1] = y;
            pxy[2] = (WORD)(wx + ww - 1);
            pxy[3] = (WORD)(y + hchar - 1);
            vr_recfl(vh, pxy);
            vst_color(vh, 0);
            v_gtext(vh, (WORD)(wx + 4), y, line);
            vst_color(vh, 1);
            vsf_color(vh, 0);
        } else {
            v_gtext(vh, (WORD)(wx + 4), y, line);
        }
    }
}

static void redraw(WORD x, WORD y, WORD w, WORD h)
{
    WORD rx, ry, rw, rh, pxy[4];

    graf_mouse(M_OFF, 0);
    wind_update(BEG_UPDATE);
    wind_get(wh, WF_FIRSTXYWH, &rx, &ry, &rw, &rh);
    while (rw && rh) {
        WORD ax = rx > x ? rx : x, ay = ry > y ? ry : y;
        WORD bx = (rx + rw < x + w) ? rx + rw : x + w;
        WORD by = (ry + rh < y + h) ? ry + rh : y + h;

        if (bx > ax && by > ay) {
            pxy[0] = ax;
            pxy[1] = ay;
            pxy[2] = (WORD)(bx - 1);
            pxy[3] = (WORD)(by - 1);
            vs_clip(vh, 1, pxy);
            draw_list();
        }
        wind_get(wh, WF_NEXTXYWH, &rx, &ry, &rw, &rh);
    }
    vs_clip(vh, 0, pxy);
    wind_update(END_UPDATE);
    graf_mouse(M_ON, 0);
}

static void refresh(void)
{
    set_slider();
    redraw(wx, wy, ww, whh);
}

static void redraw_row(WORD i)
{
    if (i >= (WORD)top && i < (WORD)(top + rows()))
        redraw(wx, (WORD)(wy + (i - (WORD)top) * hchar), ww, hchar);
}

static void scroll_to(long t)
{
    uint16_t r = rows();
    long most = ((uint16_t)nrows > r) ? (long)((uint16_t)nrows - r) : 0;

    if (t > most)
        t = most;
    if (t < 0)
        t = 0;
    if ((uint16_t)t != top) {
        top = (uint16_t)t;
        refresh();
    }
}

static void menu_state(void)
{
    WORD file = view == V_DIR && sel >= 0 && !(ent_flags((uint16_t)sel) & ENT_ISDIR);

    menu_ienable(menu, OPENITEM, sel >= 0 && view != V_DRIVES);
    menu_ienable(menu, UPITEM, view != V_HOSTS);
    menu_ienable(menu, MOUNTITEM, file);
    menu_ienable(menu, EJECTITEM, view == V_DRIVES && sel >= 0 && !dev_empty(sel));
    menu_icheck(menu, HOSTSITEM, view != V_DRIVES);
    menu_icheck(menu, DRIVESITEM, view == V_DRIVES);
}

/* A view newly filled: from the top, nothing selected. */
static void shown(void)
{
    top = 0;
    sel = -1;
    set_info();
    menu_state();
    refresh();
}

static void select_row(WORD i)
{
    WORD old = sel;

    if (i < 0 || i >= nrows || i == sel)
        return;
    sel = i;
    if (old >= 0)
        redraw_row(old);
    if ((uint16_t)i < top)
        scroll_to(i);
    else if ((uint16_t)i >= top + rows())
        scroll_to((long)i - rows() + 1);
    redraw_row(sel);
    menu_state();
}

/* -- the views ------------------------------------------------------------------- */

static void show_hosts(void)
{
    view = V_HOSTS;
    host = -1;
    graf_mouse(BUSYBEE, 0);
    read_hosts();
    graf_mouse(ARROW, 0);
    nrows = FN_HOSTS;
    shown();
}

static void show_drives(void)
{
    view = V_DRIVES;
    graf_mouse(BUSYBEE, 0);
    read_devs();
    graf_mouse(ARROW, 0);
    nrows = FN_DRIVES;
    shown();
}

static void frame_path(const char *s)
{
    uint16_t k;

    for (k = 0; k < FN_PATH_LEN; k++)
        pbuf[k] = 0;
    for (k = 0; k < FN_PATH_LEN - 1 && s[k]; k++)
        pbuf[k] = s[k];
}

/* The folder in path, read whole from the FujiNet.  FALSE, and nothing
 * changed but the alert, if it would not open. */
static WORD list_dir(void)
{
    uint16_t n = 0;
    WORD full = FALSE;
    uint32_t v;

    graf_mouse(BUSYBEE, 0);
    if (fn_mount_host(host) != 0) {
        graf_mouse(ARROW, 0);
        alert(ST_NOHOST, 0, 0);
        return FALSE;
    }
    frame_path(path);
    if (fn_open_dir(host, pbuf) != 0) {
        /* A refused open can come back as no answer, the OS's retry of
         * the frame timing out (the plan, step 2): ask once more, so the
         * FujiNet is back in step for what follows. */
        fn_present();
        graf_mouse(ARROW, 0);
        alert(ST_NODIR, 0, 0);
        return FALSE;
    }
    for (;;) {
        if (fn_read_entry(ebuf) != 0)
            break;
        if (ebuf[0] == FN_ENT_END && ebuf[1] == FN_ENT_END)
            break;
        ebuf[FN_ENT_LEN - 1] = 0;
        {
            uint8_t fl = 0, nm = FN_ENT_DETAILS;
            FPTR(uint8_t) at;

            if (ebuf[FN_ENT_ISDIR] > 1) {       /* firmware 1.5.0 or older */
                nm = FN_OLD_DETAILS;
                if (ebuf[FN_OLD_FLAGS] & FN_OLD_DIR)
                    fl |= ENT_ISDIR;
                if (ebuf[FN_OLD_FLAGS] & FN_OLD_TRUNC)
                    fl |= ENT_CUT;
                ebuf[FN_OLD_FLAGS] = 0;         /* the size: 2 bytes there */
                ebuf[FN_OLD_FLAGS + 1] = 0;
                ebuf[FN_OLD_DETAILS + ENT_NAMEW - 1] = 0;
            } else {
                if (ebuf[FN_ENT_ISDIR])
                    fl |= ENT_ISDIR;
                if (ebuf[FN_ENT_TRUNC])
                    fl |= ENT_CUT;
            }
            if (!ebuf[nm])
                continue;
            if (n == MAXENT) {
                full = TRUE;
                break;
            }
            at = ent_at(n);
            fa_wr8(FIDX(uint8_t, at, ENT_FLAGS), fl);
            fa_put(FIDX(uint8_t, at, ENT_SIZE), ebuf + FN_ENT_SIZE, 4);
            fa_put(FIDX(uint8_t, at, ENT_NAME), ebuf + nm, ENT_NAMEW);
        }
        n++;
    }
    fn_close_dir();
    graf_mouse(ARROW, 0);
    view = V_DIR;
    nrows = (WORD)n;
    shown();
    if (full) {
        v = MAXENT;
        alert(ST_FULL, v, 0);
    }
    return TRUE;
}

static void open_host(WORD h)
{
    char name[FN_HOST_LEN + 1];

    host_name(h, name);
    if (!name[0])
        return;
    host = h;
    path[0] = '/';
    path[1] = 0;
    if (!list_dir())
        show_hosts();
}

/* Down into the folder of entry i: its name ends in '/'. */
static void open_folder(uint16_t i)
{
    char name[ENT_NAMEW];
    uint16_t k = slen(path), n;

    ent_name(i, name);
    n = slen(name);
    if (k + n >= FN_PATH_LEN - 1)
        return;
    cat(path, k, name, FN_PATH_LEN);
    if (!list_dir()) {
        path[k] = 0;
        list_dir();
    }
}

/* Up from a folder: its last part off path, or the hosts from the root. */
static void go_up(void)
{
    uint16_t k = slen(path);

    if (view == V_DRIVES) {
        show_hosts();
        return;
    }
    if (view != V_DIR)
        return;
    if (k <= 1) {
        show_hosts();
        return;
    }
    k--;                                /* the folder's own '/' */
    while (k > 0 && path[k - 1] != '/')
        k--;
    /* ...and the folder left is the line selected, as the keys go:
     * up, then down the next one, without hunting for where it was */
    {
        char was[ENT_NAMEW], name[ENT_NAMEW];
        uint16_t j, i;

        for (j = 0; j < ENT_NAMEW - 1 && path[k + j]; j++)
            was[j] = path[k + j];
        was[j] = 0;
        path[k] = 0;
        if (!list_dir()) {
            show_hosts();
            return;
        }
        for (i = 0; i < (uint16_t)nrows; i++) {
            ent_name(i, name);
            for (j = 0; name[j] && name[j] == was[j]; j++)
                ;
            if (name[j] == was[j]) {
                select_row((WORD)i);
                break;
            }
        }
    }
}

/* -- mounting --------------------------------------------------------------------- */

static WORD radio_on(GEMTREE t, WORD ob)
{
    return (TGET(t, ob, ob_state) & SELECTED) != 0;
}

static void set_state(GEMTREE t, WORD ob, UWORD st)
{
    TSET(t, ob, ob_state, st);
}

/* A drive a disk may go in: not the system's, and not one the system
 * has that the FujiNet does not hold (above). */
static WORD drive_free(WORD d)
{
    if (d == bootdrv)
        return FALSE;
    return !((dmap >> d) & 1) || !dev_empty(d);
}

static void mount(uint16_t i)
{
    GEMTREE t;
    char name[ENT_NAMEW];
    WORD x, y, w, h, b, d, pick = -1, mode;
    uint16_t k, n;
    uint32_t v;
    LONG r;

    if (ent_flags(i) & ENT_CUT) {
        alert(ST_LONG, 0, 0);
        return;
    }
    ent_name(i, name);
    k = slen(path);
    n = slen(name);
    if (k + n >= FN_PATH_LEN - 1) {
        alert(ST_LONG, 0, 0);
        return;
    }
    graf_mouse(BUSYBEE, 0);
    read_devs();
    graf_mouse(ARROW, 0);
    rsrc_gaddr(R_TREE, ADMOUNT, (GEMADDR *)&t);
    for (k = 0; k < MT_NAMEW && name[k]; k++)
        mname[k] = name[k];
    mname[k] = 0;
    TSET(t, MTNAME, ob_spec.index, (int32_t)(uint32_t)(char FAR *)mname);
    dmap = (UWORD)Dsetdrv(Dgetdrv());
    for (d = 0; d < FN_DRIVES; d++) {
        if (!drive_free(d)) {
            set_state(t, MTD1 + d, DISABLED);
            continue;
        }
        if (pick < 0 && dev_empty(d))
            pick = d;
        set_state(t, MTD1 + d, NORMAL);
    }
    for (d = 0; pick < 0 && d < FN_DRIVES; d++)
        if (drive_free(d))
            pick = d;
    if (pick < 0) {
        alert(ST_NODRIVE, 0, 0);
        return;
    }
    set_state(t, MTD1 + pick, SELECTED);
    set_state(t, MTREAD, SELECTED);
    set_state(t, MTWRITE, NORMAL);
    form_center(t, &x, &y, &w, &h);
    form_dial(FMD_START, 0, 0, 0, 0, x, y, w, h);
    objc_draw(t, 0, 8, x, y, w, h);
    b = (WORD)(form_do(t, 0) & 0x7FFF);
    set_state(t, b, NORMAL);
    form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, w, h);
    if (b != MTOK)
        return;
    for (d = 0; d < FN_DRIVES && !radio_on(t, MTD1 + d); d++)
        ;
    if (d == FN_DRIVES)
        return;
    v = (uint32_t)(d + 1);
    mode = radio_on(t, MTWRITE) ? FN_MODE_WRITE : FN_MODE_READ;
    k = slen(path);
    cat(path, k, name, FN_PATH_LEN);
    frame_path(path);
    path[k] = 0;
    graf_mouse(BUSYBEE, 0);
    r = fn_set_dev_path(d, host, mode, pbuf);
    if (r == EACCDN) {                  /* a file open there: nothing changed */
        graf_mouse(ARROW, 0);
        alert(ST_BUSY, v, 0);
        return;
    }
    if (r != 0 || fn_mount_image(d, mode) != 0) {
        /* The slot was set before the mount failed: empty it again. */
        frame_path("");
        fn_set_dev_path(d, host, mode, pbuf);
        fn_present();
        graf_mouse(ARROW, 0);
        alert(ST_NOMOUNT, v, 0);
        return;
    }
    read_devs();
    graf_mouse(ARROW, 0);
    alert(ST_MOUNTED, v, name);
}

static void eject(WORD d)
{
    uint32_t v = (uint32_t)(d + 1);
    LONG r;

    if (d < 0 || dev_empty(d))
        return;
    if (d == bootdrv) {
        alert(ST_BOOTDRV, v, 0);
        return;
    }
    if (alert(ST_EJECT, v, 0) != 1)
        return;
    graf_mouse(BUSYBEE, 0);
    r = fn_unmount_image(d);
    if (r != 0) {
        if (r != EACCDN)
            fn_present();
        graf_mouse(ARROW, 0);
        alert(r == EACCDN ? ST_BUSY : ST_NOEJECT, v, 0);
    }
    read_devs();
    graf_mouse(ARROW, 0);
    set_info();
    menu_state();
    refresh();
}

/* -- the settings (step 5) -------------------------------------------------- */

/* In the 6502's second bank, beside fujicmd.c: the first is full. */
BANK_TEXT("pb2")

/* An editable field's text: what was typed, the template's own
 * characters not in it (src/apps/general.c). */
static FPTR(char) ted_text(GEMTREE t, WORD ob)
{
    FPTR(TEDINFO) ted = FP_OF(TEDINFO, (uint32_t)TGET(t, ob, ob_spec.index));

    return FP_OF(char, (uint32_t)FGET(TEDINFO, ted, te_ptext));
}

static void ted_put(GEMTREE t, WORD ob, const char *s, uint16_t places)
{
    FPTR(char) p = ted_text(t, ob);
    uint16_t k;

    for (k = 0; k < places && s[k]; k++)
        FPUT(char, p, k, s[k]);
    FPUT(char, p, k, 0);
}

static void ted_get(GEMTREE t, WORD ob, char *d, uint16_t places)
{
    FPTR(char) p = ted_text(t, ob);
    uint16_t k;
    char c;

    for (k = 0; k < places && (c = FAT(char, p, k)) != 0; k++)
        d[k] = c;
    d[k] = 0;
}

/* Every place of a field zeroed, not only its first. */
static void ted_wipe(GEMTREE t, WORD ob, uint16_t places)
{
    FPTR(char) p = ted_text(t, ob);
    uint16_t k;

    for (k = 0; k <= places; k++)
        FPUT(char, p, k, 0);
}

static void set_text(GEMTREE t, WORD ob, char *s)
{
    TSET(t, ob, ob_spec.index, (int32_t)(uint32_t)(char FAR *)s);
}

#ifdef __CALYPSI_TARGET_6502__
/* 0, and volatile: cc6502 5.18 and 5.19 pass dialog's own t on to form_center
 * with _Zp still its scratch (b6asm found it; src/aes/objc.c's ob_zero
 * is the same cure).  A value it must compute stays in the register. */
static volatile uint8_t fj_zero;
#define FWD(t)  ((GEMTREE)((uint32_t)(t) | fj_zero))
#else
#define FWD(t)  (t)
#endif

/* A dialog drawn, done and taken down: the exit button. */
static WORD dialog(GEMTREE t, WORD edit)
{
    WORD x, y, w, h, b;

    form_center(FWD(t), &x, &y, &w, &h);
    form_dial(FMD_START, 0, 0, 0, 0, x, y, w, h);
    objc_draw(t, 0, 8, x, y, w, h);
    b = (WORD)(form_do(t, edit) & 0x7FFF);
    set_state(t, b, NORMAL);
    form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, w, h);
    return b;
}

static void edit_hosts(void)
{
    GEMTREE t;
    char name[FN_HOST_LEN + 1];
    WORD h;
    uint16_t k, n;

    graf_mouse(BUSYBEE, 0);
    read_hosts();
    graf_mouse(ARROW, 0);
    rsrc_gaddr(R_TREE, ADHOSTS, (GEMADDR *)&t);
    for (h = 0; h < FN_HOSTS; h++) {
        host_name(h, name);
        ted_put(t, HO1 + h, name, HO_PLACES);
    }
    if (dialog(t, HO1) != HOOK)
        return;
    for (h = 0; h < FN_HOSTS; h++) {
        ted_get(t, HO1 + h, name, HO_PLACES);
        n = slen(name);
        while (n && name[n - 1] == ' ')
            n--;
        for (k = 0; k < FN_HOST_LEN; k++)
            hosts[h * FN_HOST_LEN + k] = (uint8_t)(k < n ? name[k] : 0);
    }
    graf_mouse(BUSYBEE, 0);
    if (fn_write_hosts(hosts) != 0) {
        fn_present();
        graf_mouse(ARROW, 0);
        alert(ST_NOSAVE, 0, 0);
        graf_mouse(BUSYBEE, 0);
    }
    read_hosts();
    graf_mouse(ARROW, 0);
    if (view == V_HOSTS)
        refresh();
}

static uint16_t ip_text(char *d, const uint8_t *ip)
{
    uint16_t k = 0, i;

    for (i = 0; i < 4; i++) {
        k += udec(d + k, ip[i], 0);
        if (i < 3)
            d[k++] = '.';
    }
    d[k] = 0;
    return k;
}

static WORD same(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* The networks a scan finds, up to eight: their names in ssids, the
 * buttons' labels in nets.  How many. */
static WORD wifi_scan(void)
{
    uint8_t c4[4], sb[FN_SCAN_LEN];
    WORD n, i;
    uint16_t k;

    if (fn_scan(c4) != 0)
        return 0;
    n = c4[0] > 8 ? 8 : c4[0];
    for (i = 0; i < n; i++) {
        if (fn_scan_result(i, sb) != 0)
            return i;
        for (k = 0; k < FN_SSID_LEN - 1 && sb[k]; k++)
            ssids[i][k] = (char)sb[k];
        ssids[i][k] = 0;
        for (k = 0; k < WF_LABELW && ssids[i][k]; k++)
            nets[i][k] = ssids[i][k];
        nets[i][k] = 0;
    }
    return n;
}

static void wifi(void)
{
    GEMTREE t;
    WORD n, i, b, pick;
    uint8_t st[1];
    uint16_t k;
    uint32_t v;
    LONG r;

    rsrc_gaddr(R_TREE, ADWIFI, (GEMADDR *)&t);
    for (;;) {
        graf_mouse(BUSYBEE, 0);
        st[0] = 0;
        fn_wifi_status(st);
        if (fn_adapter(acbuf) != 0)
            for (k = 0; k < FN_AC_LEN; k++)
                acbuf[k] = 0;
        acbuf[FN_AC_SSID + FN_SSID_LEN - 1] = 0;
        acbuf[FN_AC_LEN - 1] = 0;
        n = wifi_scan();
        graf_mouse(ARROW, 0);
        k = rcpy(wl1, ST_WNET, sizeof wl1);
        k = cat(wl1, k, (const char *)acbuf + FN_AC_SSID, sizeof wl1 - 18);
        rcpy(wl1 + k, st[0] == FN_WIFI_UP ? ST_WUP : ST_WDOWN, (uint16_t)(sizeof wl1 - k));
        k = rcpy(wl2, ST_WADDR, sizeof wl2);
        k += ip_text(wl2 + k, acbuf + FN_AC_IP);
        k += rcpy(wl2 + k, ST_WVER, (uint16_t)(sizeof wl2 - k));
        cat(wl2, k, (const char *)acbuf + FN_AC_VERSION, sizeof wl2);
        v = (uint32_t)n;
        fill(wl3, sizeof wl3, ST_WFOUND, &v, 0);
        set_text(t, WFLINE1, wl1);
        set_text(t, WFLINE2, wl2);
        set_text(t, WFFOUND, wl3);
        pick = -1;
        for (i = 0; i < 8; i++) {
            if (i >= n)
                nets[i][0] = 0;
            set_text(t, WFNET1 + i, nets[i]);
            set_state(t, WFNET1 + i, i < n ? NORMAL : DISABLED);
            if (i < n && pick < 0 && same(ssids[i], (const char *)acbuf + FN_AC_SSID))
                pick = i;
        }
        if (pick < 0 && n)
            pick = 0;
        if (pick >= 0)
            set_state(t, WFNET1 + pick, SELECTED);
        ted_wipe(t, WFPASS, WF_PLACES);
        b = dialog(t, WFPASS);
        if (b != WFSCAN)
            break;
    }
    if (b != WFOK) {
        ted_wipe(t, WFPASS, WF_PLACES);
        return;
    }
    for (i = 0; i < n && !radio_on(t, WFNET1 + i); i++)
        ;
    if (i >= n) {
        ted_wipe(t, WFPASS, WF_PLACES);
        alert(ST_WNONE, 0, 0);
        return;
    }
    for (k = 0; k < FN_NETCFG_LEN; k++)
        netcfg[k] = 0;
    for (k = 0; k < FN_SSID_LEN - 1 && ssids[i][k]; k++)
        netcfg[k] = (uint8_t)ssids[i][k];
    ted_get(t, WFPASS, (char *)netcfg + FN_SSID_LEN, WF_PLACES);
    ted_wipe(t, WFPASS, WF_PLACES);
    graf_mouse(BUSYBEE, 0);
    r = fn_set_ssid(netcfg);
    for (k = 0; k < FN_NETCFG_LEN; k++)
        netcfg[k] = 0;
    if (r != 0)
        fn_present();
    graf_mouse(ARROW, 0);
    alert(r == 0 ? ST_WJOIN : ST_WNOJOIN, 0, ssids[i]);
}

BANK_TEXT("pb1")

/* -- what a person does ------------------------------------------------------- */

static void open_sel(void)
{
    if (sel < 0)
        return;
    if (view == V_HOSTS)
        open_host(sel);
    else if (view == V_DIR) {
        if (ent_flags((uint16_t)sel) & ENT_ISDIR)
            open_folder((uint16_t)sel);
        else
            mount((uint16_t)sel);
    }
}

static void about(void)
{
    GEMTREE t;
    WORD x, y, w, h;

    rsrc_gaddr(R_TREE, ADABOUT, (GEMADDR *)&t);
    form_center(t, &x, &y, &w, &h);
    form_dial(FMD_START, 0, 0, 0, 0, x, y, w, h);
    objc_draw(t, 0, 8, x, y, w, h);
    form_do(t, 0);
    set_state(t, ABOK, NORMAL);
    form_dial(FMD_FINISH, 0, 0, 0, 0, x, y, w, h);
}

/* A menu item; TRUE to quit. */
static WORD do_menu(WORD title_obj, WORD item)
{
    WORD quit = FALSE;

    switch (item) {
    case ABOUITEM:   about(); break;
    case OPENITEM:   open_sel(); break;
    case UPITEM:     go_up(); break;
    case MOUNTITEM:  open_sel(); break;
    case EJECTITEM:  eject(sel); break;
    case HOSTSITEM:  show_hosts(); break;
    case DRIVESITEM: show_drives(); break;
    case EHOSTITEM:  edit_hosts(); break;
    case WIFIITEM:   wifi(); break;
    case QUITITEM:   quit = TRUE; break;
    default: break;
    }
    if (title_obj)
        menu_tnormal(menu, title_obj, 1);
    return quit;
}

/* Does line i's name begin with c (upper case)?  A host's or a drive's
 * number counts too: 1 is the first slot. */
static WORD begins(uint16_t i, WORD c)
{
    WORD f;

    if (view != V_DIR && c == (WORD)('1' + i))
        return TRUE;
    if (view == V_DRIVES)
        return FALSE;
    if (view == V_HOSTS)
        host_name((WORD)i, line);
    else
        ent_name(i, line);
    f = (WORD)(uint8_t)line[0];
    if (f >= 'a' && f <= 'z')
        f = (WORD)(f - 32);
    return f == c;
}

/* The next line after the selection whose name begins with c, round to
 * the top: a long folder (a server's hundreds) crossed by its letters. */
static void jump(WORD c)
{
    WORD k, i;

    if (c >= 'a' && c <= 'z')
        c = (WORD)(c - 32);
    for (k = 1; k <= nrows; k++) {
        i = (WORD)(sel + k);
        if (i >= nrows)
            i = (WORD)(i - nrows);
        if (begins((uint16_t)i, c)) {
            select_row(i);
            return;
        }
    }
}

/* The selection moved by n lines, held to the list. */
static void step(WORD n)
{
    WORD i = (WORD)(sel + n);

    if (sel < 0)
        i = 0;
    if (i >= nrows)
        i = (WORD)(nrows - 1);
    if (i < 0)
        i = 0;
    select_row(i);
}

/* The list read again from the FujiNet: what was put on the server since
 * shows, without going out of the folder and back. */
static void reread(void)
{
    if (view == V_HOSTS)
        show_hosts();
    else if (view == V_DRIVES)
        show_drives();
    else if (!list_dir())
        show_hosts();
}

/* A key, by the desktop's rules (src/desk/desktop.c, hndl_kbd).  A
 * CONTROL-LETTER is its control character -- Return, Tab and Backspace,
 * which share one with a letter, told apart by their scan codes -- and
 * not CONTROL in the state: the ARROWS are CONTROL and - = + * on this
 * keyboard, and were taken for letters, so they never moved the
 * selection on an Atari (a 800XL, 2026-12-01).  With SHIFT an arrow is a
 * page.  Left goes up and right goes in; Esc reads the list again; a
 * letter or a digit goes to the next name that begins with it. */
#define KEY_UP     0x4800
#define KEY_DOWN   0x5000
#define KEY_LEFT   0x4B00
#define KEY_RIGHT  0x4D00
#define KEY_ESC    0x011B
#define KEY_RETURN 0x1C0D
#define KEY_TAB    0x0F09
#define KEY_BACKSP 0x0E08

static WORD do_key(WORD ks, WORD kr)
{
    WORD c = (WORD)(kr & 0xFF);
    WORD page = (WORD)rows();
    UWORD key = (UWORD)kr;

    if ((ks & 3) == 0)                  /* no SHIFT: a line */
        page = 1;
    if (c >= 1 && c <= 26 && key != KEY_RETURN && key != KEY_TAB
            && key != KEY_BACKSP) {
        switch (c + 'A' - 1) {
        case 'O': return do_menu(0, OPENITEM);
        case 'U': return do_menu(0, UPITEM);
        case 'M': return do_menu(0, MOUNTITEM);
        case 'E': if (view == V_DRIVES) return do_menu(0, EJECTITEM); break;
        case 'H': return do_menu(0, HOSTSITEM);
        case 'D': return do_menu(0, DRIVESITEM);
        case 'K': return do_menu(0, EHOSTITEM);
        case 'W': return do_menu(0, WIFIITEM);
        case 'Q': return do_menu(0, QUITITEM);
        default: break;
        }
        return FALSE;
    }
    switch (key) {
    case KEY_RETURN: open_sel(); break;
    case KEY_BACKSP:
    case KEY_LEFT:   go_up(); break;
    case KEY_RIGHT:
        if (view == V_HOSTS
            || (view == V_DIR && sel >= 0 && (ent_flags((uint16_t)sel) & ENT_ISDIR)))
            open_sel();
        break;
    case KEY_UP:     step((WORD)-page); break;
    case KEY_DOWN:   step(page); break;
    case KEY_ESC:    reread(); break;
    default:
        if (c > ' ' && c < 0x7F)
            jump(c);
        break;
    }
    return FALSE;
}

static void arrowed(WORD how)
{
    long r = rows();

    switch (how) {
    case WA_UPPAGE: scroll_to((long)top - r); break;
    case WA_DNPAGE: scroll_to((long)top + r); break;
    case WA_UPLINE: scroll_to((long)top - 1); break;
    case WA_DNLINE: scroll_to((long)top + 1); break;
    default: break;
    }
}

static void click(WORD mx, WORD my, WORD n)
{
    WORD row;

    if (mx < wx || mx >= wx + ww || my < wy || my >= wy + whh)
        return;
    row = (WORD)((my - wy) / hchar + (WORD)top);
    if (row >= nrows)
        return;
    select_row(row);
    if (n >= 2)
        open_sel();
}

int main(void)
{
    WORD wbox, hbox, dx, dy, dw, dh, a, b;
    WORD msgb[8], mx, my, mb, ks, kr, br, ev, done = FALSE;
    LONG a32;

    appl_init();
    shel_write(SWM_NEWMSG, NM_APTERM, 0, 0, 0);    /* AP_TERM: below */
    if (!rsrc_load("FUJINET.RSC")) {
        appl_exit();
        return 1;
    }
    a32 = Malloc((LONG)MAXENT * ENT_LEN);
    ents = FP_OF(uint8_t, a32);
    if (a32 <= 0) {
        form_alert(1, str(ST_NOMEM));
        rsrc_free();
        appl_exit();
        return 1;
    }
    graf_mouse(BUSYBEE, 0);
    while (fn_present() != 0) {
        graf_mouse(ARROW, 0);
        if (form_alert(1, str(ST_NOFUJI)) != 1) {
            Mfree(ents);
            rsrc_free();
            appl_exit();
            return 1;
        }
        graf_mouse(BUSYBEE, 0);
    }
    graf_mouse(ARROW, 0);
    vh = graf_handle(&wchar, &hchar, &wbox, &hbox);
    v_opnvwk(work_in, &vh, work_out);
    vst_alignment(vh, 0, 5, &a, &b);    /* text hangs from its top */
    rsrc_gaddr(R_TREE, ADMENU, (GEMADDR *)&menu);
    menu_bar(menu, 1);

    wind_get(0, WF_WORKXYWH, &dx, &dy, &dw, &dh);
    wh = wind_create(KIND, dx, dy, dw, dh);
    if (wh < 0) {
        menu_bar(menu, 0);
        v_clsvwk(vh);
        Mfree(ents);
        rsrc_free();
        appl_exit();
        return 1;
    }
    rcpy(title, ST_TITLE, sizeof title);
    wind_set_str(wh, WF_NAME, title);
    wind_open(wh, dx, dy, dw, dh);
    wind_get(wh, WF_WORKXYWH, &wx, &wy, &ww, &whh);
    show_hosts();

    while (!done) {
        ev = evnt_multi_moblk(MU_MESAG | MU_KEYBD | MU_BUTTON, 2, 1, 1, 0, 0,
                              msgb, 0, 0, &mx, &my, &mb, &ks, &kr, &br);
        if (ev & MU_MESAG) {
            switch (msgb[0]) {
            case MN_SELECTED:
                done = do_menu(msgb[3], msgb[4]);
                break;
            case AP_TERM:               /* a shutdown: nothing to keep */
                done = TRUE;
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
                if (msgb[3] == wh) {
                    if (view == V_HOSTS)
                        done = TRUE;
                    else
                        go_up();
                }
                break;
            case WM_MOVED:
                if (msgb[3] == wh) {
                    wind_set(wh, WF_CURRXYWH, msgb[4], msgb[5], msgb[6], msgb[7]);
                    wind_get(wh, WF_WORKXYWH, &wx, &wy, &ww, &whh);
                }
                break;
            case WM_ARROWED:
                if (msgb[3] == wh)
                    arrowed(msgb[4]);
                break;
            case WM_VSLID:
                if (msgb[3] == wh && (uint16_t)nrows > rows())
                    scroll_to((long)msgb[4] * (long)((uint16_t)nrows - rows()) / 1000L);
                break;
            default:
                break;
            }
        }
        if ((ev & MU_KEYBD) && !done)
            done = do_key(ks, kr);
        if ((ev & MU_BUTTON) && !done && wind_find(mx, my) == wh)
            click(mx, my, br);
    }
    wind_close(wh);
    wind_delete(wh);
    menu_bar(menu, 0);
    v_clsvwk(vh);
    Mfree(ents);
    rsrc_free();
    appl_exit();
    return 0;
}
