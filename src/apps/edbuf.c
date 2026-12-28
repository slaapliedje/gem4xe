/* EDIT's text: a gap buffer and the file's own line ends (edbuf.h). */
#include "edbuf.h"

#define EOL_ATARI 0x9B

#ifdef __CALYPSI_TARGET_6502__
/* ON THE 6502 the text is far, and a byte read through fa_rd8 maps its
 * bank in and out each time; nearly every read here walks forward from
 * the last, so one page of the buffer is kept near and read from.  An
 * edit writes through it, and a gap move goes a page at a time through
 * the same page, which is then forgotten. */
uint8_t  fa_rd8(uint32_t a);
void     fa_wr8(uint32_t a, uint8_t v);
void     fa_get(void *dst, uint32_t src, unsigned short n);
void     fa_put(uint32_t dst, const void *src, unsigned short n);

#define PAGE 256U
static uint8_t page[PAGE];
static uint16_t page_at = 0xFFFFU;      /* the buffer offset it holds; none */
static const EDBUF *page_of;

static void forget(void)
{
    page_at = 0xFFFFU;
}

static uint8_t rd(const EDBUF *e, uint16_t i)
{
    uint16_t at = (uint16_t)(i & 0xFF00U), n;

    if (at != page_at || e != page_of) {
        n = (uint16_t)(e->cap - at);
        if (n > PAGE)
            n = PAGE;
        fa_get(page, e->b + at, n);
        page_at = at;
        page_of = e;
    }
    return page[i & 0xFFU];
}

static void wr(EDBUF *e, uint16_t i, uint8_t v)
{
    fa_wr8(e->b + i, v);
    if ((uint16_t)(i & 0xFF00U) == page_at && e == page_of)
        page[i & 0xFFU] = v;
}

/* n bytes from b[s] to b[d], a page at a time, in the order an overlap
 * needs: from the front when they move down, from the back when up. */
static void move(EDBUF *e, uint16_t d, uint16_t s, uint16_t n)
{
    uint16_t k;

    forget();
    while (n) {
        k = n < PAGE ? n : PAGE;
        if (d < s) {
            fa_get(page, e->b + s, k);
            fa_put(e->b + d, page, k);
            d = (uint16_t)(d + k);
            s = (uint16_t)(s + k);
        } else {
            fa_get(page, e->b + (uint16_t)(s + n - k), k);
            fa_put(e->b + (uint16_t)(d + n - k), page, k);
        }
        n = (uint16_t)(n - k);
    }
}
#else
#define forget()
#define rd(e, i)      ((e)->b[i])
#define wr(e, i, v)   ((e)->b[i] = (v))
#endif

void ed_init(EDBUF *e, ed_ptr buf, uint16_t cap)
{
    forget();
    e->b = buf;
    e->cap = cap;
    e->gs = 0;
    e->ge = cap;
    e->lines = 1;
    e->eol = ED_ATARI;
    e->dirty = 0;
    e->u = 0;
}

uint16_t ed_len(const EDBUF *e)
{
    uint16_t gap = (uint16_t)(e->ge - e->gs);

    return (uint16_t)(e->cap - gap);
}

uint16_t ed_room(const EDBUF *e)
{
    return (uint16_t)(e->ge - e->gs);
}

uint8_t ed_at(const EDBUF *e, uint16_t p)
{
    uint16_t gs = e->gs;

    if (p < gs)
        return rd(e, p);
    return rd(e, (uint16_t)(p + (uint16_t)(e->ge - gs)));
}

void ed_span(const EDBUF *e, uint16_t *n1, ed_ptr *p2, uint16_t *n2)
{
    uint16_t ge = e->ge;

    *n1 = e->gs;
    *p2 = e->b + ge;
    *n2 = (uint16_t)(e->cap - ge);
}

