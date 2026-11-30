/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* gem.h -- what a gem4xe application sees of GEM.
 *
 * An application is a separate program: it is linked against nothing of
 * gem4xe's and knows no address inside it.  It reaches the VDI and the AES
 * the way an ST program reaches them through trap #2 -- by a software
 * interrupt, here the 65816's COP, with a parameter block whose five (VDI)
 * or six (AES) fields point at the caller's own arrays:
 *
 *     COP #$56   VDI     X:C = address of a VDIPB     (vdi_call)
 *     COP #$41   AES     X:C = address of an AESPB    (aes_call)
 *     COP #$44   GEMDOS  X:C = address of a GDPB      (dos_call)
 *
 * The block layouts are the ST's (the AES's and GEMDOS's function numbers
 * too), so a GEM binding written for the ST needs only its trap replaced.
 * The signature bytes are letters, 'V', 'A' and 'D', because the ST's trap
 * numbers do not fit this machine: $00 and $01 are Rapidus OS's own COPs
 * and $80-$FF are reserved by WDC (src/sys/abi.h).  A program built with
 * the old ones ($73, $C8, $01) is refused by the loader: rebuild it.
 * Those three are the whole set, and a COP with any other signature is
 * not a gem4xe call at all: under Rapidus OS it is handed to that OS
 * through its own vector, and without one it is refused, counted, and
 * RETURNS WITH THE BLOCK UNTOUCHED -- so a hand-rolled gate does nothing
 * and says nothing.  There is no safe way to report it either: the
 * block's address came from X:C by this convention, and a call that does
 * not follow the convention may not have put a block there at all, so
 * writing an error into it could scribble on the caller.  $42 'B' and
 * $58 'X' are held for a BIOS and an XBIOS if they are ever built
 * (docs/phase41.md); until then nothing answers them.
 * gem4xe copies the caller's arrays in before the call
 * and out after it -- the DRI entry discipline -- so an application's
 * arrays may be exactly as large as its own calls need, and nothing of the
 * application's is ever read while the call is not in progress.
 *
 * On return A, X and Y are undefined; D, DB, S and P are as they were.
 * Trees and forms the AES reads IN PLACE are addressed with 16 bits inside
 * gem4xe (the small data model), so they must be in bank $00 -- which is
 * where an application's data is, its near region being a slice of bank $00
 * (src/app/gemapp.scm).  STRINGS may be FAR: a --data-model=large program
 * keeps its literals in far memory, and the shim brings one down before
 * the call (src/sys/abi.c).  Three sizes, in the order a string grows:
 *
 *   rsrc_load, menu_text and the fsel dialog title copy into a 64-byte
 *   near scratch (near_str), so 63 bytes;
 *
 *   form_alert takes the AES's pool instead (pool_str), so 511 -- an
 *   alert a screen can hold does not fit in the scratch;
 *
 *   menu_register, wind_set(WF_NAME) and WF_INFO copy NOTHING.  The AES
 *   keeps all 24 bits of the address and reads the string again when it
 *   needs it, as the ST's does (src/sys/abi.c case 35, src/aes/wind.c
 *   w_ptext).  A string of ANY LENGTH is accepted, near or far, and an
 *   application may edit it in place and be seen to.
 *
 *   menu_register must not bounce, in particular: the AES keeps a
 *   registered name for the life of the machine, and near_str's cursor
 *   winds back to zero on the next call that uses it.
 *
 * A second far string in one call -- which fsel's path/selection,
 * shel_write and shel_find are -- still wants bank $00.
 */
#ifndef GEM4XE_APP_GEM_H
#define GEM4XE_APP_GEM_H

#include "portab.h"
#include <stdint.h>
#include <stddef.h>

typedef short          WORD;
typedef unsigned short UWORD;
typedef long           LONG;

/* gemlib's spelling for a workstation handle. The ST's bindings declare
 * every VDI entry point as taking one of these rather than a bare WORD,
 * so a portable backend written against them names the type -- retroplat's
 * Atari backend does, in the one line it takes to say
 * `void atari_select_font(VdiHdl vdi, ...)`. Adding it costs nothing here
 * and is the difference between that backend compiling and not. */
typedef short          VdiHdl;

/* The five VDI arrays and the six AES arrays, by far pointer: 32 bits in
 * memory each, which makes the block the ST's byte for byte. */
typedef struct {
    WORD FAR *contrl;
    WORD FAR *intin;
    WORD FAR *ptsin;
    WORD FAR *intout;
    WORD FAR *ptsout;
} VDIPB;

typedef struct {
    WORD FAR *control;
    WORD FAR *global;
    WORD FAR *int_in;
    WORD FAR *int_out;
    LONG FAR *addr_in;
    LONG FAR *addr_out;
} AESPB;

/* GEMDOS's block is the ST's trap #1 stack frame with the result in front
 * of it: the function number, then the arguments in the ST's order and
 * sizes (WORD 2, LONG 4), little-endian.  20 bytes holds the longest,
 * Pexec's. */
typedef struct {
    LONG ret;
    WORD fn;
    WORD arg[7];
} GDPB;

/* The three entry points (src/app/gemabi.s).  SIMPLE_CALL puts the
 * block's address in X:C, which is where the COP handler looks. */
SIMPLE_CALL void vdi_call(VDIPB FAR *pb);
SIMPLE_CALL void aes_call(AESPB FAR *pb);
SIMPLE_CALL void dos_call(GDPB FAR *pb);

typedef struct {
    WORD g_x, g_y, g_w, g_h;
} GRECT;

/* -- The AES object, as in aes.h.  ob_spec is four bytes whose low word
 * holds a bank-$00 address for the types that point at something, and it
 * is declared as the union gemlib declares, so that a program written
 * against either reads it the same way: ob_spec.index for the raw bits,
 * ob_spec.tedinfo and the rest for what an object of that type points at.
 *
 * The union is the same four bytes in both data models and needs no
 * conversion in either, which is why it can be spelled this way at all.
 * Measured, not assumed: --data-model=small makes a pointer two bytes, so
 * a member lands on the low word, which is where the near address is;
 * --data-model=large makes it four, little-endian with the bank in byte
 * 2, so the whole long reads as a far pointer whose bank is the high
 * word's zero -- bank $00, which is where these structures live.  An
 * OBJECT is 24 bytes and ob_spec sits at offset 12 either way.
 *
 * THE BIT-FIELD MEMBER IS DECLARED BACKWARDS ON PURPOSE.  A box's four
 * bytes are, from the top: character, border thickness, then the colour
 * word as frame / text / pattern / interior.  The 68000's compilers
 * allocate a bit-field from the HIGH end, so gemlib writes that list in
 * reading order and gets that layout; this compiler allocates from the
 * LOW end, so the same list would come out mirrored -- a character read
 * out of the bottom byte.  Written in reverse it lands exactly where the
 * ST puts it, which is what a resource and a port both expect.  Read out
 * of the generated code, not assumed: `.obspec.interiorcol` compiles to
 * `and ##15` on the low word and `.obspec.character` to a load at byte 2
 * with an `xba`, so the two ends are where they should be.
 *
 * The fields are `long` for the same reason.  gemlib writes `unsigned`,
 * which is 32 bits where it comes from and SIXTEEN here, and a 16-bit
 * storage unit cannot hold the whole word -- written that way the struct
 * comes out eight bytes, which would push every field of an OBJECT after
 * ob_spec four bytes along.  With `long` fields it is the four bytes it
 * has to be. */
struct tedinfo;
struct iconblk;
struct bitblk;
struct userblk;
struct ciconblk;

typedef struct {                /* see the note above: reversed on purpose,
                                 * and named as gemlib names them */
    unsigned long interiorcol : 4;
    unsigned long fillpattern : 4;
    unsigned long textcol     : 4;
    unsigned long framecol    : 4;
    signed   long framesize   : 8;  /* negative draws the border outward */
    unsigned long character   : 8;
} OBSPEC_BITS;

typedef union {
    LONG index;                 /* the raw four bytes: a colour word, a
                                 * character, or an address */
    OBSPEC_BITS      obspec;    /* what a G_BOX and its family carry */
    char            *free_string;
    struct tedinfo  *tedinfo;
    struct iconblk  *iconblk;
    struct bitblk   *bitblk;
    struct userblk  *userblk;
    struct ciconblk *ciconblk;
} OBSPEC;

typedef struct {
    WORD   ob_next, ob_head, ob_tail;
    UWORD  ob_type, ob_flags, ob_state;
    OBSPEC ob_spec;
    WORD   ob_x, ob_y, ob_width, ob_height;
} OBJECT;

/* A TREE AS THE CALLS TAKE IT.  On the 65C816 it is a pointer to the first
 * OBJECT, near or far as the data model makes pointers, and a program
 * indexes it.  On the 6502 every pointer is 16 bits and a program sees
 * only its own 16 KB bank, while rsrc_load puts a resource in the far
 * heap, as the 65C816's large-data programs have it (docs/6502.md, step
 * 5b-3).  So there a tree is its 32-bit far address: rsrc_gaddr answers
 * one, every call taking a tree takes one, and the program reads and
 * writes what is in it with far_fetch and far_store, a copy at a time.
 * TREE_OF makes a tree of an OBJECT array in the program's own memory,
 * and OB_ADDR is object i of a tree. */
#ifdef __CALYPSI_TARGET_6502__
typedef uint32_t GEMTREE;
typedef uint32_t GEMADDR;               /* what rsrc_gaddr answers */
#define TREE_OF(p)    ((GEMTREE)(uint16_t)(p))
#define OB_ADDR(t, i) ((uint32_t)(t) + (uint32_t)(UWORD)(i) * 24u)
void far_fetch(void *dst, uint32_t src, UWORD len);       /* far to near */
void far_store(uint32_t dst, const void *src, UWORD len); /* near to far */
#else
typedef OBJECT *GEMTREE;
typedef void   *GEMADDR;
#define TREE_OF(p)    (p)
#endif

/* FAR DATA, IN ONE SOURCE FOR BOTH CPUs (docs/6502.md, step 5c-2).  A
 * large-data 65C816 program reaches its far memory -- Malloc'd blocks,
 * a resource's trees and strings -- through FAR pointers, and the 6502
 * has none.  A program that is to build for both says what it does
 * through these, which on the 65C816 are the same expressions it would
 * have written (the object code does not change), and on the 6502 call
 * src/app/farm6502.s, which maps the far bank itself -- a program of
 * several banks only (src/app/gemappm6502.scm): its helpers live in the
 * RAM under the ROM, outside the window they map.
 *
 *   FPTR(T)          a far T: T FAR * on the 65C816, a 32-bit address
 *   FP_OF(T, a)      the far T at a LONG address (Malloc's, rsrc_gaddr's)
 *   FP_ADDR(p)       ...and back
 *   FIDX(T, p, i)    the far T i after p
 *   FINC(T, p)       p++, by one T
 *   FDEC(T, p)       p--
 *   FMOVE(T, d, s)   *d = *s, far to far (a statement)
 *   FGET(T, p, f)    p->f, a scalar field
 *   FSET(T, p, f, v) p->f = v
 *   FFLD(T, p, f)    the far address of field f, for fa_get and fa_put
 *   FARR(T, p, f)    p->f of an ARRAY field, as it decays: its first element
 *   FDEREF(T, p)     *p, a scalar T
 *   FNEXT(T, p)      *p++
 *   FAT(T, p, i)     p[i], a scalar T
 *   FPUT(T, p, i, v) p[i] = v
 *   FPUTN(T, p, v)   *p++ = v
 *   FP_NEAR(T, p)    a near pointer where a far T is wanted
 *   TGET(t, i, f)    t[i].f, object i of a tree (GEMTREE)
 *   TSET(t, i, f, v) t[i].f = v
 *   FCOPY(T, d, p)   *d = *p: a whole T from far to near
 *   FGETS(T, d, p, f) *d = p->f: a struct field from far to near
 *   fa_get(d, a, n)  n bytes from far address a to near d
 *   fa_put(a, s, n)  n bytes from near s to far address a
 *   fa_rd8/16/32(a), fa_wr8/16/32(a, v)   one value at a far address */
