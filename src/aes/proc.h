/* proc.h -- the AES's processes.
 *
 * GEM gives every process a queue of messages, a set of event blocks
 * saying what it is waiting for, and a stack; the dispatcher runs
 * whichever of them can go (EmuTOS aes/gemdisp.c, aes/gemasync.c).  Until
 * the desk accessories there was one process here and every one of those
 * was a file static in src/aes/event.c, which is what the comment above
 * gl_queue said in as many words: "One process here, so one queue."
 *
 * This is that state, made plural.  The stack half is src/sys/ctx.h --
 * the contexts share the one engine stack and take turns on it.  What is
 * here is the AES half: who is running, what each of the others is
 * waiting for, and whether it has arrived.
 *
 * HOW A TURN CHANGES HANDS.  At one place only: ev_poll(), which every
 * wait loop in event.c spins on.  A process about to spin records what it
 * is waiting for in p_evwait, and ev_poll hands the processor to any
 * OTHER process whose wait is already satisfied.  Nothing pre-empts and
 * nothing is timed: a process that never waits never yields, exactly as
 * in the donor, where a program that computes for a minute freezes the
 * accessories for a minute too.
 *
 * WHEN A TURN MAY NOT CHANGE HANDS.  While the control manager is inside
 * a gesture -- a menu pulled down, a gadget held, a button still down --
 * the mouse belongs to it until the button comes up, which is GEM's own
 * rule (set_mown refuses to transfer with a button down) and here also a
 * practical one: ct_run is a call nested in the application's wait and
 * its state is the AES's, not the process's.  One turn does change with
 * a button down: a press in a program's own window goes to the input's
 * owner at once when another process's poll saw it (proc_pass).  Gated by
 * the drag in tests/emu/apps6.py's EDIT.
 *
 * HOW BIG.  The Desk box has six accessory slots because the resource
 * has eight children and the AES rebuilds the chain by index
 * (tools/deskrsc.py, and the invariant is the donor's).  Six SLOTS is not
 * six PROGRAMS: one accessory may register more than one name.
 *
 * The binding limit used to be bank $00 rather than the menu -- the pool
 * is 14 KB and the desktop with its resource was most of it, so three
 * accessories was all there were records for, whatever the box could
 * draw.  The desktop's resource moved to far memory on 2026-09-19
 * (src/aes/rsrc.c prefers far for a caller that can take it) and gave
 * back about 6 KB, so the processes now match the slots: six, as TOS and
 * EmuTOS have.  The loader still stops when the POOL says no rather than
 * when this number does -- six accessories that each want a near region
 * can still run it out, and sh_accfull counts the ones that did.
 */
#ifndef GEM4XE_PROC_H
#define GEM4XE_PROC_H

#include "aes/aes.h"
#include "sys/ctx.h"

#define NUM_ACCS    6           /* menu slots: the Desk box's children */
/* SEVEN: the application, and one per Desk menu slot.  It was four --
 * three accessories -- while bank $00 could not afford more, which made
 * gem4xe's real limit three however many slots the box could draw.  The
 * desktop's resource went to far memory on 2026-09-19 and gave the pool
 * back about 6 KB, which is what pays for the other three. */
#define NUM_PROCS   7
/* HOW MANY CAN ACTUALLY REGISTER.  An accessory needs a process record
 * (src/aes/shel.c, sh_ldacc: proc_new or sh_accfull), so this follows
 * NUM_PROCS rather than being stated twice -- and one more accessory is
 * refused by proc_new before menu_register is reached.  With NUM_PROCS
 * at 7 it is 6, which is what the Desk box has slots for and what
 * TOS/EmuTOS allow.  NUM_ACCS still bounds the TREE: the resource must
 * carry all eight children of the Desk box whether they are used or
 * not. */
#define MAX_ACCS    (NUM_PROCS - 1)
#define ACC_MSGS    8           /* an accessory's queue, in messages */

/* The width of the name appl_find searches, and the donor's (struct.h
 * calls it "architectural", which it is: the Compendium tells the CALLER
 * to pad its name to exactly eight characters, so the compare is over
 * exactly eight and the field is exactly eight). */