uint16_t ed_eol_at(const EDBUF *e, uint16_t p)
{
    uint16_t len = ed_len(e);
    uint8_t c, kind = e->eol;

    if (p >= len)
        return 0;
    c = ed_at(e, p);
    if (kind == ED_ATARI)
        return (uint16_t)(c == EOL_ATARI);
    if (kind == ED_LF)
        return (uint16_t)(c == '\n');
    if (kind == ED_CR)
        return (uint16_t)(c == '\r');
    if (c != '\r' || (uint16_t)(p + 1) >= len)
        return 0;
    return (uint16_t)(ed_at(e, (uint16_t)(p + 1)) == '\n' ? 2 : 0);
}

uint16_t ed_eol_before(const EDBUF *e, uint16_t p)
{
    if (p == 0)
        return 0;
    if (e->eol == ED_CRLF) {
        if (p < 2)
            return 0;
        return ed_eol_at(e, (uint16_t)(p - 2));
    }
    return ed_eol_at(e, (uint16_t)(p - 1));
}

uint16_t ed_bol(const EDBUF *e, uint16_t p)
{
    while (p > 0 && !ed_eol_before(e, p))
        p--;
    return p;
}

uint16_t ed_eolpos(const EDBUF *e, uint16_t p)
{
    uint16_t len = ed_len(e);

    while (p < len && !ed_eol_at(e, p))
        p++;
    return p;
}

uint16_t ed_next(const EDBUF *e, uint16_t p)
{
    uint16_t q = ed_eolpos(e, p);

    return (uint16_t)(q + ed_eol_at(e, q));
}

uint16_t ed_prev(const EDBUF *e, uint16_t p)
{
    uint16_t b = ed_bol(e, p), k;

    if (b == 0)
        return 0;
    k = ed_eol_before(e, b);
    return ed_bol(e, (uint16_t)(b - k));
}

uint16_t ed_left(const EDBUF *e, uint16_t p)
{
    uint16_t k;

    if (p == 0)
        return 0;
    k = ed_eol_before(e, p);
    return (uint16_t)(p - (k ? k : 1));
}

uint16_t ed_right(const EDBUF *e, uint16_t p)
{
    uint16_t k;

    if (p >= ed_len(e))
        return p;
    k = ed_eol_at(e, p);
    return (uint16_t)(p + (k ? k : 1));
}

uint16_t ed_width(const EDBUF *e, uint8_t c, uint16_t col)
{
    if (c == '\t' && e->eol != ED_ATARI)
        return (uint16_t)(ED_TAB - col % ED_TAB);
    return 1;
}

uint16_t ed_col(const EDBUF *e, uint16_t bol, uint16_t p)
{
    uint16_t c = 0;

    while (bol < p) {
        c = (uint16_t)(c + ed_width(e, ed_at(e, bol), c));
        bol++;
    }
    return c;
}

uint16_t ed_atcol(const EDBUF *e, uint16_t bol, uint16_t col)
{
    uint16_t len = ed_len(e), c = 0, w;

    while (bol < len && !ed_eol_at(e, bol)) {
        w = ed_width(e, ed_at(e, bol), c);
        if ((uint16_t)(c + w) > col)
            break;
        c = (uint16_t)(c + w);
        bol++;
    }
    return bol;
}

uint16_t ed_up(const EDBUF *e, uint16_t p, uint16_t goal)
{
    if (ed_bol(e, p) == 0)
        return p;
    return ed_atcol(e, ed_prev(e, p), goal);
}

uint16_t ed_down(const EDBUF *e, uint16_t p, uint16_t goal)
{
    uint16_t q = ed_eolpos(e, p), k = ed_eol_at(e, q);

    if (!k)
        return p;
    return ed_atcol(e, (uint16_t)(q + k), goal);
}

/* Line ends that START from a to z (z itself excluded). */
static uint16_t count(const EDBUF *e, uint16_t a, uint16_t z)
{
    uint16_t n = 0, k;

    while (a < z) {
        k = ed_eol_at(e, a);
        if (k) {
            n++;
            a = (uint16_t)(a + k);
        } else {
            a++;
        }
    }
    return n;
}