/* A CALL'S FAR ARGUMENT, the same way: FA_PARAM(T) is a parameter that
 * takes a T anywhere, `T FAR *` on the 65C816 and a 32-bit address on
 * the 6502, where each call that has one is a macro (at the end of this
 * file) passing a near pointer as bank 0 and a far address as it is --
 * FAR_ARG, by the argument's type -- so a program passes either. */
#ifdef __CALYPSI_TARGET_6502__
#define FA_PARAM(T)      uint32_t
#define FAR_ARG(x)       _Generic((x), uint32_t: (uint32_t)(x), long: (uint32_t)(x), \
                                  default: (uint32_t)(uint16_t)(x))
#else
#define FA_PARAM(T)      T FAR *
#define FAR_ARG(x)       (x)
#endif

#ifdef __CALYPSI_TARGET_6502__
#define FPTR(T)          uint32_t
#define FP_OF(T, a)      ((uint32_t)(a))
#define FP_ADDR(p)       ((LONG)(p))
#define FIDX(T, p, i)    ((uint32_t)(p) + (uint32_t)(i) * (uint32_t)sizeof(T))
#define FFLD(T, p, f)    ((uint32_t)(p) + (uint32_t)offsetof(T, f))
#define FARR(T, p, f)    FFLD(T, p, f)
#define FINC(T, p)       ((p) += (uint32_t)sizeof(T))
#define FDEC(T, p)       ((p) -= (uint32_t)sizeof(T))
#define FMOVE(T, d, s)   do { T fm_; fa_get(&fm_, (s), (UWORD)sizeof(T));      \
                              fa_put((d), &fm_, (UWORD)sizeof(T)); } while (0)
#define FA_TY_(T, f)     __typeof__(((T *)0)->f)
/* By the field's type, not one 32-bit read cast down: cc6502 5.18's
 * (uint8_t) of a 32-bit value keeps bits 8-15 (tools/bsp6502/b6scan.py). */
#define FGET(T, p, f) _Generic((((T *)0)->f),                               \
    char: (char)fa_rd8(FFLD(T, p, f)),                                      \
    signed char: (signed char)fa_rd8(FFLD(T, p, f)),                        \
    unsigned char: fa_rd8(FFLD(T, p, f)),                                   \
    long: (long)fa_rd32(FFLD(T, p, f)),                                     \
    unsigned long: fa_rd32(FFLD(T, p, f)),                                  \
    default: (FA_TY_(T, f))fa_rd16(FFLD(T, p, f)))
#define FSET(T, p, f, v)                                                    \
    (sizeof(FA_TY_(T, f)) == 4 ? fa_wr32(FFLD(T, p, f), (uint32_t)(v))      \
     : sizeof(FA_TY_(T, f)) == 2 ? fa_wr16(FFLD(T, p, f), (uint16_t)(v))    \
     : fa_wr8(FFLD(T, p, f), (uint8_t)(v)))
#define FDEREF(T, p) _Generic((T)0,                                         \
    char: (char)fa_rd8(p),                                                  \
    signed char: (signed char)fa_rd8(p),                                    \
    unsigned char: fa_rd8(p),                                               \
    long: (long)fa_rd32(p),                                                 \
    unsigned long: fa_rd32(p),                                              \
    default: (T)fa_rd16(p))
#define FNEXT(T, p)       ((p) += (uint32_t)sizeof(T), FDEREF(T, (p) - (uint32_t)sizeof(T)))
#define FAT(T, p, i)      FDEREF(T, FIDX(T, p, i))
/* The value stored into a T first: cc6502 5.18 widens a computed byte
 * cast wrongly when it is passed on as it is (tools/bsp6502/b6scan.py). */
#define FPUT(T, p, i, v)                                                    \
    ({ T fp_ = (v);                                                         \
       sizeof(T) == 4 ? fa_wr32(FIDX(T, p, i), (uint32_t)fp_)               \
       : sizeof(T) == 2 ? fa_wr16(FIDX(T, p, i), (uint16_t)fp_)             \
       : fa_wr8(FIDX(T, p, i), (uint8_t)fp_); })
/* One statement expression, the address taken before the pointer moves:
 * as (FPUT(...), p += n), cc6502 5.18 computed p + n FIRST and wrote
 * there -- the comma's order lost with a statement expression on its left
 * -- which put every FNODE the desktop copied one byte along. */
#define FPUTN(T, p, v)                                                      \
    ({ T fn_v = (v); uint32_t fn_a = (uint32_t)(p);                         \
       (p) = fn_a + (uint32_t)sizeof(T);                                    \
       sizeof(T) == 4 ? fa_wr32(fn_a, (uint32_t)fn_v)                       \
       : sizeof(T) == 2 ? fa_wr16(fn_a, (uint16_t)fn_v)                     \
       : fa_wr8(fn_a, (uint8_t)fn_v); })
#define FP_NEAR(T, p)     ((uint32_t)(uint16_t)(p))
#define TGET(t, i, f)     FGET(OBJECT, FIDX(OBJECT, t, i), f)
#define TSET(t, i, f, v)  FSET(OBJECT, FIDX(OBJECT, t, i), f, v)
#define FCOPY(T, d, p)    fa_get((d), (p), (UWORD)sizeof(T))
#define FGETS(T, d, p, f) fa_get((d), FFLD(T, p, f), (UWORD)sizeof(FA_TY_(T, f)))
uint8_t  fa_rd8(uint32_t a);
uint16_t fa_rd16(uint32_t a);
uint32_t fa_rd32(uint32_t a);
void     fa_wr8(uint32_t a, uint8_t v);
void     fa_wr16(uint32_t a, uint16_t v);
void     fa_wr32(uint32_t a, uint32_t v);
void     fa_get(void *dst, uint32_t src, UWORD n);
void     fa_put(uint32_t dst, const void *src, UWORD n);
#else
#include <string.h>
#define FPTR(T)          T FAR *
#define FP_OF(T, a)      ((T FAR *)(a))
#define FP_ADDR(p)       ((LONG)(p))
#define FIDX(T, p, i)    ((p) + (i))
#define FFLD(T, p, f)    (&(p)->f)
#define FARR(T, p, f)    ((p)->f)
#define FINC(T, p)       ((p)++)
#define FDEC(T, p)       ((p)--)
#define FMOVE(T, d, s)   (*(d) = *(s))
#define FGET(T, p, f)    ((p)->f)
#define FSET(T, p, f, v) ((p)->f = (v))
#define FDEREF(T, p)     (*(p))
#define FNEXT(T, p)      (*(p)++)
#define FAT(T, p, i)     ((p)[i])
#define FPUT(T, p, i, v) ((p)[i] = (v))
#define FPUTN(T, p, v)   (*(p)++ = (v))
#define FP_NEAR(T, p)    (p)
#define TGET(t, i, f)    ((t)[i].f)
#define TSET(t, i, f, v) ((t)[i].f = (v))
#define FCOPY(T, d, p)   (*(d) = *(p))
#define FGETS(T, d, p, f) (*(d) = (p)->f)
#define fa_get(d, a, n)  ((void)memcpy((d), (const void FAR *)(a), (n)))
#define fa_put(a, s, n)  ((void)memcpy((void FAR *)(a), (s), (n)))
#define fa_rd8(a)        (*(const uint8_t FAR *)(a))
#define fa_rd16(a)       (*(const uint16_t FAR *)(a))
#define fa_rd32(a)       (*(const uint32_t FAR *)(a))
#define fa_wr8(a, v)     (*(uint8_t FAR *)(a) = (v))
#define fa_wr16(a, v)    (*(uint16_t FAR *)(a) = (v))
#define fa_wr32(a, v)    (*(uint32_t FAR *)(a) = (v))
#endif

#define G_BOX      20
#define G_TEXT     21
#define G_BOXTEXT  22
#define G_IMAGE    23
#define G_USERDEF  24   /* declared so a resource that has one loads and a
                         * port compiles; objc_draw draws nothing for it yet
                         * (src/aes/objc.c), so a USERBLK's routine is never
                         * called */
#define G_IBOX     25
#define G_BUTTON   26
#define G_BOXCHAR  27
#define G_STRING   28
#define G_FTEXT    29
#define G_FBOXTEXT 30
#define G_ICON     31
#define G_TITLE    32
#define G_CICON    33   /* a colour icon; drawn as the mono ICONBLK every
                         * CICONBLK begins with, for now */

/* The VDI's standard colour indices. Object types and colour indices
 * share the G_ prefix and nothing else; these are what vsf_color(),
 * vst_color() and vsl_color() take, and a portable backend written
 * against the ST's bindings uses the names rather than the numbers.
 * Values are gemlib's (mt_gem.h) and the VDI's own default palette
 * order: white is 0 and black is 1, which is the pair that surprises
 * anyone expecting the reverse. */
#define G_WHITE     0
#define G_BLACK     1
#define G_RED       2
#define G_GREEN     3
#define G_BLUE      4
#define G_CYAN      5
#define G_YELLOW    6
#define G_MAGENTA   7
#define G_LWHITE    8
#define G_LBLACK    9

/* objc_sysvar: what a program is told about 3D object rendering.  The
 * Compendium's names (6.121).  gem4xe draws 3D objects when its 3D look is
 * switched on (the control panel's GENERAL module, or G4_3DLOOK below)
 * and flat, as an AES before 3.40 did, when it is off -- the default --
 * and the answers say which (src/aes/objc.c, ob_sysvar). */
#define SV_INQUIRE  0
#define SV_SET      1
#define LK3DIND     1           /* indicator: does its text move, its colour change */
#define LK3DACT     2           /* activator: the same two */
#define INDBUTCOL   3           /* an indicator's default colour */
#define ACTBUTCOL   4           /* an activator's */
#define BACKGRCOL   5           /* a background object's */
#define AD3DVALUE   6           /* extra pixels each side for the 3D effect */
#define G4_3DLOOK   100         /* gem4xe's own: the 3D look, 1 on, 0 off --
                                 * set by the control panel, read by anyone */
#define G4_DESKICON 101         /* gem4xe's own: the desktop's colour icons,
                                 * kept across its restarts -- a Malloc
                                 * block's address, high word then low; 0
                                 * for none (src/desk/desktop.c) */

/* ob_flags: the 3D kinds (AES 3.40), drawn only with the 3D look on */
#define FL3DIND     0x0200      /* an indicator: a radio or toggle button */
#define FL3DACT     0x0400      /* an activator: an EXIT button */
#define FL3DBAK     0x0600      /* a background: a dialog's box */
#define FL3DMASK    0x0600
#define G_LRED     10
#define G_LGREEN   11
#define G_LBLUE    12
#define G_LCYAN    13
#define G_LYELLOW  14
#define G_LMAGENTA 15

#define NONE       0x0000
#define SELECTABLE 0x0001
#define DEFAULT    0x0002
#define EXIT       0x0004
#define EDITABLE   0x0008
#define RBUTTON    0x0010
#define LASTOB     0x0020
#define TOUCHEXIT  0x0040
#define HIDETREE   0x0080
#define NORMAL     0x0000
#define SELECTED   0x0001
#define CROSSED    0x0002
#define CHECKED    0x0004
#define DISABLED   0x0008
#define OUTLINED   0x0010
#define SHADOWED   0x0020
#define WHITEBAK   0x0040       /* an icon over a white ground: leave it */
#define NIL        (-1)
#define TRUE       1
#define FALSE      0
#define ROOT       0
#define MAX_DEPTH  8

