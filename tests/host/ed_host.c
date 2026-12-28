/* EDIT's text engine on the host (tests/host/test_edit.py): the same
 * src/apps/edbuf.c the Atari runs, driven by keys given as arguments.
 *
 *   ed_host IN OUT CAP KEY...
 *
 * IN is loaded into a CAP-byte buffer (the whole file must fit, as on the
 * Atari), each KEY is applied at the cursor, and the text is written to
 * OUT.  Then one line: "lines L eol E len N cur C col K".
 *
 *   t:TEXT  type TEXT, a byte at a time      n   Return
 *   b       Backspace                        x   Delete
 *   l r     left, right                      u d up, down (keeping the column)
 *   h e     the line's start, its end        g:N the cursor to N
 *   f:TEXT F:TEXT  the next TEXT at or after the cursor (F: any case);
 *           the cursor stays when there is none
 *   L:N     the start of line N (from 0)     z:N delete N bytes
 *   c:N     copy N bytes to the clipboard    v   paste it, cursor after it
 *   a:OLD/NEW  every OLD replaced, one undo step; the cursor after the last
 *   T:TEXT  type on, in the undo step there is
 *   w       > at the cursor and < at the start, one undo step
 *   U R     undo, redo                       S   the text has been saved
 *   p:K:TEXT paste TEXT, a clipboard whose line ends are of kind K
 *
 * Each KEY is an undo step of its own.  ED_UNDO is the journal's size.
 *
 * Built with -D__CALYPSI_TARGET_6502__ (build/ed_host6) it runs the 6502's
 * way through edbuf.c: the buffer a far address, here in a simulated far
 * bank, reached only through the fa_* below -- which refuse any byte
 * outside the buffer, so a page read or a paged move past its end fails
 * the run rather than reading something else.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "edbuf.h"

#ifdef __CALYPSI_TARGET_6502__
#define FAR_BASE 0x10037UL              /* bank 1, not page-aligned */
#define CLIP_BASE 0x20013UL             /* the clipboard, bank 2 */
#define CLIP_CAP  8000U
#define UNDO_BASE 0x30007UL             /* the undo journal, bank 3 */
static uint32_t undo_cap;
static uint8_t far_mem[0x30000];
static uint32_t far_cap;

static uint8_t *far_at(uint32_t a, unsigned n)
{
    if ((a < FAR_BASE || a + n > FAR_BASE + far_cap)
        && (a < CLIP_BASE || a + n > CLIP_BASE + CLIP_CAP)
        && (a < UNDO_BASE || a + n > UNDO_BASE + undo_cap)) {
        fprintf(stderr, "far access $%lX+%u outside the buffer\n", (unsigned long)a, n);
        exit(4);
    }
    return far_mem + (a - 0x10000UL);
}
uint8_t fa_rd8(uint32_t a) { return *far_at(a, 1); }
void fa_wr8(uint32_t a, uint8_t v) { *far_at(a, 1) = v; }
void fa_get(void *d, uint32_t s, unsigned short n) { memcpy(d, far_at(s, n), n); }
void fa_put(uint32_t d, const void *s, unsigned short n) { memcpy(far_at(d, n), s, n); }
#else
#define CLIP_CAP  8000U
#endif

