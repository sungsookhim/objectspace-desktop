/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Text Editor's text (0.9 step 9), without its window: UTF-8 in one
 * piece, its lines, edits with undo and redo (typing run together),
 * find and replace; read from a file (UTF-8, with or without a BOM, LF or
 * CRLF; anything else read as Latin-1 and read-only) and saved (the same
 * line ends, atomically, the file's mode kept).
 */
#ifndef OSD_TEXTEDIT_CORE_H
#define OSD_TEXTEDIT_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct te_edit te_edit;

typedef struct {
    char *s;                  /* the text, NUL-terminated, LF line ends */
    size_t len, cap;
    size_t *ls;               /* each line's start; nl of them (at least 1) */
    size_t nl;
    te_edit *undo, *redo;     /* stacks (newest first) */
    size_t nundo;
    long saved_at;            /* the undo depth when saved (-1: never the same again) */
    long depth;               /* steps done (undo: one less) */
    bool joining;             /* the last edit typed: the next typed joins it */
    long group_seq;           /* each step's number */
    int grouping;             /* te_group_begin's, nested */
    bool group_open;          /* the group's first edit made: the rest join it */
} te_doc;

typedef enum { TE_UTF8, TE_LATIN1 } te_encoding;

typedef struct {
    te_encoding enc;
    bool bom, crlf;
    bool readonly;            /* not UTF-8: read as Latin-1, not saved over */
} te_info;

void te_init(te_doc *d);
void te_free(te_doc *d);
/* The whole text replaced (no undo; the history cleared). */
void te_set_text(te_doc *d, const char *s, size_t n);

/* Read: false with the reason (a missing file is an error here). */
bool te_load(te_doc *d, const char *path, te_info *info, char *err, size_t errn);
/* Saved to path (its line ends and BOM as info says; UTF-8). False with
 * the reason. The text is then "saved" (te_modified false). */
bool te_save(te_doc *d, const char *path, const te_info *info, char *err, size_t errn);
/* The bytes a save would write (for checks): malloc'd, *n its length. */
char *te_bytes(const te_doc *d, const te_info *info, size_t *n);

bool te_modified(const te_doc *d);

/* Lines: 0-based. */
size_t te_line_of(const te_doc *d, size_t pos);
size_t te_line_start(const te_doc *d, size_t line);
size_t te_line_end(const te_doc *d, size_t line);   /* before its LF */

/* UTF-8 steps (whole characters). */
size_t te_next(const te_doc *d, size_t pos);
size_t te_prev(const te_doc *d, size_t pos);
size_t te_word_right(const te_doc *d, size_t pos);
size_t te_word_left(const te_doc *d, size_t pos);
void te_word_at(const te_doc *d, size_t pos, size_t *a, size_t *b);

/* [a, b) replaced by ins (n bytes); typed: run together with the last
 * typed edit next to it for undo. Returns the position after ins. */
size_t te_replace(te_doc *d, size_t a, size_t b, const char *ins, size_t n, bool typed);
/* The edits grouped: everything until te_group_end one undo step. */
void te_group_begin(te_doc *d);
void te_group_end(te_doc *d);
/* Undo or redo one step: false when there is none; *a, *b the text it
 * touched (selected after). */
bool te_undo(te_doc *d, size_t *a, size_t *b);
bool te_redo(te_doc *d, size_t *a, size_t *b);
bool te_can_undo(const te_doc *d);
bool te_can_redo(const te_doc *d);

/* Find: the next match from pos (backwards: the last before pos), round
 * the end; false when none. Case: exact; else ASCII letters folded.
 * Whole: not inside a word (letters, digits, _ and non-ASCII). */
bool te_find(const te_doc *d, const char *needle, size_t pos, bool match_case, bool whole, bool backwards,
             size_t *a, size_t *b);
size_t te_count(const te_doc *d, const char *needle, bool match_case, bool whole);
/* Every match replaced (one undo step); how many. */
size_t te_replace_all(te_doc *d, const char *needle, const char *with, bool match_case, bool whole);

/* Text a program gave (a paste, a drop): valid UTF-8, CRLF and CR as LF,
 * NULs dropped. malloc'd. */
char *te_clean(const char *s, size_t n, size_t *out_n);

#endif