/* gemlib's spellings for the same object flags and states. The ST's own
 * bindings carry both -- the bare names above are the AES's originals and
 * the prefixed ones are what mt_gem.h adds -- and portable code written
 * against a modern ST toolchain uses the prefixed set. Aliases, not new
 * values: OF_SELECTABLE IS SELECTABLE. */
#define OF_NONE       NONE
#define OF_SELECTABLE SELECTABLE
#define OF_DEFAULT    DEFAULT
#define OF_EXIT       EXIT
#define OF_EDITABLE   EDITABLE
#define OF_RBUTTON    RBUTTON
#define OF_LASTOB     LASTOB
#define OF_TOUCHEXIT  TOUCHEXIT
#define OF_HIDETREE   HIDETREE
#define OS_NORMAL     NORMAL
#define OS_SELECTED   SELECTED
#define OS_CROSSED    CROSSED
#define OS_CHECKED    CHECKED
#define OS_DISABLED   DISABLED
#define OS_OUTLINED   OUTLINED
#define OS_SHADOWED   SHADOWED
#define OS_WHITEBAK   WHITEBAK

/* VDI attribute constants -- what vsf_interior(), vsf_style() and
 * vst_effects() take. Values are the VDI's own (gemlib mt_gem.h); note
 * IP_SOLID is 7 and FIS_SOLID is 1, which are different things: the first
 * is a FILL PATTERN INDEX within a style, the second is the style. */
#define FIS_HOLLOW      0
#define FIS_SOLID       1
#define FIS_PATTERN     2
#define FIS_HATCH       3
#define FIS_USER        4

#define IP_HOLLOW       0
#define IP_SOLID        7

/* vswr_mode's modes, vsl_type's line types (1..7: the VDI's own
 * numbering, src/vdi/vdi.c vdi_vsl_type -- the Compendium's table on
 * its vsl_type page is off by one) and vsl_ends's end styles. */
#define MD_REPLACE      1
#define MD_TRANS        2
#define MD_XOR          3
#define MD_ERASE        4

#define SOLID           1
#define LDASHED         2
#define DOTTED          3
#define DASHDOT         4
#define DASH            5
#define DASHDOTDOT      6
#define USERLINE        7

#define SQUARE          0
#define ARROWED         1
#define ROUND           2

#define TXT_NORMAL      0x0000
#define TXT_THICKENED   0x0001
#define TXT_LIGHT       0x0002
#define TXT_SKEWED      0x0004
#define TXT_UNDERLINED  0x0008
#define TXT_OUTLINED    0x0010
#define TXT_SHADOWED    0x0020

/* The sixteen raster operations vro_cpyfm() and vrt_cpyfm() take. S_ONLY
 * is the plain copy and the one a blit almost always wants; D_INVERT and
 * NOT_D are two names for the same 10, which is gemlib's own doing. */
#define ALL_WHITE   0
#define S_AND_D     1
#define S_AND_NOTD  2
#define S_ONLY      3
#define NOTS_AND_D  4
#define D_ONLY      5
#define S_XOR_D     6
#define S_OR_D      7
#define NOT_SORD    8
#define NOT_SXORD   9
#define D_INVERT   10
#define NOT_D      10
#define S_OR_NOTD  11
#define NOT_S      12
#define NOTS_OR_D  13
#define NOT_SANDD  14
#define ALL_BLACK  15

/* BITBLK, what a G_IMAGE's ob_spec points at: 14 bytes, the ST's.  A
 * one-plane form drawn transparently in bi_color; bi_pdata is a LONG
 * holding a bank-$00 address, and bi_wb is a width in BYTES. */
typedef struct bitblk {
    LONG bi_pdata;
    WORD bi_wb;
    WORD bi_hl;
    WORD bi_x, bi_y;
    WORD bi_color;
} BITBLK;

/* ICONBLK, what a G_ICON's ob_spec points at: 34 bytes, the ST's.  The
 * three pointers are LONGs holding bank-$00 addresses; the mask and the
 * data are 1-bit rows of ib_wicon/16 words, the text a C string. */
typedef struct iconblk {
    LONG ib_pmask;
    LONG ib_pdata;
    LONG ib_ptext;
    WORD ib_char;               /* colour << 12 | the letter drawn on it */
    WORD ib_xchar, ib_ychar;
    WORD ib_xicon, ib_yicon, ib_wicon, ib_hicon;
    WORD ib_xtext, ib_ytext, ib_wtext, ib_htext;
} ICONBLK;

/* TEDINFO, what a G_TEXT/G_FTEXT/G_BOXTEXT ob_spec points at: 28 bytes,
 * the ST's.  The three pointers are LONGs holding bank-$00 addresses;
 * te_txtlen and te_tmplen are the strings' lengths with the NUL, which
 * the AES fills in at rsrc_load from the file's own text -- so a field
 * an application means to fill in later still carries a buffer of the
 * right length in the resource. */
typedef struct tedinfo {
    LONG te_ptext;              /* what the field holds: the raw places */
    LONG te_ptmplt;             /* "Name: ________.___" */
    LONG te_pvalid;             /* one class character per place */
    WORD te_font, te_fontid;
    WORD te_just;
    WORD te_color;
    WORD te_fontsize;
    WORD te_thickness;
    WORD te_txtlen, te_tmplen;
} TEDINFO;

/* evnt_multi: its flags, a mouse rectangle (five words, as the AES takes
 * them), and the messages the desktop answers. */
#define MU_KEYBD    0x0001
#define MU_BUTTON   0x0002
#define MU_M1       0x0004
#define MU_M2       0x0008
#define MU_MESAG    0x0010
#define MU_TIMER    0x0020

typedef struct {
    WORD m_out;                 /* report leaving the rectangle, not entering */
    WORD m_x, m_y, m_w, m_h;
} MOBLK;

/* The ST's own shapes of three more things a resource or a port names.
 * Declared for a program that parses a .RSC file itself or compiles
 * unchanged from the ST; none of them is what THIS AES hands out or
 * takes, and each line says what it does instead.  Pointers are LONGs,
 * as in ICONBLK and TEDINFO: addresses, not C pointers. */

/* A colour icon's forms, one CICON per depth (22 bytes, the ST's), and
 * the CICONBLK a G_CICON's ob_spec points at in an ST resource FILE.
 * rsrc_load here reads that layout and converts: a loaded G_CICON's
 * ob_spec points at the AES's own 50-byte near record (the mono ICONBLK
 * first, so it draws as a G_ICON), and the colour forms stay in far
 * memory, parsed and not yet drawn.  Read a loaded tree's ob_spec as an
 * ICONBLK, never as a CICONBLK. */
typedef struct {
    WORD num_planes;
    LONG col_data, col_mask;
    LONG sel_data, sel_mask;
    LONG next_res;
} CICON;

typedef struct ciconblk {
    ICONBLK monoblk;
    LONG    mainlist;           /* the CICON chain */
} CICONBLK;

/* menu_popup's argument (AES 36).
 *
 * mn_tree is a 32-bit ADDRESS and not a pointer, for the MFDB's reason:
 * the small data model makes a pointer sixteen bits, and the AES has to
 * read this struct out of a program built either way.  Fill it with a
 * cast --
 *
 *      MENU me;
 *      me.mn_tree = (LONG)(uint32_t)(OBJECT FAR *)tree;
 *
 * mn_menu is the BOX object, the popup's own parent, whose children are
 * the items; mn_item on the way in is the item to put under the pointer,
 * which is what xpos/ypos actually place, and -1 means the first.
 * mn_scroll is read and handed straight back: this AES does not scroll a
 * menu, and appl_getinfo(AES_MENU) says so. */
typedef struct {
    LONG mn_tree;
    WORD mn_menu, mn_item;
    WORD mn_scroll, mn_keystate;
} MENU;

/* A G_USERDEF's ob_spec points at a USERBLK, and the AES would call
 * ub_code with a PARMBLK; here it does not (G_USERDEF above). */
typedef struct {
    LONG pb_tree;
    WORD pb_obj, pb_prevstate, pb_currstate;
    WORD pb_x, pb_y, pb_w, pb_h;
    WORD pb_xc, pb_yc, pb_wc, pb_hc;
    LONG pb_parm;
} PARMBLK;

typedef struct userblk {
    LONG ub_code;               /* WORD (*)(PARMBLK *) on the ST */
    LONG ub_parm;
} USERBLK;

/* evnt_multi's kstate and evnt_button's: the shift keys as the ST reports
 * them (The Atari Compendium, evnt_keybd/graf_mkstate). */
#define K_RSHIFT    0x0001
#define K_LSHIFT    0x0002
#define K_CTRL      0x0004
#define K_ALT       0x0008
#define K_CAPSLOCK  0x0010

#define MN_SELECTED 10
#define WM_REDRAW   20
#define WM_TOPPED   21
#define WM_CLOSED   22
#define WM_FULLED   23
#define WM_ARROWED  24
#define WM_HSLID    25
#define WM_VSLID    26
#define WM_SIZED    27
#define WM_MOVED    28
#define WM_NEWTOP   29
#define WM_UNTOPPED 30  /* AES 4's, sent since phase 125: msg[3] lost the top */
#define WM_ONTOP    31  /* ...or came to it without its owner asking */
#define WM_BOTTOMED 33  /* AES 4: the user Shift-clicked msg[3]'s frame; the */
#define WM_BOTTOM   33  /* program answers wind_set(WF_BOTTOM) -- both names */
#define AC_OPEN     40
#define AC_CLOSE    41
/* MultiTOS's shutdown handshake (MESSAGE.H), sent since phase 123.  A
 * program that registers with shel_write(SWM_NEWMSG, NM_APTERM, ...) is
 * sent AP_TERM when a shutdown asks it to end -- msg[5] says why, AP_TERM
 * or AP_RESCHG -- and either ends or answers AP_TFAIL through
 * shel_write(SWM_AESMSG, ...) with its error code in msg[1].  The one
 * that asked for the shutdown is told how it went by SHUT_COMPLETED:
 * msg[3] 1 when everything asked has gone, 0 with msg[4] the process
 * that refused and msg[5] its code.  An accessory is sent AC_CLOSE. */
#define AP_TERM     50
#define AP_TFAIL    51
#define AP_TSUCCESS 52
#define AP_RESCHG   57
#define SHUT_COMPLETED  60
#define RESCH_COMPLETED 61
/* gem4xe's own: the switch key, CONTROL-TAB, pressed while the desktop
 * runs, or a program chosen from the Desk menu's list.  msg[3] is 1
 * (next), 2 (SHIFT, the one before) or 0 (the program whose eight
 * characters are msg[4..7]): the desktop answers shel_write(SWM_G4SWITCH,
 * msg[3], 0, name, "") and ends if that says 1.  Nothing else is sent it.  AP_, as AP_TERM, the other message
 * that asks a program to end; G4_ names are objc_sysvar's. */
#define AP_G4SWITCH     0x4734

/* wind_create kinds, wind_get / wind_set fields, wind_update codes */
#define NAME    0x0001
#define CLOSER  0x0002
#define FULLER  0x0004
#define MOVER   0x0008
#define INFO    0x0010
#define SIZER   0x0020
#define UPARROW 0x0040
#define DNARROW 0x0080
#define VSLIDE  0x0100
#define LFARROW 0x0200
#define RTARROW 0x0400
#define HSLIDE  0x0800
#define WF_KIND     1
#define WF_NAME     2
#define WF_INFO     3
#define WF_WORKXYWH 4
#define WF_CURRXYWH 5
#define WF_PREVXYWH 6
#define WF_FULLXYWH 7
#define WF_HSLIDE   8
#define WF_VSLIDE   9
#define WF_TOP      10
#define WF_FIRSTXYWH 11
#define WF_NEXTXYWH 12
#define WF_NEWDESK  14
#define WF_HSLSIZ   15
#define WF_VSLSIZ   16
/* WF_SCREEN answers the AES's menu/alert save buffer and its length.
 * gem4xe's is in VRAM (vdi_save_form), which is not in the address
 * space, so there is nothing to lend and all four words are 0 -- the
 * Compendium warns an application off borrowing it in any case, and
 * TOS 1.02 returns 0 for the length by mistake. */
