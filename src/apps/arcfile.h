/* GemARC's archives: the members listed, taken out and put in.
 *
 * Portable like src/apps/arccodec.c.  The files are the platform's --
 * GEMDOS in src/apps/gemarc.c, stdio in tests/host/arc_host.c -- through
 * the pf_ functions below. */
#ifndef GEMARC_FILE_H
#define GEMARC_FILE_H

#include "arccodec.h"

typedef struct {
    char     name[ARC_NAMELEN];     /* as the archive spells it, NUL ended */
    uint8_t  method;
    uint8_t  sel;                   /* the program's: chosen in the list */
    uint16_t date, time;            /* MS-DOS's, as GEMDOS's */
    uint16_t crc;
    uint32_t csize, osize;
    uint32_t data;                  /* where its data starts in the file */
} ARC_ENTRY;

/* What went wrong with an archive as a whole, beside arccodec.h's. */
#define ARC_E_OPEN    10            /* the archive would not open */
#define ARC_E_NOTARC  11            /* it is not an ARC archive */
#define ARC_E_SOURCE  12            /* a file to add would not open */
#define ARC_E_CREATE  13            /* a file to write would not be made */
#define ARC_E_MEMORY  14
#define ARC_E_FULL    15            /* more members than the list holds */

/* The list (ARC_EP) is the caller's, far; element i of it is ARC_EAT. */
#define ARC_EP           ARC_FP(ARC_ENTRY)
#ifdef __CALYPSI_TARGET_6502__
#define ARC_EAT(l, i)    ((l) + (uint32_t)(i) * (uint32_t)sizeof(ARC_ENTRY))
typedef char (*ARC_NAMES)[ARC_NAMELEN];     /* near, as ARC_STR is */
#else
#define ARC_EAT(l, i)    (&(l)[i])
typedef char FAR (*ARC_NAMES)[ARC_NAMELEN];
#endif

/* -- the platform's ----------------------------------------------------- */
int  pf_open(ARC_STR name);                 /* a handle, or <0 */
int  pf_create(ARC_STR name);
long pf_read(int h, ARC_FP(uint8_t) buf, long n);
long pf_write(int h, ARC_FP(const uint8_t) buf, long n);
/* into a near buffer: the 6502's own; pf_read itself elsewhere */
#ifdef __CALYPSI_TARGET_6502__
long pf_readn(int h, uint8_t *buf, long n);
#else
#define pf_readn(h, b, n) pf_read((h), (b), (n))
#endif
long pf_seek(int h, long offset);           /* from the start */
void pf_close(int h);
int  pf_delete(ARC_STR name);
int  pf_rename(ARC_STR from, ARC_STR to);
/* A file's date and time, MS-DOS's words, for a member made of it; and
 * set on a file being written, if the DOS can (0s are left alone). */
void pf_stamp(ARC_STR name, uint16_t *date, uint16_t *time);
void pf_setstamp(int h, uint16_t date, uint16_t time);
/* Told each member's name as it is taken out or put in. */
void arc_progress(ARC_STR name);

/* The two buffers the files are read and written through, each `size`
 * bytes, and the codec's tables (arccodec.h arc_tables) -- the caller's
 * memory, all of it. */
void arc_buffers(ARC_FP(uint8_t) in, ARC_FP(uint8_t) out, uint16_t size);

/* The members of `path`, up to `max` of them, into `list`; *n how many.
 * ARC_OK, or ARC_E_OPEN / ARC_E_NOTARC / ARC_E_FULL (the first `max` are
 * there all the same). */
int arc_list(ARC_STR path, ARC_EP list, uint16_t max, uint16_t *n);

/* One member out of `archive` into the file `out`. */
int arc_extract(ARC_STR archive, ARC_EP e, ARC_STR out);

/* An archive made, or made again, with the files in `dir` named in
 * `names` (`count` of them, each "NAME.EXT") put in: a member of the same
 * name is replaced, the rest kept, the members in name order as ARC keeps
 * them.  Written to `temp` and renamed over `archive` when it is whole,
 * so a failure leaves the old one as it was.  `archive` need not exist. */
int arc_add(ARC_STR archive, ARC_STR temp, ARC_STR dir, ARC_NAMES names,
            uint16_t count, ARC_EP list, uint16_t max);
#define ARC_ADD_MAX 64                  /* files in one arc_add */

/* "FILE.EXT" as a member is named: upper case, eight and three. */
void arc_member_name(ARC_STR from, char *to);

/* Element i of a list, to and from a near ARC_ENTRY. */
void arc_entry_get(ARC_ENTRY *to, ARC_EP list, uint16_t i);
void arc_entry_put(ARC_EP list, uint16_t i, const ARC_ENTRY *e);

#endif
