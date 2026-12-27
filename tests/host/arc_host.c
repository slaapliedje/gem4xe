/* GemARC's engine on the host (tests/host/test_gemarc.py): the same
 * src/apps/arccodec.c and arcfile.c the Atari runs, over stdio.
 *
 *   arc_host l ARCHIVE                 the members, one a line
 *   arc_host x ARCHIVE DIR             every member into DIR/
 *   arc_host a ARCHIVE TEMP DIR/ NAME...   NAMEs from DIR/ put in
 *
 * Built with -D__CALYPSI_TARGET_6502__ (build/arc_host6) it runs the
 * 6502's path: the tables, the buffers and the list in a simulated far
 * bank reached only through the fa_ below, which refuse any byte outside
 * what was handed out -- so a far access the engine makes directly, or
 * one past a table's end, stops the run.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "arcfile.h"

#ifdef __CALYPSI_TARGET_6502__
#define FAR_BASE 0x10037UL              /* bank 1, not page-aligned */
#define FAR_CAP  (160UL * 1024)
static uint8_t *far_mem;
static uint32_t far_used;

static uint8_t *far_at(uint32_t a, uint32_t n)
{
    if (a < FAR_BASE || a + n > FAR_BASE + far_used) {
        fprintf(stderr, "far access outside what was handed out: $%lX+%lu\n",
                (unsigned long)a, (unsigned long)n);
        exit(4);
    }
    return far_mem + (a - FAR_BASE);
}

static uint32_t far_take(uint32_t n)
{
    uint32_t a = FAR_BASE + far_used;
    if (!far_mem)
        far_mem = calloc(1, FAR_CAP);
    if (far_used + n > FAR_CAP)
        exit(5);
    far_used += n;
    memset(far_mem + (a - FAR_BASE), 0xA5, n);  /* not zero: nothing assumed */
    return a;
}

uint8_t fa_rd8(uint32_t a) { return *far_at(a, 1); }
void fa_wr8(uint32_t a, uint8_t v) { *far_at(a, 1) = v; }
uint16_t fa_rd16(uint32_t a) { uint16_t v; memcpy(&v, far_at(a, 2), 2); return v; }
void fa_wr16(uint32_t a, uint16_t v) { memcpy(far_at(a, 2), &v, 2); }
uint32_t fa_rd32(uint32_t a) { uint32_t v; memcpy(&v, far_at(a, 4), 4); return v; }
void fa_wr32(uint32_t a, uint32_t v) { memcpy(far_at(a, 4), &v, 4); }
void fa_get(void *d, uint32_t s, unsigned short n) { memcpy(d, far_at(s, n), n); }
void fa_put(uint32_t d, const void *s, unsigned short n) { memcpy(far_at(d, n), s, n); }
#define HOSTBUF(b, n) far_at((b), (uint32_t)(n))
#else
#define HOSTBUF(b, n) (b)
#endif

#define MAXF 16
static FILE *files[MAXF];

int pf_open(const char *name)
{
    int h;
    for (h = 0; h < MAXF && files[h]; h++)
        ;
    if (h == MAXF || !(files[h] = fopen(name, "rb")))
        return -1;
    return h;
}

int pf_create(const char *name)
{
    int h;
    for (h = 0; h < MAXF && files[h]; h++)
        ;
    if (h == MAXF || !(files[h] = fopen(name, "wb")))
        return -1;
    return h;
}

long pf_read(int h, ARC_FP(uint8_t) buf, long n)
{
    return (long)fread(HOSTBUF(buf, n), 1, (size_t)n, files[h]);
}

long pf_write(int h, ARC_FP(const uint8_t) buf, long n)
{
    return (long)fwrite(HOSTBUF(buf, n), 1, (size_t)n, files[h]);
}

#ifdef __CALYPSI_TARGET_6502__
long pf_readn(int h, uint8_t *buf, long n)
{
    return (long)fread(buf, 1, (size_t)n, files[h]);
}
#endif