#define AP_NAMELEN  8

#define P_FREE  0               /* the record is not in use */
#define P_NEW   1               /* loaded, never given a turn */
#define P_LIVE  2               /* running, or parked with a wait recorded */
#define P_DONE  3               /* its program returned */
/* In p_evwait beside the MU_* bits: parked in wind_update(BEG_UPDATE)
 * until the process holding the screen lets it go (src/aes/wind.c,
 * wm_lock; phase 97). */
#define EVW_UPDATE 0x4000

typedef struct PROC {
    CTX      p_ctx;             /* its turn on the engine stack */
    WORD     p_stat;
    WORD     p_evwait;          /* the MU_* it is parked on; 0 while running */
    uint32_t p_tdead;           /* MU_TIMER: the tick it is due at */
    WORD    *p_queue;           /* p_qmax messages of eight words */
    WORD     p_qmax, p_qcount;
    /* The one button wait a process can have outstanding.  It was a file
     * static in event.c and is per process for the same reason the queue
     * is: two of them can be inside ev_multi at once now. */
    WORD     p_bwactive, p_bwwant, p_bwdone, p_bwclicks;
    uint32_t p_bwparm;
    /* Its loaded resource.  This has to be per process or an accessory
     * that keeps one -- which it must, since it takes all its bank $00
     * memory before the first program and never gives it back -- would
     * stop every application from loading one.  The pool's rule survives:
     * the accessory's resource is taken first and never freed, the
     * application's is taken above it and wound back on exit, so the
     * releases are still in the reverse of the takes. */
    uint32_t p_rsc;             /* its resource's BASE: bank $00 or far (docs/far-trees.md), 0 if none */
    uint16_t p_rscmark;         /* the pool before its load */
    uint32_t p_rscfar;          /* its far block when it went far (the same as p_rsc); 0 in the pool */
    /* AND ONE NESTED ABOVE IT.  A program whose own resource is resident
     * -- the desktop's -- can still put up a dialog kept in a resource of
     * its own, by loading it over the top and freeing it again: the pool
     * is a stack, so the releases stay in the reverse of the takes.  GEM
     * gives a program one resource; this is one more, and a program that
     * loads only one never sees it (src/aes/rsrc.c). */
    uint32_t p_rsc2;            /* the nested one's base, or 0 */
    uint16_t p_rscmark2;        /* the pool before ITS load */
    uint32_t p_rscfar2;         /* ...and the far heap, as above */
    /* Its open files and its search state (src/sys/gemdos.c).  These
     * were three file statics, and app_free closed EVERY process's
     * handles when any program exited -- which an accessory cannot
     * survive if it is holding a file.  Per process, gemdos_release()
     * releases the running one's, and at app_free the running one IS the
     * program that has just ended, because an application is process 0. */
    uint16_t p_gdowned;         /* the IOCBs Fopen has out, bit n */
    uint16_t p_gdateof;         /* ...and those a read took to the end */
    uint32_t p_gddta;           /* its Disk Transfer Address */
    /* What appl_find searches: eight characters of the file the process
     * was loaded from, blank-padded and DELIBERATELY NOT TERMINATED,
     * because eight characters is the whole field.  Blanks, not zeroes:
     * a record full of zeroes matches the empty string, so a program
     * that asked appl_find("") would be told it had found process 0. */
    char     p_name[AP_NAMELEN];
    /* The AES 4 messages it said it understands, shel_write(SWM_NEWMSG):
     * NM_APTERM, or nothing -- and a shutdown asks only a process that
     * has said so (src/aes/shel.c, phase 123).  Cleared for each program
     * process 0 runs, and for each accessory's new record. */
    WORD     p_msgs;
} PROC;

extern PROC *proc_tab;          /* NUM_PROCS records, the caller's memory */
extern WORD  proc_n;            /* records in use: 1 until an accessory loads */
extern WORD  proc_turns;        /* turns handed over since start-up */

