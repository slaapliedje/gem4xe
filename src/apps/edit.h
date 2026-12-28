/* What EDIT's two halves share: src/apps/edit.c, the window and the keys,
 * and src/apps/edops.c, the commands. */
#ifndef EDIT_H
#define EDIT_H

#define ED_MAX    32768L            /* the largest file EDIT opens */
#define ED_CAP    40960U            /* the buffer: that, and 8 KB to type */
#define PATHLEN   GEM_PATH_MAX
#define FIND_W    24                /* a dialog's field (tools/editrsc.py) */

/* edit.c */
extern EDBUF ed;
extern uint16_t cur, goal, curline; /* the cursor, its column, its line */
extern uint16_t mark;               /* the selection's other end, or ED_NONE */
extern WORD typing;                 /* keys typed on in one undo step */
extern WORD marking;                /* the arrows stretch it */
extern uint16_t top, topline, left; /* the view */
extern char path[PATHLEN];          /* the file's, "" for an untitled one */
extern char lastdir[PATHLEN];
extern char msg[300];

FPTR(const char) str(WORD i);
uint16_t nlen(const char *s);
void scpy(char *d, FPTR(const char) s, uint16_t max);
const char *name_of(const char *p);
void dir_of(const char *p, char *dir);
WORD alert(WORD which, uint32_t n);
void sel_span(uint16_t *sa, uint16_t *sz);
void set_title(void);
void set_info(void);
void set_slider(void);
void redraw_all(void);
WORD cur_row(void);
void touched(WORD row, uint16_t lines);

/* edops.c */
WORD load(const char *p);
WORD let_go(void);
WORD fsel_ask(char *out, WORD what);
WORD do_save(void);
WORD do_saveas(void);
void do_open(void);
void do_new(void);
void op_begin(void);
void op_end(void);
WORD sel_delete(void);
WORD sel_copy(void);
void do_paste(void);
void do_undo(WORD redo);
void do_mark(void);
void do_all(void);
WORD dialog(WORD which, WORD first, GEMTREE *tree);
void do_find(void);
void do_next(void);
void do_replace(void);
void do_line(void);

#endif