int main(int argc, char **argv)
{
    EDBUF e, clip;
    EDUNDO undo;
    EDDONE done;
    uint16_t ucap = (uint16_t)atoi(getenv("ED_UNDO") ? getenv("ED_UNDO") : "40000");
    uint8_t *buf, *cbuf;
    uint16_t cap, cur = 0, goal = 0, n1, n2;
    ed_ptr p2;
    FILE *f;
    long n;
    int i;

    if (argc < 4) {
        fprintf(stderr, "usage: ed_host IN OUT CAP KEY...\n");
        return 2;
    }
    cap = (uint16_t)atoi(argv[3]);
#ifdef __CALYPSI_TARGET_6502__
    far_cap = cap;
    buf = far_at(FAR_BASE, cap);
    ed_init(&e, FAR_BASE, cap);
    cbuf = far_at(CLIP_BASE, CLIP_CAP);
    ed_init(&clip, CLIP_BASE, CLIP_CAP);
#else
    buf = malloc(cap);
    ed_init(&e, buf, cap);
    cbuf = malloc(CLIP_CAP);
    ed_init(&clip, cbuf, CLIP_CAP);
#endif
    f = fopen(argv[1], "rb");
    if (!f)
        return 1;
    n = (long)fread(buf, 1, cap, f);
    if (fgetc(f) != EOF) {
        printf("too big\n");
        return 3;
    }
    fclose(f);
    ed_loaded(&e, (uint16_t)n);
#ifdef __CALYPSI_TARGET_6502__
    undo_cap = ucap;
    ed_undo_init(&e, &undo, UNDO_BASE, ucap);
#else
    ed_undo_init(&e, &undo, malloc(ucap), ucap);
#endif
    for (i = 4; i < argc; i++) {
        const char *k = argv[i];
        int keep_goal = 0;

        if (k[0] != 'T' && k[0] != 'S')
            ed_step(&e);
        switch (k[0]) {
        case 'w':
            ed_insert(&e, cur, (const uint8_t *)">", 1);
            ed_insert(&e, 0, (const uint8_t *)"<", 1);
            cur = (uint16_t)(cur + 2);
            break;
        case 't':
        case 'T': {
            size_t j;
            for (j = 2; k[j]; j++)
                if (ed_insert(&e, cur, (const uint8_t *)k + j, 1))
                    cur++;
            break;
        }
        case 'n':
            if (ed_newline(&e, cur))
                cur = ed_right(&e, cur);
            break;
        case 'b': cur = ed_del_left(&e, cur); break;
        case 'x': cur = ed_del_right(&e, cur); break;
        case 'l': cur = ed_left(&e, cur); break;
        case 'r': cur = ed_right(&e, cur); break;
        case 'u': cur = ed_up(&e, cur, goal); keep_goal = 1; break;
        case 'd': cur = ed_down(&e, cur, goal); keep_goal = 1; break;
        case 'h': cur = ed_bol(&e, cur); break;
        case 'e': cur = ed_eolpos(&e, cur); break;
        case 'g': cur = (uint16_t)atoi(k + 2); break;
        case 'f':
        case 'F': {
            uint16_t at = ed_find(&e, cur, (const uint8_t *)k + 2,
                                  (uint16_t)strlen(k + 2), k[0] == 'F');
            if (at != ED_NONE)
                cur = at;
            break;
        }
        case 'U':
        case 'R':
            if (ed_undo(&e, k[0] == 'R', &done))
                cur = done.cur;
            break;
        case 'a': {
            const char *z = strchr(k, '/');
            uint16_t no = (uint16_t)(z - k - 2), at = 0;
            while ((at = ed_find(&e, at, (const uint8_t *)k + 2, no, 0)) != ED_NONE) {
                ed_delete(&e, at, no);
                ed_insert(&e, at, (const uint8_t *)z + 1, (uint16_t)strlen(z + 1));
                cur = at = (uint16_t)(at + strlen(z + 1));
            }
            break;
        }
        case 'S': ed_saved(&e); keep_goal = 1; break;
        case 'L': cur = ed_line_at(&e, (uint16_t)atoi(k + 2)); break;
        case 'z': ed_delete(&e, cur, (uint16_t)atoi(k + 2)); break;
        case 'c': {
            uint16_t end;
            ed_init(&clip, clip.b, CLIP_CAP);
            clip.eol = e.eol;
            if (!ed_paste(&clip, 0, &e, cur, (uint16_t)atoi(k + 2), &end))
                return 5;
            break;
        }
        case 'p': {
            size_t m = strlen(k + 4);
            ed_init(&clip, clip.b, CLIP_CAP);
            memcpy(cbuf, k + 4, m);
            ed_loaded(&clip, (uint16_t)m);
            clip.eol = (uint8_t)(k[2] - '0');
        }
        /* fall through */
        case 'v':
            ed_paste(&e, cur, &clip, 0, ed_len(&clip), &cur);
            break;
        default:
            fprintf(stderr, "no key %s\n", k);
            return 2;
        }
        if (!keep_goal)
            goal = ed_col(&e, ed_bol(&e, cur), cur);
    }
    f = fopen(argv[2], "wb");
    if (!f)
        return 1;
    ed_span(&e, &n1, &p2, &n2);
    fwrite(buf, 1, n1, f);
#ifdef __CALYPSI_TARGET_6502__
    fwrite(far_at(p2, n2), 1, n2, f);
#else
    fwrite(p2, 1, n2, f);
#endif
    fclose(f);
    printf("lines %u eol %u len %u cur %u col %u line %u dirty %u\n", e.lines, e.eol,
           ed_len(&e), cur, ed_col(&e, ed_bol(&e, cur), cur), ed_line_of(&e, cur), e.dirty);
    return 0;
}
