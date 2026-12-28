/* EDIT's undo: a journal of what was put in and taken out (edbuf.h).
 *
 * ed_insert and ed_delete write every change here, in a block of its own
 * from Malloc, one record after another:
 *
 *   n (2)  the n bytes  position (2)  n (2)  flags (1)
 *
 * n at both ends, so that it is read backwards by undo and forwards by
 * redo.  Both kinds of change keep their bytes: undo needs those taken
 * out, redo those put in.
 *
 * A STEP is what one ^Z takes back: the records from one that is not
 * JOINed to the last one that is.  ed_step says that the next change
 * begins one.  Inside a step, bytes put in right after the last ones
 * lengthen that record, so a typed line costs its own length and seven.
 *
 * FULL, it forgets whole steps from the oldest on; a step that does not
 * fit by itself cannot be undone, and neither can what came before it. */
#include "edbuf.h"

#define HEAD   2U
#define TAIL   5U
#define EXTRA  (HEAD + TAIL)
#define F_DEL  1U                   /* taken out; else put in */
#define F_JOIN 2U                   /* the same step as the one before */

#ifdef __CALYPSI_TARGET_6502__
void fa_get(void *dst, uint32_t src, unsigned short n);
void fa_put(uint32_t dst, const void *src, unsigned short n);
#define lget(u, d, at, n)  fa_get(d, (u)->b + (at), n)
#define lput(u, at, s, n)  fa_put((u)->b + (at), s, n)
#else
static void lget(const EDUNDO *u, uint8_t *d, uint16_t at, uint16_t n)
{
    ed_ptr b = u->b;
    uint16_t i;

    for (i = 0; i < n; i++)
        d[i] = b[(uint16_t)(at + i)];
}

static void lput(EDUNDO *u, uint16_t at, const uint8_t *s, uint16_t n)
{
    ed_ptr b = u->b;
    uint16_t i;

    for (i = 0; i < n; i++)
        b[(uint16_t)(at + i)] = s[i];
}
#endif

#define PIECE 64U
/* Not on the stack, and not a local's address handed on (C4,
 * tools/ccbug/b6): one record is looked at at a time. */
static uint8_t piece[PIECE];
static uint8_t end5[TAIL];
static uint16_t r_pos, r_n;         /* the record read last */
static uint8_t r_flags;

static uint16_t word(const uint8_t *s)
{
    uint16_t lo = s[0], hi = s[1];

    return (uint16_t)(lo | (uint16_t)(hi << 8));
}

/* The record that ends at `at`. */
static void read_before(const EDUNDO *u, uint16_t at)
{
    lget(u, end5, (uint16_t)(at - TAIL), TAIL);
    r_pos = word(end5);
    r_n = word(end5 + 2);
    r_flags = end5[4];
}

/* The record that starts at `at`; where the next one does. */
static uint16_t read_after(const EDUNDO *u, uint16_t at)
{
    lget(u, end5, at, HEAD);
    at = (uint16_t)(at + word(end5) + EXTRA);
    read_before(u, at);
    return at;
}

static void put_n(EDUNDO *u, uint16_t start, uint16_t n)
{
    end5[0] = (uint8_t)(n & 0xFFU);
    end5[1] = (uint8_t)(n >> 8);
    lput(u, start, end5, HEAD);
}

static void put_tail(EDUNDO *u, uint16_t at, uint16_t pos, uint16_t n,
                     uint8_t flags)
{
    end5[0] = (uint8_t)(pos & 0xFFU);
    end5[1] = (uint8_t)(pos >> 8);
    end5[2] = (uint8_t)(n & 0xFFU);
    end5[3] = (uint8_t)(n >> 8);
    end5[4] = flags;
    lput(u, at, end5, TAIL);
}

static void clear(EDUNDO *u)
{
    u->at = u->end = u->step = 0;
    u->saved = ED_NONE;
}

void ed_undo_init(EDBUF *e, EDUNDO *u, ed_ptr b, uint16_t cap)
{
    u->b = b;
    u->cap = cap;
    clear(u);
    u->saved = 0;                   /* the text as it is, is the file's */
    u->fresh = 1;
    u->off = 0;
    u->busy = 0;
    e->u = u;
}

void ed_step(EDBUF *e)
{
    EDUNDO *u = e->u;

    if (u) {
        u->fresh = 1;
        u->off = 0;
    }
}

void ed_saved(EDBUF *e)
{
    EDUNDO *u = e->u;

    e->dirty = 0;
    if (u) {
        u->saved = u->off ? ED_NONE : u->at;
        u->fresh = 1;               /* typing on does not join what is saved */
    }
}

/* Room for `need` more: the oldest steps dropped, a quarter of the block
 * at least so that it is not done at every key, but never the step being
 * made.  FALSE if that is not enough. */