/* The gap moved to p. */
static void gap_to(EDBUF *e, uint16_t p)
{
    uint16_t gs = e->gs, ge = e->ge;
#ifdef __CALYPSI_TARGET_6502__
    uint16_t n;

    if (p < gs) {                       /* text before the gap goes after */
        n = (uint16_t)(gs - p);
        move(e, (uint16_t)(ge - n), p, n);
        gs = p;
        ge = (uint16_t)(ge - n);
    } else if (p > gs) {                /* text after it comes before */
        n = (uint16_t)(p - gs);
        move(e, gs, ge, n);
        gs = p;
        ge = (uint16_t)(ge + n);
    }
#else
    uint8_t FAR *b = e->b;

    while (p < gs) {                    /* text before the gap goes after */
        gs--;
        ge--;
        b[ge] = b[gs];
    }
    while (p > gs) {                    /* text after it comes before */
        b[gs] = b[ge];
        gs++;
        ge++;
    }
#endif
    e->gs = gs;
    e->ge = ge;
}

static uint16_t lo_of(uint16_t p)
{
    return (uint16_t)(p ? p - 1 : 0);
}

static uint16_t hi_of(const EDBUF *e, uint16_t p)
{
    uint16_t len = ed_len(e);

    return (uint16_t)(p < len ? p + 1 : len);
}

/* A change at p can make or break a line end only at p's neighbours: a
 * CR LF split by an insert, or joined by a delete.  So the line ends are
 * counted in that window before and after, not in the whole text. */
int ed_insert(EDBUF *e, uint16_t p, const uint8_t *s, uint16_t n)
{
    uint16_t lo = lo_of(p), before, after, i, lines;

    if (n > ed_room(e))
        return 0;
    ed_log(e, p, s, n);
    before = count(e, lo, hi_of(e, p));
    gap_to(e, p);
    for (i = 0; i < n; i++)
        wr(e, (uint16_t)(p + i), s[i]);
    e->gs = (uint16_t)(p + n);
    after = count(e, lo, hi_of(e, (uint16_t)(p + n)));
    lines = e->lines;
    e->lines = (uint16_t)(lines + after - before);
    e->dirty = 1;
    return 1;
}

int ed_newline(EDBUF *e, uint16_t p)
{
    uint8_t s[2];
    uint16_t n = 1;

    switch (e->eol) {
    case ED_CRLF: s[0] = '\r'; s[1] = '\n'; n = 2; break;
    case ED_LF:   s[0] = '\n'; break;
    case ED_CR:   s[0] = '\r'; break;
    default:      s[0] = EOL_ATARI; break;
    }
    return ed_insert(e, p, s, n);
}

void ed_delete(EDBUF *e, uint16_t p, uint16_t n)
{
    uint16_t lo = lo_of(p), before, after, len = ed_len(e), lines, ge;

    if (p >= len)
        return;
    if (n > (uint16_t)(len - p))
        n = (uint16_t)(len - p);
    ed_log(e, p, 0, n);
    before = count(e, lo, hi_of(e, (uint16_t)(p + n)));
    gap_to(e, p);
    ge = e->ge;
    e->ge = (uint16_t)(ge + n);
    after = count(e, lo, hi_of(e, p));
    lines = e->lines;
    e->lines = (uint16_t)(lines + after - before);
    e->dirty = 1;
}

uint16_t ed_del_right(EDBUF *e, uint16_t p)
{
    uint16_t k;

    if (p >= ed_len(e))
        return p;
    k = ed_eol_at(e, p);
    ed_delete(e, p, k ? k : 1);
    return p;
}

uint16_t ed_del_left(EDBUF *e, uint16_t p)
{
    uint16_t k, n;

    if (p == 0)
        return 0;
    k = ed_eol_before(e, p);
    n = k ? k : 1;
    ed_delete(e, (uint16_t)(p - n), n);
    return (uint16_t)(p - n);
}

uint16_t ed_lines_in(const EDBUF *e, uint16_t a, uint16_t z)
{
    return count(e, a, z);
}