/* Who the mouse and the keyboard belong to.  GEM keeps one gl_mowner and
 * hands it about as the pointer crosses windows (geminput.c); here it
 * starts as the application and moves to an accessory for as long as one
 * is open.  It is also what keeps the round robin honest: THE INPUT
 * OWNER IS ALWAYS READY TO RUN, because it is the one that can see the
 * mouse, and without that rule an accessory that finishes a dialog and
 * parks on a message starves the application for ever -- neither of them
 * has a message or a deadline, so neither would ever be chosen. */
extern PROC *proc_input;

/* The running process, the donor's name for it.  p_ctx is the first
 * member, so the context the switch is holding IS the process -- which
 * means there is no second copy of "who is running" to keep in step with
 * ctx_cur, and no way for the two to disagree. */
#define rlr     ((PROC *)ctx_cur)

/* The application's process and its context.  Call ctx_init() on
 * proc_app->p_ctx FROM THE SHALLOWEST PLACE THAT WILL EVER SWITCH --
 * src/sys/ctx.h says why, and main() is that place. */
#define proc_app    (&proc_tab[0])

/* THE SHELL, PARKED, while a program runs as process 0 (switcher step 1,
 * docs/switcher-plan.md; src/aes/shel.c, sh_run).  Process 0's p_ctx is
 * whoever is running as process 0 -- it has to be, rlr is ctx_cur -- so
 * the shell and the program it runs take turns in it, and the one that is
 * not running is kept here.  A CTX, not a PROC: nobody switches to it but
 * a program's context when it ends (ctx_root).  It is the store's last
 * thirty bytes, after the records, so it is in the pool beside them and
 * the pool's models (tools/memreport.py) see it through proc_store_size. */
#define proc_shell  ((CTX *)&proc_tab[NUM_PROCS])

/* The records, in memory the CALLER owns: PROC_STORE bytes of bank $00.
 * The engine takes them from the pool; a milestone runner that has no
 * loader and no pool passes a static array, which is why proc.c allocates
 * nothing itself.  FALSE for a null store. */
#define PROC_STORE  (NUM_PROCS * sizeof(PROC) + sizeof(CTX))
/* ...and as a word in the image, which is what the callers allocate by and
 * what tools/memreport.py reads out of build/gem.elf: its model of the
 * pool had 7 * 52 written in, and the records grew to 90 bytes each
 * without anything noticing (phase 100). */
extern const uint16_t proc_store_size;
WORD  proc_init(void *store);
/* A record as proc_init leaves it, but for its context and its queue's
 * place: process 0 after a program is put aside (src/aes/shel.c). */
void  proc_fresh(PROC *p);
WORD  proc_pid(const PROC *p);
PROC *proc_of(WORD pid);

/* A record for a program about to be loaded, taking the queue the caller
 * has found room for.  0 when there is no record left. */
PROC *proc_new(WORD *queue, WORD qmax);

/* Give back the record proc_new() handed out, when the load it was for
 * did not happen. */
void  proc_drop(PROC *p);

/* Name a process after the file it is running, and find one by that
 * name: what appl_find (13) searches.  proc_name() takes the WHOLE path
 * the shell was given and keeps the last component's first eight
 * characters, stopping at the extension; proc_byname() compares over all
 * eight, so a caller that did not blank-pad finds nothing -- which is
 * what a real AES does and what the caller is told to expect. */
void  proc_name(PROC *p, const char *path);
void  proc_nameto(char *out, const char *path);  /* AP_NAMELEN of out */
PROC *proc_byname(const char *name);

/* Somebody else's turn, if anybody else can go.  ev_poll() calls it,
 * and it does nothing for a process that is not parked on an event --
 * see the body. */
void  proc_yield(void);

/* ...and the same handover for a process that is NOT parked, which is
 * what appl_yield (17) asks for.  TRUE if a turn was given away. */
WORD  proc_handover(void);

/* Turns to everybody with a message waiting, until nobody has one or
 * `rounds` have gone by: the barrier the shell puts between AC_CLOSE and
 * tearing the windows down. */
#define ACC_ROUNDS  32
void  proc_drain(WORD rounds);

/* TRUE when p could run now: it has never had a turn, or what it is
 * waiting for has arrived. */
WORD  proc_ready(const PROC *p);

#endif /* GEM4XE_PROC_H */