static int make_room(EDUNDO *u, uint16_t need)
{
    uint16_t lim = u->fresh ? u->at : u->step, cut = 0, next = 0, want, n, k;

    if (need <= (uint16_t)(u->cap - u->at))
        return 1;
    if (need > u->cap)
        return 0;
    want = (uint16_t)(need - (uint16_t)(u->cap - u->at));
    if (want < (u->cap >> 2))
        want = (uint16_t)(u->cap >> 2);
    while (cut < want && cut < lim) {
        do {                        /* one step more */
            next = read_after(u, next);
            if (next < lim)
                read_after(u, next);
        } while (next < lim && (r_flags & F_JOIN));
        cut = next;
    }
    if (need > (uint16_t)(u->cap - (uint16_t)(u->at - cut)))
        return 0;
    n = (uint16_t)(u->at - cut);
    for (k = 0; k < n; k = (uint16_t)(k + next)) {
        next = (uint16_t)(n - k);
        if (next > PIECE)
            next = PIECE;
        lget(u, piece, (uint16_t)(cut + k), next);
        lput(u, k, piece, next);
    }
    u->at = n;
    u->step = (uint16_t)(u->step - (u->fresh ? u->step : cut));
    if (u->saved != ED_NONE)
        u->saved = u->saved >= cut ? (uint16_t)(u->saved - cut) : ED_NONE;
    return 1;
}

/* n bytes put in at p (s), or about to be taken out there (s is 0). */
void ed_log(EDBUF *e, uint16_t p, const uint8_t *s, uint16_t n)
{
    EDUNDO *u = e->u;
    uint16_t start, at, i, k;
    uint8_t flags = 0;

    if (!u || u->busy || u->off || !n)
        return;
    /* a change after an undo: what could be redone is gone */
    if (u->saved != ED_NONE && u->saved > u->at)
        u->saved = ED_NONE;
    u->end = u->at;
    if (n > (uint16_t)(0xFFFFU - EXTRA) || !make_room(u, (uint16_t)(n + EXTRA))) {
        clear(u);
        u->off = 1;
        u->end = 0;
        return;
    }
    if (!u->fresh && s && u->at) {
        read_before(u, u->at);
        if (!(r_flags & F_DEL) && (uint16_t)(r_pos + r_n) == p) {
            start = (uint16_t)(u->at - r_n - EXTRA);
            at = (uint16_t)(u->at - TAIL);
            lput(u, at, s, n);
            n = (uint16_t)(n + r_n);
            put_n(u, start, n);
            at = (uint16_t)(start + HEAD + n);
            put_tail(u, at, r_pos, n, r_flags);
            u->at = u->end = (uint16_t)(at + TAIL);
            return;
        }
    }
    start = u->at;
    if (u->fresh)
        u->step = start;
    else
        flags = F_JOIN;
    if (!s)
        flags |= F_DEL;
    u->fresh = 0;
    put_n(u, start, n);
    at = (uint16_t)(start + HEAD);
    if (s) {
        lput(u, at, s, n);
    } else {
        for (i = 0; i < n; i = (uint16_t)(i + k)) {
            k = (uint16_t)(n - i);
            if (k > PIECE)
                k = PIECE;
            for (start = 0; start < k; start++)
                piece[start] = ed_at(e, (uint16_t)(p + i + start));
            lput(u, (uint16_t)(at + i), piece, k);
        }
    }
    at = (uint16_t)(at + n);
    put_tail(u, at, p, n, flags);
    u->at = u->end = (uint16_t)(at + TAIL);
}

/* The bytes of the record at `at` put into the text. */
static void put_back(EDBUF *e, uint16_t at, uint16_t p, uint16_t n)
{
    uint16_t k;

    at = (uint16_t)(at + HEAD);
    while (n) {
        k = n < PIECE ? n : PIECE;
        lget(e->u, piece, at, k);
        ed_insert(e, p, piece, k);
        at = (uint16_t)(at + k);
        p = (uint16_t)(p + k);
        n = (uint16_t)(n - k);
    }
}

uint16_t ed_undo(EDBUF *e, int redo, EDDONE *d)
{
    EDUNDO *u = e->u;
    uint16_t count = 0, at, next, p, n;
    uint8_t flags;

    if (!u)
        return 0;
    d->low = ED_NONE;
    u->busy = 1;
    for (;;) {
        at = u->at;
        if (redo) {
            if (at >= u->end)
                break;
            next = read_after(u, at);
            if (count && !(r_flags & F_JOIN))
                break;
        } else {
            if (!at)
                break;
            read_before(u, at);
            at = next = (uint16_t)(at - r_n - EXTRA);
        }
        p = r_pos;
        n = r_n;
        flags = r_flags;
        d->cur = p;
        if (p < d->low)
            d->low = p;
        if (((flags & F_DEL) != 0) == (redo != 0)) {
            ed_delete(e, p, n);
        } else {
            put_back(e, at, p, n);
            d->cur = (uint16_t)(p + n);
        }
        u->at = next;
        count++;
        if (!redo && !(flags & F_JOIN))
            break;
    }
    u->busy = 0;
    u->fresh = 1;
    if (count)
        e->dirty = (uint8_t)(u->at != u->saved);
    return count;
}