#define WF_SCREEN   17
/* WF_OWNER and WF_BOTTOM are AES 4's and gated there on appl_getinfo,
 * which gem4xe does not serve; wind_get answers them anyway, because a
 * port that asks unguarded is better served with the truth than with a
 * refusal.  WF_OWNER: the owner's ap_id, the open status, and the
 * handles directly above and below it -- 0 (the desk) for neither.
 * wind_set(WF_BOTTOM) sends a window to the bottom, and the window now
 * on top becomes the top one (since gem4xe 0.12; appl_getinfo(AES_WINDOW)
 * bit 6 says so). */
#define WF_OWNER    20
#define WF_BOTTOM   25
/* WM_ARROWED's word 4 */
#define WA_UPPAGE   0
#define WA_DNPAGE   1
#define WA_UPLINE   2
#define WA_DNLINE   3
#define WA_LFPAGE   4
#define WA_RTPAGE   5
#define WA_LFLINE   6
#define WA_RTLINE   7
/* objc_edit's kind */
#define ED_START    0
#define ED_INIT     1
#define ED_CHAR     2
#define ED_END      3
#define WC_BORDER   0
#define WC_WORK     1
#define END_UPDATE  0
#define BEG_UPDATE  1
#define END_MCTRL   2
#define BEG_MCTRL   3

/* form_dial's types; graf_mouse's shapes and modes; rsrc_gaddr's types */
#define FMD_START   0
#define FMD_GROW    1
#define FMD_SHRINK  2
#define FMD_FINISH  3
#define ARROW       0
#define TEXT_CRSR   1
#define HOURGLASS   2
#define BUSYBEE     2
#define POINT_HAND  3
#define FLAT_HAND   4
#define THIN_CROSS  5
#define THICK_CROSS 6
#define OUTLN_CROSS 7
#define USER_DEF    255
#define M_OFF       256
#define M_ON        257
#define M_SAVE      258
#define M_RESTORE   259
#define M_PREVIOUS  260
#define R_TREE      0
#define R_OBJECT    1
#define R_ICONBLK   3
#define R_STRING    5
#define R_FRSTR     15

/* -- The bindings an application uses; src/app/gemlib.c.  The arrays are
 * the application's own and are left in place after each call so that a
 * caller can look at what came back. */
extern WORD contrl[12], intin[128], ptsin[16], intout[45], ptsout[12];
extern WORD control[5], global[15], int_in[16], int_out[7];
extern LONG addr_in[3], addr_out[1];

void v_opnvwk(WORD *work_in, WORD *handle, WORD *work_out);
void v_clsvwk(WORD handle);
void vr_recfl(WORD handle, WORD *pxy);
void v_pline(WORD handle, WORD count, WORD *pxy);
void v_gtext(WORD handle, WORD x, WORD y, const char *s);
WORD vsf_color(WORD handle, WORD color);
WORD vsf_interior(WORD handle, WORD style);
WORD vsl_color(WORD handle, WORD color);
WORD vst_color(WORD handle, WORD color);

/* An MFDB, the raster calls' form descriptor, laid out as the VDI has
 * had it since 1984 -- with one change forced by the compiler:
 * fd_addr is a 32-bit word, not a pointer, because the small data
 * model makes `void *` 16 bits and would shift every field after it
 * (src/vdi/vdi.h has the account).  A form lives in bank $00 here, so
 * only the low half is ever used; 0 means the screen. */
typedef struct {
    uint32_t fd_addr;
    WORD fd_w, fd_h;
    WORD fd_wdwidth;            /* (fd_w + 15) / 16 -- WORDS, per the spec */
    WORD fd_stand;              /* 0 device-specific, 1 VDI standard */
    WORD fd_nplanes;
    WORD fd_r1, fd_r2, fd_r3;
} MFDB;

/* The rest of the VDI, in the names and the argument order it has had
 * since 1984.  Absent by choice: cell array (10, 27), the valuator
 * (29) and 34, which the driver answers with v_nop -- a binding that
 * silently does nothing is worse than a name that is not there. */
void v_opnwk(WORD *work_in, WORD *handle, WORD *work_out);
void v_clswk(WORD handle);
void v_clrwk(WORD handle);
void v_updwk(WORD handle);      /* a screen has nothing to write out */
void v_enter_cur(WORD handle);
void v_exit_cur(WORD handle);
void v_pmarker(WORD handle, WORD count, const WORD *pxy);
void v_fillarea(WORD handle, WORD count, const WORD *pxy);
void v_bar(WORD handle, const WORD *pxy);
void v_arc(WORD handle, WORD x, WORD y, WORD radius, WORD begang, WORD endang);
void v_pieslice(WORD handle, WORD x, WORD y, WORD radius, WORD begang,
                WORD endang);
void v_circle(WORD handle, WORD x, WORD y, WORD radius);
void v_ellipse(WORD handle, WORD x, WORD y, WORD xrad, WORD yrad);
void v_ellarc(WORD handle, WORD x, WORD y, WORD xrad, WORD yrad,
              WORD begang, WORD endang);
void v_ellpie(WORD handle, WORD x, WORD y, WORD xrad, WORD yrad,
              WORD begang, WORD endang);
void v_rbox(WORD handle, const WORD *pxy);
void v_rfbox(WORD handle, const WORD *pxy);
void v_justified(WORD handle, WORD x, WORD y, const char *s, WORD length,
                 WORD word_space, WORD char_space);
void vst_height(WORD handle, WORD height, WORD *char_width, WORD *char_height,
                WORD *cell_width, WORD *cell_height);
WORD vst_rotation(WORD handle, WORD angle);
void vs_color(WORD handle, WORD index, const WORD *rgb);
WORD vsl_type(WORD handle, WORD style);
WORD vsl_width(WORD handle, WORD width);
WORD vsm_type(WORD handle, WORD symbol);
WORD vsm_height(WORD handle, WORD height);
WORD vsm_color(WORD handle, WORD color);
WORD vst_font(WORD handle, WORD font);
WORD vsf_style(WORD handle, WORD style);
void vq_color(WORD handle, WORD index, WORD flag, WORD *rgb);
WORD v_locator(WORD handle, WORD x, WORD y, WORD *xout, WORD *yout,
               WORD *term);
WORD vsm_choice(WORD handle, WORD *choice);
/* The string device answers ONE key per call, as a GEM key code -- scan
 * code over ASCII, the value evnt_keybd hands out -- or 0 if none is
 * waiting.  That is this driver's convention, not the ST's vsm_string
 * (src/vdi/vdi.c), which is why it does not wear that name. */
WORD v_string(WORD handle, WORD *key);
WORD vswr_mode(WORD handle, WORD mode);
WORD vsin_mode(WORD handle, WORD dev, WORD mode);
void vql_attributes(WORD handle, WORD *attr);   /* type, colour, mode, width */
void vqm_attributes(WORD handle, WORD *attr);   /* type, colour, mode, height */
void vqf_attributes(WORD handle, WORD *attr);   /* style, colour, index,
                                                 * mode, perimeter */
void vqt_attributes(WORD handle, WORD *attr);   /* six words and four points */
void vst_alignment(WORD handle, WORD hin, WORD vin, WORD *hout, WORD *vout);
void vq_extnd(WORD handle, WORD owflag, WORD *work_out);
void v_contourfill(WORD handle, WORD x, WORD y, WORD index);
WORD vsf_perimeter(WORD handle, WORD vis);
void v_get_pixel(WORD handle, WORD x, WORD y, WORD *pel, WORD *index);
WORD vst_effects(WORD handle, WORD effects);
WORD vst_point(WORD handle, WORD point, WORD *char_width, WORD *char_height,
               WORD *cell_width, WORD *cell_height);
void vsl_ends(WORD handle, WORD beg_style, WORD end_style);
void vro_cpyfm(WORD handle, WORD mode, const WORD *pxy, const MFDB *src,
               const MFDB *dst);
void vr_trnfm(WORD handle, const MFDB *src, const MFDB *dst);
void vsc_form(WORD handle, const WORD *form);   /* the 37 words of a cursor */
void vsf_udpat(WORD handle, const WORD *pattern, WORD planes);
void vsl_udsty(WORD handle, WORD pattern);
void vqin_mode(WORD handle, WORD dev, WORD *mode);
void vqt_extent(WORD handle, const char *s, WORD *extent);  /* four points */
WORD vqt_width(WORD handle, WORD ch, WORD *cell_width, WORD *left_delta,
               WORD *right_delta);
/* A handler is 24 bits under the large code model, so a vector is a
 * LONG here rather than a native function pointer. */
WORD vex_timv(WORD handle, LONG newv, LONG *oldv);   /* answers the tick, in ms */
void vex_butv(WORD handle, LONG newv, LONG *oldv);
void vex_motv(WORD handle, LONG newv, LONG *oldv);
void vex_curv(WORD handle, LONG newv, LONG *oldv);
WORD vst_load_fonts(WORD handle, WORD select);

/* Is GDOS installed? On the ST this is not a VDI opcode at all -- it is a
 * magic `move.l #-2,d0; trap #2` (Compendium 7.92, "OPCODE N/A"), and the
 * answer distinguishes FontGDOS from SpeedoGDOS from none. gem4xe has no
 * GDOS: the VDI's device independence lives in v_opnwk's device id here,
 * not in a loadable driver layer. So this answers 0, which is what the
 * older bindings return for "none" and what a caller guarding a
 * vst_load_fonts() with it needs to hear. */
WORD vq_gdos(void);

/* The current font's vertical distances -- dist[3] is the ascent and
 * dist[1] the descent, which is what a layout engine needs to turn a face
 * into a line height. FOUR distances are written, not five: see gemlib.c. */
void vqt_fontinfo(WORD handle, WORD *first, WORD *last, WORD *dist,
                  WORD *width, WORD *effects);
void vst_unload_fonts(WORD handle, WORD select);
void vrt_cpyfm(WORD handle, WORD mode, const WORD *pxy, const MFDB *src,
               const MFDB *dst, const WORD *color);
void v_show_c(WORD handle, WORD reset);
void v_hide_c(WORD handle);
void vq_mouse(WORD handle, WORD *pstatus, WORD *x, WORD *y);
void vq_key_s(WORD handle, WORD *state);
void vs_clip(WORD handle, WORD clip_flag, const WORD *pxy);
WORD vqt_name(WORD handle, WORD element, char *name);   /* name[33] */

WORD appl_init(void);
WORD appl_exit(void);
/* appl_yield -- give the other processes a turn.  This AES schedules
 * cooperatively, so a program that works for a long time between evnt_
 * calls stops every accessory dead; calling this in the loop is how it
 * does not.  It answers at once when there is nobody else to run. */
WORD appl_yield(void);

WORD evnt_keybd(void);          /* scan code << 8 | ASCII, as on the ST */
WORD evnt_button(WORD clicks, UWORD mask, UWORD state,
                 WORD *mx, WORD *my, WORD *mb, WORD *ks);
WORD evnt_mesag(WORD *msg);     /* eight words */
WORD evnt_timer(UWORD lo, UWORD hi);
/* evnt_multi in the ST's shape -- the twenty-three arguments every port
 * arrives with (The Atari Compendium, 6.10), the two mouse rectangles as
 * five words each: flags, x, y, w, h.  msg is eight words, filled when
 * MU_MESAG comes back; the timer is lo then hi.  A program written here
 * may prefer evnt_multi_moblk below, the same call with the rectangles
 * as MOBLKs and 0 for one not asked for; the AES sees no difference. */
