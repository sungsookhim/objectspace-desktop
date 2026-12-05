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

#endif