long pf_seek(int h, long offset)
{
    return fseek(files[h], offset, SEEK_SET) ? -1 : offset;
}

void pf_close(int h)
{
    fclose(files[h]);
    files[h] = 0;
}

int pf_delete(const char *name)
{
    return remove(name);
}

int pf_rename(const char *from, const char *to)
{
    return rename(from, to);
}

void pf_stamp(const char *name, uint16_t *date, uint16_t *time)
{
    struct stat st;
    struct tm *t;
    if (stat(name, &st))
        return;
    t = localtime(&st.st_mtime);
    *date = (uint16_t)(((t->tm_year - 80) << 9) | ((t->tm_mon + 1) << 5) | t->tm_mday);
    *time = (uint16_t)((t->tm_hour << 11) | (t->tm_min << 5) | (t->tm_sec / 2));
}

void pf_setstamp(int h, uint16_t date, uint16_t time)
{
    (void)h; (void)date; (void)time;
}

void arc_progress(const char *name)
{
    (void)name;
}

#ifdef __CALYPSI_TARGET_6502__
static uint32_t list;
#else
static uint16_t prefix[ARC_LZW_ENTRIES];
static uint8_t suffix[ARC_LZW_ENTRIES], stack[ARC_LZW_ENTRIES];
static uint32_t htab[ARC_HASH];
static uint16_t codetab[ARC_HASH];
static uint8_t ib[2048], ob[2048];
static ARC_ENTRY list[512];
#endif

int main(int argc, char **argv)
{
    uint16_t n, i;
    int r;
    ARC_ENTRY e;

#ifdef __CALYPSI_TARGET_6502__
    {
        uint32_t p = far_take(2UL * ARC_LZW_ENTRIES), s = far_take(ARC_LZW_ENTRIES);
        uint32_t k = far_take(ARC_LZW_ENTRIES), h = far_take(4UL * ARC_HASH);
        uint32_t c = far_take(2UL * ARC_HASH);
        uint32_t ib = far_take(2048), ob = far_take(2048);
        list = far_take(512UL * sizeof(ARC_ENTRY));
        arc_tables(p, s, k, h, c);
        arc_buffers(ib, ob, 2048);
    }
#else
    arc_tables(prefix, suffix, stack, htab, codetab);
    arc_buffers(ib, ob, sizeof ib);
#endif
    if (argc == 3 && !strcmp(argv[1], "l")) {
        r = arc_list(argv[2], list, 512, &n);
        for (i = 0; i < n; i++) {
            arc_entry_get(&e, list, i);
            printf("%s %u %lu %lu %04X %04X %04X\n", e.name,
                   e.method, (unsigned long)e.csize,
                   (unsigned long)e.osize, e.crc,
                   e.date, e.time);
        }
        return r;
    }
    if (argc == 4 && !strcmp(argv[1], "x")) {
        char out[1024];
        int bad = 0;
        r = arc_list(argv[2], list, 512, &n);
        if (r)
            return r;
        for (i = 0; i < n; i++) {
            arc_entry_get(&e, list, i);
            snprintf(out, sizeof out, "%s/%s", argv[3], e.name);
            r = arc_extract(argv[2], ARC_EAT(list, i), out);
            printf("%s %d\n", e.name, r);
            bad |= r != 0;
        }
        return bad;
    }
    if (argc >= 6 && !strcmp(argv[1], "a")) {
        static char names[ARC_ADD_MAX][ARC_NAMELEN];
        uint16_t c = 0;
        for (i = 5; i < argc && c < ARC_ADD_MAX; i++, c++) {
            strncpy(names[c], argv[i], ARC_NAMELEN - 1);
            names[c][ARC_NAMELEN - 1] = 0;
        }
        r = arc_add(argv[2], argv[3], argv[4], names, c, list, 512);
        printf("add %d\n", r);
        return r;
    }
    fprintf(stderr, "usage: arc_host l|x|a ...\n");
    return 2;
}