WORD evnt_multi(WORD flags, WORD bclk, WORD bmsk, WORD bst,
                WORD m1flags, WORD m1x, WORD m1y, WORD m1w, WORD m1h,
                WORD m2flags, WORD m2x, WORD m2y, WORD m2w, WORD m2h,
                WORD *msg, WORD tlo, WORD thi,
                WORD *mx, WORD *my, WORD *mb, WORD *ks, WORD *kr, WORD *br);
WORD evnt_multi_moblk(UWORD flags, WORD bclk, UWORD bmsk, UWORD bst,
                      const MOBLK *m1, const MOBLK *m2, WORD *msg,
                      UWORD tlo, UWORD thi,
                      WORD *mx, WORD *my, WORD *mb, WORD *ks, WORD *kr, WORD *br);

WORD menu_bar(GEMTREE tree, WORD showit);
#define MENU_INQUIRE  (-1)      /* menu_bar(0, -1): whose bar it is, or -1 */
WORD menu_icheck(GEMTREE tree, WORD item, WORD check);
WORD menu_ienable(GEMTREE tree, WORD item, WORD enable);
WORD menu_tnormal(GEMTREE tree, WORD title, WORD normal);

/* Tree surgery at run time: objc_add links child as parent's last child,
 * objc_delete unlinks an object from its parent's chain and leaves the
 * object itself alone.  Neither touches the screen -- redraw what you
 * changed.  objc_delete answers 0 for the root, or for an object that is
 * not in its parent's chain. */
WORD objc_add(GEMTREE tree, WORD parent, WORD child);
WORD objc_delete(GEMTREE tree, WORD obj);
WORD objc_draw(GEMTREE tree, WORD start, WORD depth, WORD x, WORD y, WORD w, WORD h);
WORD objc_find(GEMTREE tree, WORD start, WORD depth, WORD mx, WORD my);
WORD objc_offset(GEMTREE tree, WORD obj, WORD *x, WORD *y);
WORD objc_change(GEMTREE tree, WORD obj, WORD resvd, WORD x, WORD y, WORD w, WORD h,
                 WORD state, WORD redraw);
WORD objc_sysvar(WORD mode, WORD which, WORD in1, WORD in2,
                 WORD *out1, WORD *out2);
/* newpos: 0 puts the object first among its siblings (the bottom of the
 * stack), NIL last (the top), n after the nth. */
WORD objc_order(GEMTREE tree, WORD obj, WORD newpos);

WORD form_do(GEMTREE tree, WORD start);
WORD form_dial(WORD type, WORD x1, WORD y1, WORD w1, WORD h1,
               WORD x2, WORD y2, WORD w2, WORD h2);
#ifdef __CALYPSI_TARGET_6502__
WORD form_alert(WORD defbut, uint32_t s);     /* near or far: FAR_ARG, below */
#else
WORD form_alert(WORD defbut, const char *s);  /* s: near, or far up to 511 bytes */
#endif
WORD form_error(WORD n);
WORD form_center(GEMTREE tree, WORD *x, WORD *y, WORD *w, WORD *h);

WORD graf_handle(WORD *wchar, WORD *hchar, WORD *wbox, WORD *hbox);
WORD graf_mouse(WORD mode, const WORD *form);  /* form only for USER_DEF */
WORD graf_growbox(WORD x1, WORD y1, WORD w1, WORD h1, WORD x2, WORD y2, WORD w2, WORD h2);
WORD graf_shrinkbox(WORD x1, WORD y1, WORD w1, WORD h1, WORD x2, WORD y2, WORD w2, WORD h2);
/* graf_mkstate's key state, the ST's bits (biosdefs.h).  This machine
 * can only be asked about SHIFT while no key is down: POKEY reports the
 * shift key on a line of its own and control only in the code of a key
 * that is being held (src/vdi/vdi.c, vq_key_s). */
#define MODE_RSHIFT 0x01
#define MODE_LSHIFT 0x02
#define MODE_CTRL   0x04
#define MODE_ALT    0x08

WORD graf_mkstate(WORD *mx, WORD *my, WORD *mb, WORD *ks);
WORD graf_dragbox(WORD w, WORD h, WORD sx, WORD sy,
                  WORD bx, WORD by, WORD bw, WORD bh, WORD *px, WORD *py);

WORD wind_create(WORD kind, WORD x, WORD y, WORD w, WORD h);
WORD wind_open(WORD handle, WORD x, WORD y, WORD w, WORD h);
WORD wind_get(WORD handle, WORD field, WORD *o1, WORD *o2, WORD *o3, WORD *o4);
WORD wind_set(WORD handle, WORD field, WORD w1, WORD w2, WORD w3, WORD w4);
WORD wind_close(WORD handle);
WORD wind_delete(WORD handle);
WORD wind_find(WORD x, WORD y);
WORD wind_update(WORD code);
WORD wind_calc(WORD type, WORD kind, WORD x, WORD y, WORD w, WORD h,
               WORD *ox, WORD *oy, WORD *ow, WORD *oh);
/* wind_set's WF_NEWDESK takes the tree as the ST does: its address in
 * two words, high first, then the object to draw from.  BOTH WORDS MEAN
 * SOMETHING HERE.  They did not until 2026-09-19: the high one was
 * written 0 because a tree was always in bank $00, and a --data-model=
 * large program whose globals are in far bss -- the desktop, since its
 * resource went far -- would have had its background tree truncated to a
 * near address with no error (the trap docs/far-trees.md records).  A
 * small-data program still passes 0 in the high word, so nothing about
 * it changes. */
#ifdef __CALYPSI_TARGET_6502__
#define wind_newdesk(tree, root)        /* a GEMTREE: already 32 bits */ \
    wind_set(0, WF_NEWDESK, (WORD)((uint32_t)(tree) >> 16),             \
             (WORD)(uint16_t)(uint32_t)(tree), (root), 0)
#else
#define wind_newdesk(tree, root)                                        \
    wind_set(0, WF_NEWDESK,                                             \
             (WORD)((uint32_t)(const OBJECT FAR *)(tree) >> 16),        \
             (WORD)(uint16_t)(uint32_t)(const OBJECT FAR *)(tree),      \
             (root), 0)
#endif

/* rsrc_load PREFERS far memory for a program compiled --data-model=large,
 * whose binding says it can hold a 24-bit address -- whatever the size of
 * the file.  Bank $00 is the scarce thing on this machine and far memory
 * is the plentiful one, so far is the default and the application pool is
 * the exception (docs/phase47.md, src/aes/rsrc.c).
 *
 * Two callers still take the pool: a --data-model=small program, which
 * could not follow a far address, and any resource with colour icons
 * (NEW_FORMAT_RSC), whose CICONBLK chains this loader fixes up as 16-bit
 * quantities.
 *
 * rsrc_gaddr answers a bank-$00 address to a small-data program, which is
 * all such a program can hold, and a 24-bit one to a large-data program. */
WORD rsrc_load(const char *name);
WORD rsrc_free(void);
WORD rsrc_gaddr(WORD type, WORD index, GEMADDR *addr);

/* shel_write's doex: what the shell does once this program returns.  The
 * tail is the ST's: a length byte, then the characters. */
#define SHW_NOEXEC   0          /* back to the desktop */
#define SHW_EXEC     1          /* run cmd, then the desktop again */
#define SHW_SHUTDOWN 4          /* AES 4's shutdown: below */
/* ...and AES 4's names for the modes gem4xe serves (phase 123).  A mode
 * this AES does not serve -- 2, 3, 5 and 6 -- answers 0. */
#define SWM_LAUNCH    0
#define SWM_LAUNCHNOW 1
#define SWM_SHUTDOWN  4         /* isgr: SD_*.  Every OTHER application
                                 * must have registered NM_APTERM, or the
                                 * shutdown is refused and 0 answered */
#define SWM_BROADCAST 7         /* cmd: eight words, to every other process */
#define SWM_ENVIRON   8         /* isgr: ENVIRON_SIZE or ENVIRON_COPY */
#define SWM_NEWMSG    9         /* isgr: the NM_* this program understands */
#define SWM_AESMSG    10        /* cmd: eight words for the AES: AP_TFAIL */
/* gem4xe's own: put the caller aside.  The desktop comes back; started
 * again from it, the program is RESUMED where it was -- this call returns
 * 1 then, its windows back, WM_REDRAW queued for what shows and WM_ONTOP
 * for the top one.  0, at once, when it cannot be: the desktop, or no
 * memory to keep it in.  Nothing else of it changes while it is aside --
 * its files stay open, its memory is kept.  Six programs may be loaded
 * at once besides the desktop. */
#define SWM_G4SUSPEND 71
/* gem4xe's own: the same, but what runs in the caller's place is the
 * next program loaded (isgr 1), the one before (isgr 2) -- in the order
 * they were started, with the desktop after the last -- or the one cmd
 * names (isgr 0: the eight characters appl_find takes).  CONTROL-TAB and
 * SHIFT-CONTROL-TAB do the first two, and the Desk menu's list of
 * programs the third; the AES takes both before any program sees them.
 * From the desktop, which is never put aside, it is the desktop's way
 * out: 1 means it should end now, and the shell resumes that program.  0
 * when there is nothing to switch to. */
#define SWM_G4SWITCH  72
#define SD_ABORT      0         /* ...the one that started it, only */
#define SD_PARTIAL    1         /* applications AP_TERM, accessories AC_CLOSE */
#define SD_COMPLETE   2         /* ...and accessories AP_TERM as well */
#define NM_APTERM     0x0001
#define ENVIRON_SIZE   0
#define ENVIRON_CHANGE 1        /* not served: answers 0 */
#define ENVIRON_COPY   2
WORD shel_write(WORD doex, WORD isgr, WORD iscr, const char *cmd, const char *tail);
/* The shell buffer: 4192 bytes the AES keeps between programs (the ST's
 * SIZE_SHELBUF), where the desktop leaves its DESKTOP.INF text.  The
 * application's copy may be far -- only bytes cross. */
#define SIZE_SHELBUF 4192
WORD shel_get(FA_PARAM(void) buffer, WORD len);
WORD shel_put(FA_PARAM(const void) data, WORD len);

/* The rest of the AES. */
/* The message pipe, for messages evnt_mesag cannot carry: `length` is in
 * BYTES and must be a whole number of 16-byte messages -- one is the
 * usual, four the most appl_write will take.  appl_read waits, and reads
 * only your own pipe; both buffers may be far. */
/* The AES's own input, recorded and played back.  A record is six bytes
 * and the array is yours; appl_trecord fills it and says how many went
 * in, and it DOES NOT RETURN until it is full -- that is the ST's
 * contract, and it ends even on a quiet machine because the passage of
 * time is recorded too, one entry per 100 ms.  appl_tplay's `scale` is
 * a percentage: 100 as recorded, 200 twice as fast.
 *
 * What gem4xe records is what the AES SEES: the pointer moving, the
 * buttons, and a key at the moment a wait takes it rather than at the
 * moment it was pressed.  The pointer is left where a playback put it;
 * the next real movement takes it back, because the mouse never knew. */
#define APPEVNT_TIMER    0      /* ap_value: elapsed milliseconds */
#define APPEVNT_BUTTON   1      /* low word state, high word clicks */
#define APPEVNT_MOUSE    2      /* low word x, high word y */
#define APPEVNT_KEYBOARD 3      /* bits 0-7 ASCII, 8-15 scan, 16-31 shift */
typedef struct {
    WORD ap_event;
    LONG ap_value;
} EVNTREC;
WORD appl_trecord(EVNTREC *mem, WORD num);
WORD appl_tplay(const EVNTREC *mem, WORD num, WORD scale);