/* Counted from whichever end of the text is nearer. */
uint16_t ed_line_of(const EDBUF *e, uint16_t p)
{
    uint16_t len = ed_len(e);

    if (p > (len >> 1))
        return (uint16_t)(e->lines - 1 - count(e, p, len));
    return count(e, 0, p);
}

uint16_t ed_line_at(const EDBUF *e, uint16_t line)
{
    uint16_t p = 0, q, k;

    while (line--) {
        q = ed_eolpos(e, p);
        k = ed_eol_at(e, q);
        if (!k)
            break;
        p = (uint16_t)(q + k);
    }
    return p;
}

/* A character as a search that folds sees it. */
static uint8_t folded(uint8_t c, uint8_t atari)
{
    if (atari && c != EOL_ATARI)
        c = (uint8_t)(c & 0x7F);
    if (c >= 'a' && c <= 'z')
        c = (uint8_t)(c - 0x20);
    return c;
}

uint16_t ed_find(const EDBUF *e, uint16_t from, const uint8_t *s, uint16_t n,
                 int fold)
{
    uint16_t len = ed_len(e), last, i;
    uint8_t atari = (uint8_t)(e->eol == ED_ATARI), c, w, first;

    if (n == 0 || n > len)
        return ED_NONE;
    last = (uint16_t)(len - n);
    first = s[0];
    if (fold)
        first = folded(first, atari);
    for (; from <= last; from++) {
        c = ed_at(e, from);
        if (fold)
            c = folded(c, atari);
        if (c != first)
            continue;
        for (i = 1; i < n; i++) {
            c = ed_at(e, (uint16_t)(from + i));
            w = s[i];
            if (fold) {
                c = folded(c, atari);
                w = folded(w, atari);
            }
            if (c != w)
                break;
        }
        if (i >= n)
            return from;
    }
    return ED_NONE;
}

#define PIECE 64U                   /* bytes put in at a time */

int ed_paste(EDBUF *e, uint16_t p, const EDBUF *from, uint16_t a, uint16_t n,
             uint16_t *end)
{
    uint8_t piece[PIECE];
    uint16_t z, k = 0, w, len = ed_len(from);
    uint8_t same = (uint8_t)(from->eol == e->eol);
    uint32_t size;

    if (a > len)
        a = len;
    if (n > (uint16_t)(len - a))
        n = (uint16_t)(len - a);
    z = (uint16_t)(a + n);
    size = n;
    if (!same) {
        w = count(from, a, z);
        if (from->eol == ED_CRLF)
            size -= w;
        if (e->eol == ED_CRLF)
            size += w;
    }
    if (size > ed_room(e))
        return 0;
    while (a < z) {
        w = same ? 0 : ed_eol_at(from, a);
        if (w) {
            a = (uint16_t)(a + w);
            if (e->eol == ED_CRLF || e->eol == ED_CR)
                piece[k++] = '\r';
            if (e->eol == ED_CRLF || e->eol == ED_LF)
                piece[k++] = '\n';
            if (e->eol == ED_ATARI)
                piece[k++] = EOL_ATARI;
        } else {
            piece[k++] = ed_at(from, a);
            a++;
        }
        if (k >= PIECE - 1 || a >= z) {
            ed_insert(e, p, piece, k);
            p = (uint16_t)(p + k);
            k = 0;
        }
    }
    *end = p;
    return 1;
}

void ed_loaded(EDBUF *e, uint16_t n)
{
    uint16_t i;
    uint8_t c, kind = ED_ATARI;

    forget();
    e->gs = n;
    e->ge = e->cap;
    for (i = 0; i < n; i++) {
        c = rd(e, i);
        if (c == EOL_ATARI)
            break;
        if (c == '\n') {
            kind = ED_LF;
            break;
        }
        if (c == '\r') {
            kind = (uint8_t)((uint16_t)(i + 1) < n && rd(e, (uint16_t)(i + 1)) == '\n'
                             ? ED_CRLF : ED_CR);
            break;
        }
    }
    e->eol = kind;
    e->lines = (uint16_t)(count(e, 0, n) + 1);
    e->dirty = 0;
}
