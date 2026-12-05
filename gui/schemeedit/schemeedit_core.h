/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Scheme Editor's model (0.11, v0.11-design.md 1): a scheme's
 * properties as the OsdScheme class declares them (classes/OsdScheme.osdi;
 * tests/test_schemeedit.c keeps the two in step), each a text value as the
 * service gives and takes it ("key=value;..."), checked when set; the
 * contrast of two colours (WCAG). No drawing here.
 */
#ifndef OSD_SCHEMEEDIT_CORE_H
#define OSD_SCHEMEEDIT_CORE_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    SE_COLOR,       /* "#rrggbb" */
    SE_COLOR_OPT,   /* "#rrggbb", or "" (TheBar's: the face's, the text's) */
    SE_NUMBER,      /* a whole number within min..max */
    SE_CHOICE,      /* one of choices ("a,b,c") */
    SE_TEXT,        /* any text (the Dialogs font) */
} se_kind;

typedef struct {
    const char *key, *label, *group;
    se_kind kind;
    const char *choices;     /* SE_CHOICE */
    int min, max;            /* SE_NUMBER */
} se_prop;

extern const se_prop se_props[];
extern const size_t se_nprops;
extern const char *const se_groups[];   /* the groups in their order */
extern const size_t se_ngroups;

const se_prop *se_prop_of(const char *key);   /* NULL: not a scheme's */

#define SE_MAX_PROPS 64
typedef struct {
    char *v[SE_MAX_PROPS];   /* se_props[i]'s value, never NULL once read */
} se_values;

/* From "key=value;..." (unknown keys and bad values passed over; what is
 * not given: ""), and back (every property, in se_props' order). */
void se_values_read(se_values *s, const char *desc);
char *se_values_describe(const se_values *s);   /* caller frees */
void se_values_copy(se_values *to, const se_values *from);
void se_values_free(se_values *s);
bool se_values_equal(const se_values *a, const se_values *b);
const char *se_get(const se_values *s, const char *key);   /* "" if unknown */
/* Set, if the value is right for the property (a colour lower-cased; a
 * number within its range); false: unknown key or bad value, unchanged. */
bool se_set(se_values *s, const char *key, const char *value);
/* "key=value;..." of only what differs from base. Caller frees. */
char *se_values_changed(const se_values *s, const se_values *base);

/* Colours. */
bool se_color(const char *hex, double rgb[3]);   /* "#rrggbb" */
double se_luminance(const double rgb[3]);
double se_contrast(const char *a, const char *b);   /* 1..21; 0 if either is not a colour */

/* Contrast (0.11 step 4): each text and what it sits on, measured
 * (WCAG); under `warn` a warning, under `bad` a strong one. TheBar's
 * empty colours are the face's and the text's. Disabled text is not
 * measured (it is meant to be faint). */
typedef struct { const char *text, *bg, *what; double warn, bad; } se_pair;
extern const se_pair se_pairs[];
extern const size_t se_npairs;
typedef struct { int pair; double ratio; bool bad; } se_warning;
/* The pairs under their warn mark, worst first; how many (at most max). */
size_t se_warnings(const se_values *s, se_warning *out, size_t max);
/* The worst warning involving key (as text or background); -1: none. */
int se_warning_of(const se_warning *w, size_t n, const char *key);

/* The quick start (0.11 step 5, the owner's sheet of 2026-12-04): a
 * whole scheme from three colours, every text readable on what it sits
 * on. The 3D edges from the face; the window background lighter (or, for a
 * dark face, darker) than it; text black or white, whichever reads better;
 * the title bar, selection and highlights the accent; the inactive title
 * the accent greyed towards the face; the tooltip a pale (or deep)
 * accent; the urgent colours and the meters kept; sizes, frame style,
 * title-bar buttons and the Dialogs font from `style` (NULL: Classic's).
 * False if a colour is not "#rrggbb". */
bool se_derive(se_values *out, const char *face, const char *accent, const char *desktop, const se_values *style);

/* .osdscheme files (0.11 step 6, v0.11-design.md 4): text, a first line
 * "# Objectspace scheme 1", then "title=", "base=" and every property
 * a line, as "key=value". Caller frees. */
#define SE_FILE_HEAD "# Objectspace scheme 1"
char *se_file_write(const se_values *s, const char *title, const char *base);
/* Read, forgivingly: "#" lines and blank ones passed over; what the file
 * does not give comes from its base (base_values(base): "key=value;..."
 * of a built-in scheme, NULL: unknown; base "classic" if none given).
 * Unknown keys and bad values are passed over and named in `skipped`
 * ("key, key"). False (and why in `skipped`) if it holds no property
 * at all. title: the file's ("" if none). */
typedef const char *(*se_base_fn)(const char *base);
bool se_file_read(const char *text, se_base_fn base_values, se_values *out, char *title, size_t tn, char *skipped, size_t sn);
/* A base for a scheme written: "dark" for a dark face, else "classic". */
const char *se_base_for(const se_values *s);

#endif