WORD appl_read(WORD id, WORD length, WORD *msg);
WORD appl_write(WORD id, WORD length, const WORD *msg);
WORD evnt_mouse(WORD flags, WORD x, WORD y, WORD w, WORD h,
                WORD *mx, WORD *my, WORD *button, WORD *kstate);
WORD evnt_dclick(WORD rate, WORD setit);
WORD menu_text(GEMTREE tree, WORD item, const char *text);
WORD menu_register(WORD pid, const char *str);
/* AES 4 (phase 124): an APPLICATION's title is the name a switcher lists
 * it by, and takes no Desk menu slot; REG_NEWNAME as the pid renames the
 * caller's process for appl_find and appl_search -- eight characters,
 * blank-padded, as appl_find's argument is. */
#define REG_NEWNAME   (-1)

/* menu_popup puts the MENU box (above) up at (xpos, ypos), tracks it
 * until a click, and takes it down.  TRUE with mdata->mn_item set when an
 * item was chosen; FALSE when none was, and then ONLY mdata->mn_keystate
 * is written -- the four words before it are left as you had them, which
 * is what both an ST ROM and EmuTOS do.
 *
 * NO SUBMENUS, and no popup from a popup: the AES's screen save is one
 * buffer, so one of these can be open at a time.  appl_getinfo(AES_MENU)
 * answers 0 for sub-menus and 1 for popups, which is the way to ask. */
WORD menu_popup(const MENU *me, WORD xpos, WORD ypos, MENU *mdata);

/* SUB-MENUS: a menu item that carries a menu of its own, which opens
 * beside it while the pointer rests on it.
 *
 *   menu_attach(ME_ATTACH, tree, item, &md)   attaches md's box to item
 *   menu_attach(ME_INQUIRE, tree, item, &md)  fills md with what is there
 *   menu_attach(ME_REMOVE, tree, item, 0)     takes it off again
 *
 * THE ITEM MUST BE A G_STRING AND AT LEAST TWO CHARACTERS LONG, and its
 * text must be writable, because attaching writes a right-arrow
 * character two bytes from the end of it -- the ROM's mark, so a tree
 * marked here reads the same to anything that inspects it.  The ROM
 * never checks either; this refuses rather than write outside a short
 * string.  Removing puts a SPACE there, not what was there before.
 *
 * One level only: a submenu's own items cannot carry sub-menus, and
 * neither can a popup's.  Ask appl_getinfo(AES_MENU) rather than
 * assuming -- its first word is sub-menus, its second popups, its third
 * scrolling (which is not here), its fourth whether MN_SELECTED's words
 * 5 to 7 carry the tree the item came from, which they do.
 *
 * menu_istart reads or sets which item of the submenu lines up with the
 * parent item; it answers the item, or 0 for an error. */
/* The five numbers the AES runs sub-menus by, in MILLISECONDS except
 * the height, which is in items.  ONE IS LIVE here: mn_display, how long
 * the pointer must rest on an item before its submenu opens.  The other
 * four are kept and handed back -- there is no drag tracking and nothing
 * scrolls (appl_getinfo(AES_MENU) says so) -- and a SET applies a field
 * only when it is not negative, so -1 means "leave this one". */
typedef struct {
    LONG mn_display;            /* before a submenu opens          (200) */
    LONG mn_drag;               /* the diagonal grace period     (10000) */
    LONG mn_delay;              /* before a scroll arrow repeats   (250) */
    LONG mn_speed;              /* between its repeats               (0) */
    WORD mn_height;             /* items before a menu scrolls      (16) */
} MN_SET;
WORD menu_settings(WORD flag, MN_SET *set);
/* The ROM writes bare 0 and 1 (MN_SUBMN.C) and the Compendium does
 * not document the call at all, so the names are this port's --
 * MN_SET itself is taken, by the struct. */
#define MNS_GET     0
#define MNS_SET     1

WORD menu_attach(WORD flag, GEMTREE tree, WORD item, MENU *mdata);
WORD menu_istart(WORD flag, GEMTREE tree, WORD imenu, WORD item);
#define ME_INQUIRE  0
#define ME_ATTACH   1
#define ME_REMOVE   2
#define MIS_INQUIRE 0
#define MIS_SET     1
WORD appl_find(const char *fname);      /* EIGHT chars, blank-padded */
/* AES 4's forms of appl_find's argument (phase 124): NULL answers the
 * caller's own id; 0xFFFF0000 | MiNT id and 0xFFFE0000 | AES id convert
 * -- the same number here, there being no MiNT.  An address in bank $00
 * is NOT "the caller" as on an ST: on this machine every near string has
 * a zero upper word, so only a NULL pointer means that. */
#define APP_FIRST       0       /* appl_search's mode */
#define APP_NEXT        1
#define APP_SYSTEM      0x01    /* ...and its type, a mask */
#define APP_APPLICATION 0x02
#define APP_ACCESSORY   0x04
#define APP_SHELL       0x08    /* the desktop is APPLICATION | SHELL */
WORD appl_search(WORD mode, char *fname, WORD *type, WORD *ap_id);

/* appl_getinfo (AES 130) -- what this AES has, asked one subject at a
 * time.  The modes are the Compendium's and gemlib's; the higher ones
 * gemlib carries (64, 65, 96-99, and WINX's 22360) belong to MagiC and
 * N.AES and are refused here, as any mode this AES does not know is.
 *
 * IT ANSWERS NON-ZERO FOR A MODE IT KNOWS and zero for one it does not.
 * The Compendium says the opposite in prose -- "returns 1 if an error
 * occurred or 0 otherwise", p.368 -- and it is wrong: the ROM sets
 * ret = TRUE and only the default case clears it (MULTITOS GEMAPLIB.C),
 * gemlib documents "0 if an error occurred or non-zero otherwise", and
 * every caller in cflib tests it as a truth value.
 *
 * VERSION.  The Compendium makes this AES 4.00 and gem4xe reports 1.40,
 * so a program that checks the version first will never call it -- which
 * is correct, because gem4xe is not an AES 4.  It is served for the
 * programs that ask anyway, and because answering "no" one subject at a
 * time is better than an unknown opcode's -1.  (The third-party way to
 * advertise it below 4.00 is a process named "?AGI" for appl_find, which
 * cflib's own xgetinfo.c tests for; gem4xe registers no such process,
 * and nothing local documents what it should answer.) */
#define AES_LARGEFONT   0
#define AES_SMALLFONT   1
#define AES_SYSTEM      2
#define AES_LANGUAGE    3
#define AES_PROCESS     4
#define AES_PCGEM       5
#define AES_INQUIRE     6
#define AES_WDIALOG     7       /* "reserved" in the Compendium; Mag!X's */
#define AES_MOUSE       8
#define AES_MENU        9
#define AES_SHELL       10
#define AES_WINDOW      11
#define AES_MESSAGE     12
#define AES_OBJECT      13
#define AES_FORM        14
/* gem4xe's own subject, which no Atari AES has: the control panel's
 * extensions.  A program that asks an AES which does not know it gets 0
 * back, which is the right answer and what appl_getinfo is for.
 *   out1  modules loaded
 *   out2  the table's address, HIGH word   out3  ...and low
 *   out4  one entry's size, to stride it
 * src/app/cpx.h's cpx_count and cpx_slot wrap this; there is no reason
 * to assemble the address by hand. */
#define AES_CPX         0x4734  /* "G4": gem4xe's own.  It was 64 until
                                 * phase 124, which is gemlib's AES_EXTENDED
                                 * and answered a program asking about that
                                 * with this table */
/* AES_LARGEFONT / AES_SMALLFONT's ap_gout3 */
#define SYSTEM_FONT     0
#define OUTLINE_FONT    1
/* AES_LANGUAGE's ap_gout1 */
#define AESLANG_ENGLISH 0
#define AESLANG_GERMAN  1
#define AESLANG_FRENCH  2
#define AESLANG_SPANISH 4
#define AESLANG_ITALIAN 5
#define AESLANG_SWEDISH 6
WORD appl_getinfo(WORD ap_gtype, WORD *ap_gout1, WORD *ap_gout2,
                  WORD *ap_gout3, WORD *ap_gout4);
/* gemlib's convenience, which cflib expects to exist: feature-test, then
 * ask.  On gem4xe the test is settled at compile time -- the AES either
 * serves appl_getinfo or it does not, and this kit is the one that does
 * -- so it forwards, and a port needs no shim of its own. */
WORD appl_xgetinfo(WORD ap_gtype, WORD *ap_gout1, WORD *ap_gout2,
                   WORD *ap_gout3, WORD *ap_gout4);
WORD objc_edit(GEMTREE tree, WORD obj, WORD in_char, WORD *idx, WORD kind);
WORD form_keybd(GEMTREE tree, WORD obj, WORD nxt_obj, WORD thechar,
                WORD *pnxt_obj, WORD *pchar);
WORD form_button(GEMTREE tree, WORD obj, WORD clks, WORD *pnxt_obj);
/* graf_mbox / graf_movebox (72): the same call under both spellings --
 * the Compendium renamed it and an ST source may carry either.  A ghost
 * box walked from (sx,sy) to (ex,ey), for a visual clue.
 * graf_slidebox (76): drag a child within its parent, answering where
 * it ended up, 0..1000 along -- what a dialog's slider is built from
 * (make the bar TOUCHEXIT and call this when it is clicked). */
/* wind_new (109): close and delete every window, and put back
 * wind_update's locks and the pointer's hide count -- the tidy-up a
 * program can ask for after something went wrong.  It leaves the MENU
 * BAR alone; see src/aes/wind.c for why that differs from one of the
 * two donors.  The return is reserved: do not test it. */
WORD wind_new(void);
WORD graf_mbox(WORD w, WORD h, WORD sx, WORD sy, WORD ex, WORD ey);
WORD graf_movebox(WORD w, WORD h, WORD sx, WORD sy, WORD ex, WORD ey);
WORD graf_slidebox(GEMTREE tree, WORD parent, WORD obj, WORD orient);
WORD graf_rubbox(WORD x, WORD y, WORD w, WORD h, WORD *pw, WORD *ph);
WORD graf_watchbox(GEMTREE tree, WORD obj, WORD instate, WORD outstate);
/* fsel_input / fsel_exinput answer their `button` with one of these.  The
 * Compendium names both (fsel_exinput: "FSEL_CANCEL (0) ... FSEL_OK (1)"),
 * and an application that tests the value by its name rather than by 1 is
 * the normal way ST code is written. */
#define FSEL_CANCEL  0
#define FSEL_OK      1
WORD fsel_input(char *path, char *sel, WORD *button);
WORD fsel_exinput(char *path, char *sel, WORD *button, const char *label);
WORD rsrc_saddr(WORD type, WORD index, void *addr);
WORD rsrc_obfix(GEMTREE tree, WORD obj);
/* AES 4: a resource already in memory -- the .RSC file's bytes, as the
 * program carries them -- fixed up and made the program's, as rsrc_load
 * would have.  1 done, 0 refused: another one is loaded, or the file has
 * colour icons (phase 124).  rsrc_free afterwards gives nothing back. */
WORD rsrc_rcfix(void *rc_header);
/* The scrap manager keeps a DIRECTORY, not the scrap: the clipboard is
 * files called SCRAP.* in it, so two programs agree on a place rather
 * than on a format.  The path is your buffer and must be near, as
 * shel_read's is -- a path can outrun the 63-byte far-string bounce. */
WORD scrp_read(char *path);
WORD scrp_write(const char *path);
/* scrp_clear deletes every SCRAP.* in that directory.  It is PC-GEM's:
 * no Atari AES has opcode 82, so a program that must also run on an ST
 * does the walk itself, as the Compendium tells it to. */
WORD scrp_clear(void);
WORD shel_read(char *cmd, char *tail);
/* What the shell runs as the DESKTOP, and the directory it runs in.
 * Neither is an Atari call -- no ST AES serves opcode 126 or 127 -- but
 * both do something here: change the directory and the next return to
 * the desktop happens there; change the name and the shell loads that
 * program instead, from the file.  `cmd` holds 13 bytes and `dir` 114,
 * the donor's sizes, and both must be near. */
WORD shel_rdef(char *cmd, char *dir);
WORD shel_wdef(const char *cmd, const char *dir);
WORD shel_find(char *path);
WORD shel_envrn(char **value, const char *name);

/* -- The GRECT half of the library.
 *
 * rc_intersect and rc_union are Atari's own (FALCON.AES/FUNCTION.C): plain
 * arithmetic on two rectangles, no AES call in either, and every binding
 * library for the ST exposes them because the AES's own redraw loop is
 * written with them -- walk the rectangle list, intersect each against
 * what you meant to draw, draw if anything is left.
 *
 * The `_grect` and `_str` spellings below are gemlib's, not the ROM's:
 * one GRECT where the call underneath takes four loose words, which is
 * how ST source has been written for twenty years.  They are declared
 * here for the same reason VdiHdl is -- they cost nothing, and they are
 * the difference between a real ST application compiling and not. */
WORD rc_intersect(const GRECT *src, GRECT *dst);
void rc_union(const GRECT *src, GRECT *dst);

WORD wind_create_grect(WORD kind, const GRECT *r);
WORD wind_open_grect(WORD handle, const GRECT *r);
WORD wind_get_grect(WORD handle, WORD field, GRECT *r);
WORD wind_set_grect(WORD handle, WORD field, const GRECT *r);
WORD wind_calc_grect(WORD type, WORD kind, const GRECT *in, GRECT *out);
/* WF_NAME / WF_INFO: the string may be NEAR OR FAR and must outlive the
 * window -- the AES keeps all 24 bits of the address and redraws the title
 * from it, so an application editing its title in place is seen to.  The
 * two words are the address high-then-low, which is what this binding
 * sends and what wind.c reassembles; passing only the low word (a bare
 * pointer, or a hand-built call with 0 in the high word) names bank $00
 * and is the silent half of the truncation class tools/nearcast.py
 * guards -- see docs/phase47.md. */
#ifdef __CALYPSI_TARGET_6502__
WORD wind_set_str(WORD handle, WORD field, uint32_t str);  /* near or far */
#else
WORD wind_set_str(WORD handle, WORD field, const char *str);
#endif
WORD form_center_grect(GEMTREE tree, GRECT *r);
WORD form_dial_grect(WORD flag, const GRECT *little, const GRECT *big);
WORD objc_draw_grect(GEMTREE tree, WORD start, WORD depth, const GRECT *r);

/* -- GEMDOS, the ST's osbind names.  Pointers are far so that a buffer
 * Malloc gave out -- which is far memory -- can be read into directly;
 * a near pointer widens to one.  Errors are the ST's negative numbers,
 * src/sys/gemdos.h.  Every call TOS 1.04's GEMDOS has is here, and what
 * each one can mean on this machine is written at its function in
 * src/sys/gemdos.c. */
#define E_OK      0L
#define ERROR    -1L                 /* TOS's generic error: Dsio's */
/* The BIOS's, which Dformat and Drwsec answer with as TOS's floppy calls
 * do (phase 155). */
#define EDRVNR  -2L
#define EUNCMD  -3L
#define EBADRQ  -5L
#define ESECNF  -8L
#define EWRITF  -10L
#define EREADF  -11L
#define EWRPRO  -13L
#define EUNDEV  -15L
#define EINVFN  -32L
#define EFILNF  -33L
#define EPTHNF  -34L
#define ENHNDL  -35L
#define EACCDN  -36L
#define EIHNDL  -37L
#define ENSMEM  -39L
#define EIMBA   -40L
#define EDRIVE  -46L
#define ENSAME  -48L
#define ENMFIL  -49L
#define EGSBF   -67L
#define EPLFMT  -66L

#define FA_RDONLY  0x01
#define FA_HIDDEN  0x02
#define FA_SYSTEM  0x04
#define FA_VOLUME  0x08
#define FA_SUBDIR  0x10
#define FA_ARCHIVE 0x20
#define FA_CHANGED 0x20         /* the same bit, spelled as Pure C and
                                 * gemlib spell it */

/* The longest path GEMDOS composes, NUL included (src/sys/gemdos.c,
 * GD_PATHMAX).  A buffer an application hands to Dgetpath, or builds a
 * search spec in, wants to be this big; <macros.h> spells it PATH_MAX,
 * which is the name mintlib uses and Calypsi's <limits.h> does not have. */
#define GEM_PATH_MAX 128

typedef struct {                /* the ST's, 44 bytes */
    char  d_reserved[21];
    char  d_attrib;
    UWORD d_time;
    UWORD d_date;
    LONG  d_length;             /* unsigned on the ST; long is enough here */
    char  d_fname[14];
} DTA;

typedef struct {                /* Dfree's answer, in clusters of 1 sector */
    LONG b_free, b_total, b_secsiz, b_clsiz;
} DISKINFO;

WORD Sversion(void);
WORD Dsetdrv(WORD drive);       /* returns the drive map */
WORD Dgetdrv(void);
LONG Dsetpath(FA_PARAM(const char) path);
LONG Dgetpath(FA_PARAM(char) buf, WORD drive);
LONG Dcreate(FA_PARAM(const char) path);
LONG Ddelete(FA_PARAM(const char) path);
LONG Dfree(FA_PARAM(DISKINFO) info, WORD drive);
void Fsetdta(FA_PARAM(DTA) dta);
FPTR(DTA) Fgetdta(void);
LONG Fsfirst(FA_PARAM(const char) spec, WORD attr);
LONG Fsnext(void);
LONG Fopen(FA_PARAM(const char) name, WORD mode);
LONG Fcreate(FA_PARAM(const char) name, WORD attr);
LONG Fclose(WORD handle);
LONG Fread(WORD handle, LONG count, FA_PARAM(void) buf);
LONG Fwrite(WORD handle, LONG count, FA_PARAM(const void) buf);
LONG Fseek(LONG offset, WORD handle, WORD mode);
LONG Fdelete(FA_PARAM(const char) name);
LONG Frename(FA_PARAM(const char) oldname, FA_PARAM(const char) newname);
LONG Fattrib(FA_PARAM(const char) name, WORD wflag, WORD attr);
/* There is no C heap: an application's heap block is zero bytes, and
 * malloc/free refuse at link time (src/sys/clib.c).  Far memory comes from
 * Malloc. */
LONG Malloc(LONG size);         /* -1 asks how much is left; 0: no room */
LONG Mfree(FA_PARAM(void) block);

LONG Fdatime(WORD *timeptr, WORD handle, WORD wflag);   /* two words: time, date */
WORD Tgetdate(void);
WORD Tgettime(void);

/* MiNT's clock, and the one to pace anything by: seconds since 1970 and
 * microseconds, from a ~4 kHz timer the system keeps, monotonic and exact
 * to a quarter of a millisecond.  On an ST this exists under MiNT and
 * answers EINVFN under plain TOS, where mintlib falls back to the 200 Hz
 * system variable; that variable is not reachable here, so this is the
 * one door.  `tz` may be 0 and answers zeros if not.  clock() in this
 * kit is built on it (gemlib.c). */
struct timeval  { LONG tv_sec, tv_usec; };
struct timezone { WORD tz_minuteswest, tz_dsttime; };
LONG Tgettimeofday(FA_PARAM(struct timeval) tv, FA_PARAM(struct timezone) tz);

/* MiNT's Ssystem (0x154), the one mode this machine answers: S_GETCOOKIE,
 * a cookie by name (phase 150).  `arg2` the address a LONG goes to, then 0
 * when found; with arg2 0 the value itself.  -1 when the jar has no such
 * cookie, EINVFN for another mode, and Ssystem(S_INQUIRE, 0, 0) 0 to say
 * the call is there.  What the jar holds: <mint/cookie.h>, or simply
 * Getcookie() there. */
#define S_INQUIRE    (-1)
#define S_GETCOOKIE  8
LONG Ssystem(WORD mode, LONG arg1, LONG arg2);

/* gem4xe's cookie G4CT (phase 165): what cartridge the machine has, found
 * at boot -- none, the XL/XE's own BASIC, or a cartridge.  To run it, ask
 * shel_write(SHW_EXEC, 0, 0, SH_CARTRIDGE, "") as for a program: GEM ends,
 * the cartridge runs, and its DOS (BASIC's DOS) brings GEM back.  A plain
 * Atari program (.COM, .XEX, .EXE, .OBJ) is run the same way by its name. */
#define G4CT_COOKIE  0x47344354L        /* 'G4CT' */
#define G4CT_NONE    0
#define G4CT_BASIC   1
#define G4CT_CART    2
#define SH_CARTRIDGE "CAR:"

/* gem4xe's cookies G4CP, G4VD and G4RM: the machine as the system found it
 * at boot, which the desktop's About box shows.  G4CP the processor gem4xe
 * runs on (a Rapidus is a 65C816 with a board of its own); G4VD the screen
 * the VDI drives; G4RM the memory gem4xe found, in KB, the 64 the CPU sees
 * counted in. */
#define G4CP_COOKIE  0x47344350L        /* 'G4CP' */
#define G4CP_6502    0
#define G4CP_65C816  1
#define G4CP_RAPIDUS 2
#define G4VD_COOKIE  0x47345644L        /* 'G4VD' */
#define G4VD_ANTIC   0
#define G4VD_VBXE    1
#define G4RM_COOKIE  0x4734524DL        /* 'G4RM' */

/* gem4xe's own (0x1F0): the DOS's command processor -- SpartaDOS X's, or
 * on G4DOS gem4xe's own commands (src/sys/doscmd.c) -- given `line`, run to completion with GEM's screen left as it is, and
 * every byte it printed caught in `out`, `max` bytes of it (a Malloc'd
 * buffer; the DOS's EOL, $9B, ends its lines).  The bytes caught, or
 * EINVFN on a DOS with no such entry; Psystem(0, 0, 0) asks only that.
 * The command runs on a console it cannot show, so one that asks a
 * question has nobody to answer it. */
LONG Psystem(FA_PARAM(const char) line, FA_PARAM(void) out, LONG max);

/* gem4xe's own (0x1F1): which of D1: to D8: answer, asked through the DOS
 * now, as Dsetdrv's map -- bit 0 D1: -- and Dsetdrv's answer from then on.
 * A SpartaDOS keeps no map of its own, so until this is asked Dsetdrv
 * says D1: and D2:.  An absent drive costs about a second; this is for a
 * person who asked (the desktop's Install devices).  EINVFN before 0.13. */
LONG Dprobe(void);

/* gem4xe's own (0x1F7): what `drive` (0 the current, 1 A:) can do with
 * folders, as bits -- DC_FOLDERS paths carry them; DC_RENDIR Frename
 * renames one; DC_MOVE Frename moves a file or a folder to another folder
 * of the drive.  So a program offers what the DOS will do rather than
 * offering it and failing: SpartaDOS X has folders and does neither,
 * G4DOS does all three, DOS 2 none.  EINVFN before phase 152.
 *
 * Frename itself: the new name in another folder is a move where
 * DC_MOVE says so and EACCDN where not; on another drive, ENSAME. */
#define DC_FOLDERS  0x01
#define DC_RENDIR   0x02
#define DC_MOVE     0x04
LONG Dcaps(WORD drive);

/* gem4xe's own (0x1F8 to 0x1FA, phase 155): the drive itself, for a
 * program that formats or copies whole disks, as DISKUTIL does.  They go
 * to the drive through SIO, past whatever DOS runs, and `drive` is 1 for
 * D1: to 8 -- never 0 for the current one: these erase disks.
 *
 * Dgeom: what the drive is, DG_LEN bytes at `buf`, words low byte first:
 *    0  the sector size of the disk in it now: 128, 256 or 512
 *    2  how many sectors it has
 *    4  DG_FLOPPY  a disk drive, which Dformat will format (a hard disk's
 *                  partition, a FujiNet's big image, is not)
 *       DG_PERCOM  it takes a geometry, so every density
 *       DG_WPROT   the disk in it is write-protected
 *    6  the densities Dformat may be asked for, bit 1 << DF_SD and so on
 *    8  the drive's PERCOM block as it sent it, 12 bytes; 0s from an 810
 *       or a 1050, which have none
 * 0, or EDRIVE for no such drive, EDRVNR when nothing answered.
 *
 * Dformat: the disk in `drive` formatted at DF_ASIS (the density it has
 * now), DF_SD (720 sectors of 128 bytes), DF_ED (1040 of 128, a 1050's
 * enhanced), DF_DD (720 of 256) or DF_DSDD (1440 of 256, two sides).  The
 * sectors the drive found bad go to `bad` (DF_BADLEN bytes, or 0): words,
 * low byte first, ending at $FFFF.  How many there were, or EUNDEV (not a
 * disk drive), EWRPRO, EUNCMD (a density the drive cannot do: an 810
 * asked for enhanced, double density on a drive that takes no geometry),
 * EDRVNR or EWRITF.  It lays no file system; that is the program's.
 *
 * Drwsec: `count` sectors from `sector` (the first is 1) read into `buf`
 * (rw 0) or written from it (rw 1).  `secsize` is Dgeom's, and each sector
 * takes that much of the buffer: on a 256-byte disk sectors 1 to 3 are 128
 * bytes, and fill the first half of their place.  0, or the error at the
 * first sector that failed: ESECNF (past the end of the disk), EREADF,
 * EWRITF, EWRPRO, EDRVNR.
 *
 * After a Dformat or a write, G4DOS's folders forget what they knew of the
 * disk.  EINVFN on 0.15 and earlier. */
#define DG_LEN      20
#define DG_FLOPPY   0x0001
#define DG_PERCOM   0x0002
#define DG_WPROT    0x0004
#define DF_ASIS     0
#define DF_SD       1
#define DF_ED       2
#define DF_DD       3
#define DF_DSDD     4
#define DF_BADLEN   256
LONG Dgeom(WORD drive, FA_PARAM(void) buf);
LONG Dformat(WORD drive, WORD density, FA_PARAM(void) bad);
LONG Drwsec(WORD drive, WORD rw, UWORD sector, UWORD count, UWORD secsize,
            FA_PARAM(void) buf);

/* gem4xe's own (0x1FB): one SIO frame to device `dev` -- DS_FUJI, the
 * FujiNet, is the only one served -- with command `cmd` and DAUX `aux`
 * (AUX1 its low byte).  `dir` DS_NONE sends no data, DS_READ has the device
 * send `len` bytes into `buf`, DS_WRITE sends it `len` bytes from `buf`;
 * at most DS_MAX.  0, or EDRVNR (nobody answered: no FujiNet), EUNCMD (it
 * refused the command), ERROR (it answered with an error), EBADRQ, or
 * EINVFN for any other device.  EINVFN on 0.19 and earlier.
 * The FujiNet's Set device full path ($E2), Mount image ($F8) and
 * Unmount image ($E9), which change the disk in drive AUX1 + 1, answer
 * EACCDN while a file is open on that drive; after a mount or an eject
 * the system forgets what it had read of the drive. */
#define DS_NONE     0
#define DS_READ     1
#define DS_WRITE    2
#define DS_MAX      512
#define DS_FUJI     0x70
LONG Dsio(WORD dev, WORD cmd, UWORD aux, WORD dir, UWORD len,
          FA_PARAM(void) buf);

/* gem4xe's own (0x1F2): the `len` bytes at `addr` exactly, from the far
 * heap, the program's until it ends -- `addr` back (rounded down to 4), or
 * ENSMEM if any of it is not free heap.  For memory a program must find at
 * a fixed address; GSlayer takes bank $E1 with it.  EINVFN on 0.13 and
 * earlier. */
LONG Mclaim(LONG addr, LONG len);

/* gem4xe's own (0x1F3), for a control panel: module i of
 * appl_getinfo(AES_CPX)'s table loaded again (on 1) -- run, so its slot's
 * vtable is live -- or freed (on 0), unless its header says CPX_RESIDENT.
 * 0, or a GEMDOS error: ENSMEM for no room, EPLFMT for a module that
 * declined.  A module that is not CPX_RESIDENT is freed after boot and
 * its vtable reads 0 until this loads it.  EINVFN on 0.13 and earlier. */
LONG Cpxload(WORD i, WORD on);

/* gem4xe's own (0x1F6), for a control panel's Options: what Cpxfile does
 * to the modules' folder and the AES's table, each file name bare and
 * named as the boot found the modules -- not by GEMDOS's path, which the
 * desktop moves.
 *   CF_RELOAD  the folder read again: how many are listed, or EACCDN
 *              while a module that is not resident is loaded
 *   CF_UNLOAD  slot i out of the table until the next reload; EACCDN for
 *              one that is loaded (resident, or open)
 *   CF_READ    up to i bytes (at most 64) of file `a` into `b`: how many
 *   CF_WRITE   i bytes from `b` into file `a`, made or replaced
 *   CF_RENAME  file `a` renamed `b`
 *   CF_FIND    the i-th name matching the pattern `a`, into `b` (14
 *              bytes): 0, or ENMFIL when there are no more
 * EINVFN on 0.13 and earlier. */
#define CF_RELOAD   0
#define CF_UNLOAD   1
#define CF_READ     2
#define CF_WRITE    3
#define CF_RENAME   4
#define CF_FIND     5
LONG Cpxfile(WORD op, WORD i, FA_PARAM(const void) a, FA_PARAM(void) b);

/* gem4xe's own (0x1F4, 0x1F5): SUB-POOLS, GS/OS's aux user IDs.  After
 * Mpool(n), 1 to 15, what the program takes -- Malloc and Mxalloc, a
 * resource, anything gem4xe takes on its behalf -- is in its sub-pool n,
 * and Mfreepool(n) frees all of that at once; Mpool(0) goes back to its
 * own memory.  Mpool answers the sub-pool before; both answer ERANGE for a
 * number outside 0-15 (Mfreepool: 1-15).  A program's exit frees every
 * sub-pool it had.  EINVFN on 0.13 and earlier. */
LONG Mpool(WORD sub);
LONG Mfreepool(WORD sub);

/* The C functions, through the ST's standard handles: 0 and 1 the
 * console, a VT-52 on GEM's screen; 2 aux:, with nothing behind it here;
 * 3 prn:, the printer GEM4XE.CFG names.  Fforce points one at a file or
 * another device, Fdup keeps one to put back.  An input returns a key as
 * the ST does: ASCII in the low byte, the scan code in the third. */
#define GSH_CONIN   0
#define GSH_CONOUT  1
#define GSH_AUX     2
#define GSH_PRN     3
#define DEV_READY  -1
#define DEV_BUSY    0
LONG Cconin(void);
void Cconout(WORD c);
WORD Cauxin(void);
void Cauxout(WORD c);
WORD Cprnout(WORD c);           /* non-zero if it went */
LONG Crawio(WORD c);            /* 0xFF reads without waiting: 0, no key */
LONG Crawcin(void);
LONG Cnecin(void);
void Cconws(const char FAR *s);
void Cconrs(char FAR *buf);     /* buf[0] the most, buf[1] the count, no NUL */
WORD Cconis(void);
WORD Cconos(void);
WORD Cprnos(void);
WORD Cauxis(void);
WORD Cauxos(void);
LONG Fdup(WORD handle);
LONG Fforce(WORD handle, WORD target);

/* The rest of memory, the clock, and the end.  There is one kind of
 * memory, so Mxalloc's mode is moot, and no user mode for Super to leave.
 * Pterm does not return: what it is given is what the program's loader
 * sees, as it would main()'s value. */
#define MX_STRAM     0
#define MX_TTRAM     1
#define MX_PREFSTRAM 2
#define MX_PREFTTRAM 3
#define SUP_INQUIRE  1L
LONG Mxalloc(LONG size, WORD mode);
LONG Mshrink(void FAR *block, LONG newsize);    /* smaller only */
/* Mode 0, load and go, only: the child's code, or an error.  The tail is
 * the ST's -- a length byte, then the bytes -- and the child reads it with
 * shel_read; the environment is not passed on. */
#define PE_LOADGO    0
LONG Pexec(WORD mode, const char FAR *name, const char FAR *tail,
           const char FAR *env);
LONG Super(void FAR *stack);
WORD Tsetdate(UWORD date);      /* 0; non-zero for a bad date or no clock */
WORD Tsettime(UWORD time);
void Pterm0(void);
void Pterm(WORD code);
void Ptermres(LONG keep, WORD code);


/* THE 6502'S FAR ARGUMENTS (FA_PARAM, above): each call taking one takes
 * a near pointer or a far address alike.  Not in gemlib.c, which defines
 * them (GEMLIB_DEFS). */
#if defined(__CALYPSI_TARGET_6502__) && !defined(GEMLIB_DEFS)
#define form_alert(d, s)        (form_alert)((d), FAR_ARG(s))
#define wind_set_str(h, f, s)   (wind_set_str)((h), (f), FAR_ARG(s))
#define shel_get(b, n)          (shel_get)(FAR_ARG(b), (n))
#define shel_put(d, n)          (shel_put)(FAR_ARG(d), (n))
#define Dsetpath(p)             (Dsetpath)(FAR_ARG(p))
#define Dgetpath(b, d)          (Dgetpath)(FAR_ARG(b), (d))
#define Dcreate(p)              (Dcreate)(FAR_ARG(p))
#define Ddelete(p)              (Ddelete)(FAR_ARG(p))
#define Dfree(i, d)             (Dfree)(FAR_ARG(i), (d))
#define Fsetdta(d)              (Fsetdta)(FAR_ARG(d))
#define Fsfirst(s, a)           (Fsfirst)(FAR_ARG(s), (a))
#define Fopen(n, m)             (Fopen)(FAR_ARG(n), (m))
#define Fcreate(n, a)           (Fcreate)(FAR_ARG(n), (a))
#define Fread(h, c, b)          (Fread)((h), (c), FAR_ARG(b))
#define Fwrite(h, c, b)         (Fwrite)((h), (c), FAR_ARG(b))
#define Fdelete(n)              (Fdelete)(FAR_ARG(n))
#define Frename(o, n)           (Frename)(FAR_ARG(o), FAR_ARG(n))
#define Fattrib(n, w, a)        (Fattrib)(FAR_ARG(n), (w), (a))
#define Mfree(b)                (Mfree)(FAR_ARG(b))
#define Tgettimeofday(t, z)     (Tgettimeofday)(FAR_ARG(t), FAR_ARG(z))
#define Psystem(l, o, m)        (Psystem)(FAR_ARG(l), FAR_ARG(o), (m))
#define Dgeom(d, b)             (Dgeom)((d), FAR_ARG(b))
#define Dformat(d, n, b)        (Dformat)((d), (n), FAR_ARG(b))
#define Drwsec(d, r, s, c, z, b) (Drwsec)((d), (r), (s), (c), (z), FAR_ARG(b))
#define Dsio(v, c, a, d, n, b)  (Dsio)((v), (c), (a), (d), (n), FAR_ARG(b))
#define Cpxfile(o, i, a, b)     (Cpxfile)((o), (i), FAR_ARG(a), FAR_ARG(b))
#endif
#endif /* GEM4XE_APP_GEM_H */
