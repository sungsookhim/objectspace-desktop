/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * libwpsui: the Objectspace widget set (gui-design.md: Toolkit, Widget set).
 *
 * Our own drawing with Cairo, HarfBuzz and FreeType on Wayland. One thread
 * (the UI thread) owns everything here; other threads hand results over
 * with ui_app_post(). Drawing is by damage: a surface redraws only what
 * changed, and scrolling moves pixels already drawn (ui_damage.h).
 *
 * Coordinates are logical pixels (doubles, but widgets keep them whole so
 * moves are exact at any integer scale).
 */
#ifndef OSD_UI_H
#define OSD_UI_H

#include <cairo.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { double x, y, w, h; } ui_rect;
typedef struct { double r, g, b, a; } ui_color;

static inline bool ui_rect_has(ui_rect r, double x, double y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}
static inline bool ui_rect_meets(ui_rect a, ui_rect b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

/* ---------------------------------------------------------------- scheme */

/* Colours, fonts and metrics (an object in the GUI; here a struct). The
 * appearance settings of gui-design.md are fields: corner radius 0, title
 * bar buttons always visible, visible sizing border, no shadows. */
typedef struct {
    const char *name;
    ui_color face, light, shadow, dark, text, disabled_text;
    ui_color title_active, title_inactive, title_text, title_text_inactive;
    ui_color client_bg, alt_row, selection, selection_text, cursor;
    ui_color menu_bg, menu_text, menu_hilite, menu_hilite_text;
    ui_color placeholder;
    ui_color shadow_text;      /* titles of shadows */
    /* (0.4 refactor: colours that were fixed in the code, now the scheme's) */
    ui_color desktop;          /* the desktop with no picture (OS/2's teal) */
    ui_color desktop_title, desktop_shadow_title;   /* icon titles on a picture */
    ui_color tooltip_bg, tooltip_text;
    ui_color urgent_bg, urgent_text;   /* urgent notifications and messages */
    /* (0.4 step 7) TheBar and the Launcher: their face and text
     * (not given: the window face's and text's), the meters' colours */
    ui_color bar, bar_text;
    ui_color meter_cpu, meter_memory, meter_disk, meter_network;
    double font_px;
    double border, title_h, button_w, button_h;
#define UI_SCHEME_TEXT_MAX 96
    char font_dialogs[UI_SCHEME_TEXT_MAX];   /* (0.4 step 8) the Dialogs font, "" the interface font */
    double corner_radius;      /* 0: square (the default) */
    bool buttons_on_hover;     /* false: always visible (the default) */
    int shadows;               /* 0 off (the default), 1 subtle, 2 strong */
    int translucency;          /* 0 off (the default), 1 title bars, 2 menus */
    bool title_mirrored;       /* buttons on the left, system menu on the right */
    int frame_style;           /* (0.9) ui_frame_style: the scheme's, or the System's for all */
    int title_buttons;         /* (0.11) ui_title_buttons: the glyphs in the title bar's buttons */
} ui_scheme;

/* The title bar's buttons' glyphs (0.11), each scheme's: Warp 4's (a dot,
 * a window, an X), little windows, arrows, thin lines, heavy strokes. The
 * button round them is the frame style's (a beveled square, a round one). */
typedef enum {
    UI_BUTTONS_WARP4, UI_BUTTONS_WINDOWS, UI_BUTTONS_ARROWS, UI_BUTTONS_THIN, UI_BUTTONS_HEAVY, UI_BUTTONS_COUNT
} ui_title_buttons;
const char *ui_title_buttons_name(int set);
int ui_title_buttons_of(const char *name);   /* -1: unknown */

/* Frame styles (0.9, v0.9-design.md 1): how frames and controls' edges are
 * drawn. Raised is Warp 4's 3D box, as before 0.9. */
typedef enum {
    UI_STYLE_RAISED, UI_STYLE_ETCHED, UI_STYLE_RIDGE, UI_STYLE_DOUBLE, UI_STYLE_FLAT,
    UI_STYLE_PIPE, UI_STYLE_SLIM_PIPE, UI_STYLE_COUNT
} ui_frame_style;
/* Its name ("raised", ..., "slim pipe"), and the style of a name (-1: unknown). */
const char *ui_frame_style_name(int style);
int ui_frame_style_of(const char *name);
/* The frame's corner radius as drawn now (the style's, or the System's). */
double ui_frame_radius(void);
/* True for the styles drawn without 3D bevels (Flat, Pipe, Slim pipe). */
bool ui_style_flat(void);

extern ui_scheme ui_scheme_now;
/* Schemes as objects (object-properties-design.md 2.3): a scheme defined
 * from another ("classic" if base is NULL or unknown) and "key=value" pairs
 * separated by ";" (colours "#rrggbb", sizes numbers; the keys are the
 * fields' names: face, text, title_active, desktop, ...). Defining a name
 * again replaces it; ui_scheme_use then finds it (case aside). */
bool ui_scheme_define(const char *name, const char *base, const char *settings);
/* Every key of a scheme as "key=value;...", or NULL if unknown. Caller frees. */
char *ui_scheme_describe(const char *name);

/* Switch the colours to a scheme ("classic", "dark", "high contrast"),
 * keeping the window options; false if unknown. */
bool ui_scheme_use(const char *name);
/* A window option, as the System object names them: corner_radius,
 * buttons (always, on hover), border (visible, thin, none), shadows (off,
 * subtle, strong), translucency (off, title bars, menus), title_layout
 * (normal, mirrored, compact), frame_style (the scheme's, or a style's
 * name for all). False if unknown. */
bool ui_scheme_set_option(const char *key, const char *value);
/* The frame border: "visible" (4 px), "thin" (1 px) or "none". */
void ui_scheme_set_border(const char *mode);
/* "classic" (default), "dark"; OSD_UI_SCHEME, OSD_UI_CORNER_RADIUS and
 * OSD_UI_BUTTONS=hover override until the scheme objects exist (G3). */
void ui_scheme_init(void);
void ui_set_color(cairo_t *cr, ui_color c);

/* ------------------------------------------------------------------ text */

typedef int ui_font;
enum { UI_FONT_REGULAR, UI_FONT_BOLD,      /* the interface font; others by name: */
       UI_FONT_DIALOG = -2, UI_FONT_DIALOG_BOLD = -3 };   /* the Dialogs font (ui_set_dialog_font) */

void ui_text_init(void);
/* The interface font: a fontconfig family and a size in pixels (GNOME's,
 * G3); every string is shaped again. */
void ui_text_set_font(const char *family, double px);
const char *ui_text_family(void);
double ui_text_width(ui_font f, const char *s);
/* Draw at a baseline, cut with "..." beyond max_w (0: no limit). Shaped
 * runs are cached, so redrawing the same strings costs little. */
double ui_text_draw(cairo_t *cr, ui_font f, double x, double baseline, const char *s, double max_w);
double ui_text_ascent(void);    /* for centring text in a row */
/* A font by OS/2's Font Palette name, "12.Helvetica" (points, family,
 * then " Bold", " Italic"); "" or one that cannot be loaded: the
 * interface font. Loaded once; kept across interface-font changes. */
ui_font ui_font_named(const char *spec);
void ui_menu_set_font(ui_font f);          /* all menus */
void ui_frame_set_title_font(ui_font f);   /* all title bars Objectspace draws */
bool ui_font_valid(const char *spec);
/* The Dialogs font (notebooks, dialogs, Find, the window list, the
 * palettes): a Font Palette name, "" the interface font. */
void ui_set_dialog_font(const char *spec);
bool ui_dialog_font_is_set(void);
bool ui_font_is_interface(ui_font f);
/* A font from the Font Palette dropped on a notebook, a dialog or another
 * dialog window (Find, the window list, the palettes): fn sets the
 * Dialogs font (the shell: the scheme's). A window's ops can take such
 * drops with these two as its drag_motion and drop. */
void ui_set_font_drop(void (*fn)(const char *spec, unsigned mods));
void ui_font_dropped(const char *spec, unsigned mods);
struct ui_surface;
uint32_t ui_font_drag_motion(struct ui_surface *s, double x, double y, const char *const *mimes, size_t n,
                             uint32_t src_actions, unsigned mods, const char **mime);
uint32_t ui_font_drop(struct ui_surface *s, double x, double y, const char *mime, const char *data, size_t len,
                      uint32_t action, uint32_t start_action, unsigned mods);   /* the interface font (the Dialogs font when not set) */
/* Dialogs' sizes, made for a 13-pixel font: rows this much taller, widths
 * this many times wider (0 and 1 at it). */
double ui_dialog_grow(void);
double ui_dialog_wider(void);
/* GNOME's text scaling factor: named fonts' sizes times it. */
void ui_text_set_scale(double scale);
double ui_text_scale(void);
/* A name's family and style ("Noto Sans SemiBold": "Noto Sans",
 * "SemiBold"; "Sans Bold": "Sans", bold); has: is there such a family
 * (style NULL) or such a style of it. */
bool ui_font_split(const char *name, bool (*has)(const char *family, const char *style),
                   char *fam, size_t fn, char *style, size_t sn, bool *bold, bool *italic);
/* A family's styles from fontconfig, by weight; returns how many. */
size_t ui_font_styles(const char *family, char (*out)[64], size_t max);
double ui_font_ascent(ui_font f);
double ui_font_px(ui_font f);
double ui_font_line_h(ui_font f);   /* a line of it */
double ui_text_caret_x(ui_font f, const char *s, size_t at);   /* x before byte `at` */
size_t ui_text_hit(ui_font f, const char *s, double x);        /* byte nearest to x */

/* --------------------------------------------------------------- drawing */

void ui_bevel(cairo_t *cr, ui_rect r, bool raised);
/* (0.9 step 5) Controls drawn in the frame style: a push button (marked:
 * the default one), a field's sunken box (client_bg), a check box. */
void ui_draw_button(cairo_t *cr, ui_rect r, bool down, bool marked);
void ui_draw_sunken(cairo_t *cr, ui_rect r);
void ui_draw_check(cairo_t *cr, ui_rect box, bool on);
/* (0.9 step 6) The rubber band, a menu source's outline: translucent selection colour, a solid edge. */
void ui_draw_marquee(cairo_t *cr, ui_rect r, double fill_alpha);
/* (0.9 step 6) A notebook's parts in the frame style: a group box (OS/2's
 * etched line, its title in the line; rounded in the Pipes), a tab (on:
 * the shown one, open at its foot), the page. */
void ui_draw_group(cairo_t *cr, ui_rect r, const char *title);
void ui_draw_tab(cairo_t *cr, ui_rect r, bool on);
void ui_draw_page(cairo_t *cr, ui_rect r);
/* A message's kind as an icon (UI_DIALOG_INFO..ERROR), size px square. */
void ui_draw_message_icon(cairo_t *cr, double x, double y, double size, int kind);
void ui_fill(cairo_t *cr, ui_rect r, ui_color c);

/* ------------------------------------------------------------- app, input */

typedef struct ui_app ui_app;
typedef struct ui_surface ui_surface;

enum { UI_BTN1 = 1, UI_BTN2 = 2, UI_BTN3 = 3 };   /* OS/2 numbering: 2 is the right button */
enum { UI_MOD_SHIFT = 1, UI_MOD_CTRL = 2, UI_MOD_ALT = 4 };
typedef enum { UI_PRESS, UI_RELEASE, UI_MOTION, UI_ENTER, UI_LEAVE, UI_WHEEL } ui_ptr_kind;

typedef struct {
    ui_ptr_kind kind;
    double x, y;              /* surface coordinates */
    int button;               /* UI_BTN1.. for press and release */
    int clicks;               /* 1, or 2 for a double click */
    double wheel;             /* logical pixels, + is down */
    unsigned mods;
    uint32_t serial;
    unsigned held;            /* the buttons held besides this one (bit 1 << UI_BTN1, ...) */
} ui_pointer_event;

typedef struct {
    uint32_t sym;             /* xkb keysym */
    char utf8[8];
    unsigned mods;
    bool repeat;
    /* Alt pressed and released alone (nothing else pressed or clicked
     * meanwhile): sent on the release, sym the Alt key's (a menu bar's
     * keyboard way in, as other systems' Alt; Alt+F4 and Alt with a
     * click are no tap). */
    bool alt_tap;
} ui_key_event;

/* Mouse mappings, as on OS/2's Mouse object (ui_mouse.c; <config>/mouse.conf).
 * Every mouse action in the GUI goes through these. */
typedef enum {
    UI_ACT_SELECT, UI_ACT_OPEN, UI_ACT_POPUP, UI_ACT_EDIT_TITLE, UI_ACT_DRAG, UI_ACT_WINDOW_LIST, UI_ACT_COUNT
} ui_mouse_action;
typedef struct { int button; unsigned mods; int clicks; int with; } ui_chord;   /* clicks: 1, or 2 for a double click; with: a second button (both held: either one pressed with the other down) */
typedef struct {
    ui_chord act[UI_ACT_COUNT];
    bool left_handed;          /* buttons 1 and 2 swapped */
    int double_click_ms;
    double wheel_speed;        /* lines per wheel step */
    /* What a drop does, by the keys held at it (OS/2: none moves, Ctrl
     * copies, Ctrl+Shift makes a shadow; Alt asks with a menu) */
    unsigned copy_mods, shadow_mods, ask_mods;
} ui_mouse_config;
/* What a drop with these keys held does: 0 move, 1 copy, 2 shadow, -1 ask. */
int ui_mouse_drop_how(unsigned mods);
/* One mouse setting by name (an action's chord, left_handed,
 * double_click_ms, wheel_speed, copy/shadow/drop_menu keys), as from the Mouse object; false when the
 * value cannot be used. */
bool ui_mouse_set(const char *key, const char *value);
extern ui_mouse_config ui_mouse;
void ui_mouse_load(void);
bool ui_mouse_parse_chord(const char *s, ui_chord *out);
bool ui_mouse_is(ui_mouse_action a, const ui_pointer_event *e);
int ui_mouse_button(ui_mouse_action a);

ui_app *ui_app_new(void);
void ui_app_run(ui_app *a);            /* until ui_app_quit or no windows remain */
void ui_app_quit(ui_app *a);
/* File descriptors watched by the main loop (UI thread). */
void ui_app_watch_fd(ui_app *a, int fd, short events, void (*fn)(void *arg, int fd, short revents), void *arg);
void ui_app_unwatch_fd(ui_app *a, int fd);
/* Write without blocking, then close fd (a drag's data to a pipe). */
void ui_app_write_async(ui_app *a, int fd, const char *data, size_t len);

/* Drag and drop (ui_dnd.c), with Wayland's actions. */
enum { UI_DND_COPY = 1, UI_DND_MOVE = 2, UI_DND_ASK = 4 };
typedef void (*ui_drag_send_fn)(void *ctx, const char *mime, int fd);   /* write the data, then close */
typedef void (*ui_drag_end_fn)(void *ctx, bool dropped, uint32_t action);
bool ui_drag_start(ui_surface *origin, uint32_t serial, const char *const *mimes, size_t n, uint32_t actions,
                   cairo_surface_t *icon, int icon_scale, ui_drag_send_fn send, ui_drag_end_fn end, void *ctx);

/* Run fn(arg) on the UI thread, from any thread. */
void ui_app_post(ui_app *a, void (*fn)(void *), void *arg);
int ui_app_scale_override(void);       /* OSD_UI_SCALE, or 0 */
double ui_now_ms(void);
/* The serial of the last input event (for a menu or popup opened by a key). */
uint32_t ui_app_input_serial(ui_app *a);

/* --------------------------------------------------------------- surfaces */

/* What a surface's owner implements. */
typedef struct {
    /* Draw everything that meets `clip` (logical). The cairo context is
     * already clipped to the damaged area. */
    void (*draw)(ui_surface *s, cairo_t *cr, ui_rect clip);
    void (*pointer)(ui_surface *s, const ui_pointer_event *e);
    void (*key)(ui_surface *s, const ui_key_event *e);
    void (*resized)(ui_surface *s, double w, double h);
    void (*focus)(ui_surface *s, bool on);
    /* A popup the compositor closed (click elsewhere). */
    void (*dismissed)(ui_surface *s);
    void (*close)(ui_surface *s);       /* a window's close request */
    /* Drag and drop onto this surface: which action a drop at (x, y) would
     * take (UI_DND_*, 0 to refuse) and which offered type it would read. */
    uint32_t (*drag_motion)(ui_surface *s, double x, double y, const char *const *mimes, size_t n,
                            uint32_t src_actions, unsigned mods, const char **mime);
    void (*drag_leave)(ui_surface *s);
    /* `start_action` is what the compositor chose when the drag began:
     * keys pressed during a drag reach only the compositor (GNOME), so a
     * change of its choice is the only sign of them. */
    /* Returns what it did, for the source: UI_DND_MOVE, UI_DND_COPY (a
     * copy, a shadow, or a choice still to be made in a menu), or 0 for
     * nothing (the drop is cancelled). */
    uint32_t (*drop)(ui_surface *s, double x, double y, const char *mime, const char *data, size_t len,
                     uint32_t action, uint32_t start_action, unsigned mods);
    /* Each frame, before drawing (animations, benchmarks). */
    void (*frame)(ui_surface *s, double now_ms);
} ui_surface_ops;

ui_surface *ui_window_new(ui_app *a, const ui_surface_ops *ops, void *data, const char *app_id, double w, double h);
void ui_app_restyle(ui_app *a);   /* every window laid out at its size again, and drawn */
void ui_window_set_title(ui_surface *s, const char *title);
const char *ui_window_title(ui_surface *s);
/* No frame at all, the client area the whole window (the desktop). */
void ui_window_set_frameless(ui_surface *s, bool on);
/* The window sets its own size (the compositor takes it on the next
 * frame); fixed: the user cannot resize it (min = max). */
void ui_window_set_size(ui_surface *s, double w, double h, bool fixed);
void ui_window_set_maximized(ui_surface *s);
void ui_window_move(ui_surface *s, uint32_t serial);
void ui_window_resize(ui_surface *s, uint32_t serial, unsigned edges);   /* xdg resize edges */
void ui_window_minimize(ui_surface *s);
void ui_window_toggle_maximize(ui_surface *s);
bool ui_window_maximized(ui_surface *s);
bool ui_window_active(ui_surface *s);
/* Bring a window forward, in answer to the user's latest click or key
 * (Wayland lets a program do so only then: xdg-activation). */
void ui_window_activate(ui_surface *s);
/* An xdg-activation token for a program this one starts (its window then
 * comes to the front); fn gets it, or NULL (none to be had). */
void ui_activation_token(ui_app *a, void (*fn)(void *ctx, const char *token), void *ctx);

/* A popup at (x, y) of `parent`, `w` x `h`, grabbing input. */
ui_surface *ui_popup_new(ui_app *a, ui_surface *parent, const ui_surface_ops *ops, void *data,
                         ui_rect anchor, double w, double h, uint32_t serial);

/* The same, opening above the anchor (a Launcher drawer). */
ui_surface *ui_popup_new_above(ui_app *a, ui_surface *parent, const ui_surface_ops *ops, void *data,
                               ui_rect anchor, double w, double h, uint32_t serial);
/* The same, beside the anchor, out to the left or the right (a vertical
 * Launcher's drawers). */
ui_surface *ui_popup_new_beside(ui_app *a, ui_surface *parent, const ui_surface_ops *ops, void *data,
                                ui_rect anchor, double w, double h, uint32_t serial, bool left);
/* A popup's new size, placed again by the compositor. */
void ui_popup_set_size(ui_surface *s, double w, double h);

void ui_surface_destroy(ui_surface *s);
void *ui_surface_data(ui_surface *s);
ui_app *ui_surface_app(ui_surface *s);
double ui_surface_width(ui_surface *s);
double ui_surface_height(ui_surface *s);
int ui_surface_scale(ui_surface *s);

/* Deliver an event as if it came from the seat (self-tests). */
void ui_surface_send_key(ui_surface *s, const ui_key_event *e);

/* Damage: redraw `r` at the next frame. */
void ui_surface_damage(ui_surface *s, ui_rect r);
void ui_surface_damage_all(ui_surface *s);
/* The contents of `area` moved up by dy (logical, whole pixels); the
 * uncovered strip is damaged. */
void ui_surface_scroll(ui_surface *s, ui_rect area, double dy);
/* Keep drawing every frame even without damage (benchmarks). */
void ui_surface_set_continuous(ui_surface *s, bool on);

/* Scroll layers: an area of a surface showing a window of tall content,
 * scrolled without moving pixels (ui_layer.c). Content coordinates: x as
 * on the surface, y from the top of the content. Needs wl_subcompositor
 * and wp_viewporter; ui_layer_new returns NULL without them. */
typedef struct ui_layer ui_layer;
typedef void (*ui_layer_draw_fn)(void *ctx, cairo_t *cr, ui_rect clip);
ui_layer *ui_layer_new(ui_surface *s, ui_layer_draw_fn draw, void *ctx);
void ui_layer_free(ui_layer *l);
void ui_layer_set_area(ui_layer *l, ui_rect area);      /* whole logical pixels */
void ui_layer_set_offset(ui_layer *l, double y);        /* content y at the area's top */
void ui_layer_damage(ui_layer *l, ui_rect content);
void ui_layer_damage_all(ui_layer *l);

/* Check drawing by damage against a full redraw: rebuild what the
 * compositor shows (the last buffer, with any layer's visible slice placed
 * on it) and compare it with the whole window drawn afresh. Returns the
 * number of differing pixels, or SIZE_MAX when there is a change not yet
 * drawn (nothing to compare). With `png_prefix`, mismatches are saved as
 * <prefix>-shown.png and <prefix>-expected.png. */
size_t ui_surface_verify(ui_surface *s, const char *png_prefix);
/* Save the buffer last given to the compositor (with any shadow margin
 * and transparency) as a PNG (self-tests). False if there is none yet. */
bool ui_surface_snapshot(ui_surface *s, const char *png);
/* Self-tests: a drop on it, as from a drag (its drag_motion, then drop). */
uint32_t ui_surface_test_drop(ui_surface *s, double x, double y, const char *mime, const char *data, unsigned mods);

/* Per-frame statistics (for benchmarks). */
typedef struct { double draw_ms, move_ms, interval_ms, drawn_fraction; bool full; } ui_frame_stat;
void ui_surface_stats(ui_surface *s, const ui_frame_stat **stats, size_t *n);

/* ------------------------------------------------------------------ frame */

/* The window frame (title bar, buttons, sizing border), drawn by the
 * window's owner inside its draw callback with these helpers. */
typedef enum { UI_HIT_NONE, UI_HIT_CLIENT, UI_HIT_TITLE, UI_HIT_SYSMENU, UI_HIT_MIN, UI_HIT_MAX, UI_HIT_CLOSE, UI_HIT_BORDER } ui_hit;
/* A frame apart from any surface (ui_framepaint.c): what the toolkit's
 * windows use, and what osd-compositor draws around other programs'. */
typedef struct {
    double w, h;               /* the whole window, frame included */
    bool frameless, maximized, activated, pointer_inside;
    ui_hit hover, pressed;     /* the part under the pointer, the button held */
    bool own_title_font;       /* its title in title_font, not all title bars' */
    ui_font title_font;
    bool own_title_color;      /* its active title bar in title_color, not the scheme's */
    ui_color title_color;
    cairo_surface_t *icon;     /* (0.9) its own icon in the system menu's button (NULL: drawn) */
    bool close_only;           /* (0.9) a dialog's: no minimize or maximize button */
} ui_frame_geom;
ui_rect ui_frame_geom_client(const ui_frame_geom *g);
ui_hit ui_frame_geom_hit(const ui_frame_geom *g, double x, double y);
ui_rect ui_frame_geom_button(const ui_frame_geom *g, int which);   /* 0 system menu, 1 min, 2 max, 3 close */
void ui_frame_geom_draw(const ui_frame_geom *g, cairo_t *cr, ui_rect clip, const char *title);

ui_rect ui_frame_client(ui_surface *s);              /* inside the frame */
void ui_frame_draw(ui_surface *s, cairo_t *cr, ui_rect clip, const char *title);
ui_hit ui_frame_hit(ui_surface *s, double x, double y);
/* Standard handling of frame clicks; returns true if it used the event. */
bool ui_frame_pointer(ui_surface *s, const ui_pointer_event *e);
void ui_frame_damage(ui_surface *s);                 /* title bar, e.g. on focus change */
/* One window's title font (a folder's, from the Font Palette); `own`
 * false: all title bars' again. */
void ui_window_set_title_font(ui_surface *s, bool own, ui_font f);
/* One window's active title bar colour (a folder's, from the Colour
 * Palette); NULL: the scheme's again. Inactive, it is the scheme's. */
void ui_window_set_title_color(ui_surface *s, const ui_color *c);
/* (0.9) One window's own icon, shown in its system menu's button, as
 * OS/2's title bars did (a reference is kept); NULL: the drawn button. */
/* (0.9 step 5) A dialog's frame: the system menu's and the close button only. */
void ui_window_set_close_only(ui_surface *s, bool on);
void ui_window_set_icon(ui_surface *s, cairo_surface_t *icon);
void ui_frame_system_menu(ui_surface *s, uint32_t serial);

/* ------------------------------------------------------------------ menus */

typedef struct ui_menu_item {
    int64_t id;
    char *label;               /* "-" is a separator */
    bool enabled, checked;
    struct ui_menu_item *items;
    size_t nitems;
} ui_menu_item;

typedef void (*ui_menu_fn)(void *arg, int64_t id);   /* id -1: closed with no choice */

/* Pop up a menu at (x, y) of `parent`. `items` is copied. */
void ui_menu_popup(ui_surface *parent, const ui_menu_item *items, size_t n, double x, double y, uint32_t serial,
                   ui_menu_fn fn, void *arg);
void ui_menu_items_free(ui_menu_item *items, size_t n);
/* A menu's looks and geometry (ui_menupaint.c), shared with the
 * compositor's system menu: items, the room left for icons (0: none),
 * the icon set's small size, and what draws an item's icon. */
typedef struct {
    const ui_menu_item *items;
    size_t n;
    double room, icon_small;
    bool (*icon)(void *arg, const ui_menu_item *it, cairo_t *cr, double x, double y, double size);
    void *arg;
} ui_menu_look;
double ui_menu_look_item_h(const ui_menu_look *l);
double ui_menu_look_item_y(const ui_menu_look *l, size_t i);
int ui_menu_look_item_at(const ui_menu_look *l, double w, double x, double y);   /* -1: none, a separator */
void ui_menu_look_size(const ui_menu_look *l, double *w, double *h);
void ui_menu_look_draw(cairo_t *cr, const ui_menu_look *l, double w, double h, int hot);
ui_font ui_menu_font(void);
/* The same, with an object's icon left of each label for which icon_fn
 * fills `item` (a ui_item) and returns true (TheBar's lists); a cascade's item
 * is asked by its id too. Drawn as ui_draw_item_icon draws it. */
void ui_menu_popup_icons(ui_surface *parent, const ui_menu_item *items, size_t n, double x, double y, uint32_t serial,
                         ui_menu_fn fn, void *arg, bool (*icon_fn)(void *arg, int64_t id, void *item));
/* The next menu, and its cascades, open beside their anchors out to the
 * left (a cascade from a Launcher drawer on the left). */
void ui_menu_next_left(void);
/* The next menu opened belongs to a menu bar (`bar`: its area on the
 * window that opens it): Left and Right at its top level close it and
 * call fn(ctx, -1 or +1) (the neighbouring menu); a press on the bar is
 * not taken as a press outside the menu: it goes on to the window, which
 * opens another title's menu or keeps this one. */
void ui_menu_next_sideways(void (*fn)(void *ctx, int dir), void *ctx, ui_rect bar);
bool ui_menu_is_open(void);
void ui_menu_close_all(void);   /* the open menus, unchosen */
/* Called with the surface of every button press in this program, first
 * (a pop-up of its own closes when another of its windows is clicked:
 * the compositor closes it only for other programs' windows). */
extern void (*ui_press_hook)(ui_surface *s);

/* ---------------------------------------------------------------- entries */

/* A one-line text entry: draws into a rectangle; the owner routes keys and
 * pointer events to it and redraws on anything but UI_ENTRY_NONE. */
typedef struct ui_entry ui_entry;
typedef enum { UI_ENTRY_NONE, UI_ENTRY_REDRAW, UI_ENTRY_CHANGED, UI_ENTRY_COMMIT, UI_ENTRY_CANCEL } ui_entry_result;
ui_entry *ui_entry_new(const char *text);   /* in the Dialogs font */
void ui_entry_set_font(ui_entry *e, ui_font f);
void ui_entry_free(ui_entry *e);
const char *ui_entry_text(ui_entry *e);
void ui_entry_set_text(ui_entry *e, const char *text);
void ui_entry_select_all(ui_entry *e);
size_t ui_entry_cursor(ui_entry *e);         /* a byte offset */
/* Text an input method is composing (NULL: none), drawn at the cursor;
 * cursor: bytes into it. */
void ui_entry_set_preedit(ui_entry *e, const char *text, int cursor);
const char *ui_entry_preedit(ui_entry *e);
extern void (*ui_entry_free_hook)(ui_entry *e);   /* the toolkit's, for input methods */
/* Input methods (CJK and others, through the compositor): the entry being
 * typed in on surface s, at r (surface coordinates: the input method's
 * candidate window goes by it), or NULL when none is. An entry's owner
 * calls it when the entry gets or loses the keyboard, and again when it
 * moves; committed text then arrives as key events (sym 0, utf8 the
 * character). */
void ui_text_input_focus(ui_surface *s, ui_entry *e, ui_rect r);
/* ---------------------------------------------------------- accessibility */

/* Screen readers (G4; AT-SPI, ui_a11y.c): each window, and in it the
 * element that has the keyboard, as the owner describes it. The toolkit
 * does this itself for containers (the item with the cursor), menus and
 * dialogs; owners of other controls call ui_a11y_focus as the focus moves
 * among them. */
typedef enum {
    UI_ROLE_NONE, UI_ROLE_LIST_ITEM, UI_ROLE_TREE_ITEM, UI_ROLE_ENTRY, UI_ROLE_BUTTON, UI_ROLE_CHECK_BOX,
    UI_ROLE_COMBO_BOX, UI_ROLE_MENU_ITEM, UI_ROLE_PAGE_TAB, UI_ROLE_SPIN_BUTTON, UI_ROLE_ICON,
    /* windows */
    UI_ROLE_FRAME, UI_ROLE_DIALOG, UI_ROLE_MENU, UI_ROLE_DESKTOP, UI_ROLE_TOOL_BAR,
} ui_role;
typedef struct {
    ui_role role;
    const char *name;          /* what is read first: a title, a label */
    const char *description;   /* then: the kind of object, a hint */
    const char *text;          /* an entry's text (NULL: none) */
    bool checked, selected, expandable, expanded, disabled;
    int index, count;          /* "3 of 10" (count 0: not in a set) */
    ui_rect at;                /* where, in the window */
} ui_a11y_info;
/* The element of window s with the keyboard (NULL: none); copied. */
void ui_a11y_focus(ui_surface *s, const ui_a11y_info *info);
/* A window's role (default: frame) and description (e.g. a dialog's message). */
void ui_a11y_window(ui_surface *s, ui_role role, const char *description);

/* Self-tests: as if the input method had sent these (then done). */
void ui_text_input_inject(ui_app *a, const char *commit, const char *preedit);
void ui_entry_select_stem(ui_entry *e);     /* up to the last dot: a file's name without extension */
void ui_entry_draw(ui_entry *e, cairo_t *cr, ui_rect r, bool focused);
ui_entry_result ui_entry_key(ui_entry *e, const ui_key_event *k);
ui_entry_result ui_entry_pointer(ui_entry *e, const ui_pointer_event *p, ui_rect r);

/* The clipboard (the system's: every program's). Text copied (offered to
 * them all), and the last text there is (NULL: none yet). */
void ui_clipboard_set(const char *text);
const char *ui_clipboard_text(void);

/* -------------------------------------------------------------- notebooks */

/* Settings notebooks, as in Warp 4 (ui_notebook.c). Built from pages of
 * typed fields; `set` is called as each change is made. */
/* UI_FIELD_ICON: value.text is a PNG's path ("": the kind's icon). Its
 * owner's `set` gets value.text "" for Default, the path of an image
 * dropped on it (to be made into an icon), or NULL when Choose... was
 * pressed; the notebook shows the new icon when ui_notebook_update says. */
/* UI_FIELD_INFO: value.text shown, not changed (a drive's size, ...). */
/* UI_FIELD_FILE: value.text is a path, typed, dropped on it, or from
 * Browse...: its owner's `set` gets value.text NULL for Browse... (then
 * ui_notebook_set_value with the path chosen). choices[0], if any, says
 * what it takes ("image", "audio"): ui_notebook_field_hint. A sound's
 * ("audio") has Play too: `set` gets value.checked true and its text, to
 * play it, not to store it. */
/* UI_FIELD_COLOR: value.text "#rrggbb", shown as a swatch beside it; a
 * colour dragged from the Colour Palette (UI_MIME_COLOR) dropped on it
 * sets it. Empty, `preview` ("#rrggbb") is the colour used then: the
 * swatch shows it, marked "default". A file field's `preview`: a PNG
 * shown small beside its path (a picture's). */
#define UI_MIME_COLOR "application/x-objectspace-color"   /* "#rrggbb" */
/* A text field whose key ends in "font" takes a font dragged from the Font
 * Palette (UI_MIME_FONT, "12.Helvetica") as if typed; dropped anywhere else
 * on a notebook, the Dialogs font's drop (ui_set_font_drop). */
#define UI_MIME_FONT "application/x-objectspace-font"
/* UI_FIELD_CANVAS: a picture its owner draws, across the page (no
 * label), `canvas->height` tall; a press in it, and the motion and the
 * release after while held, go to its `pointer`, keys while it has the
 * focus to its `key` (each true: draw it again). The Screens object's
 * arrangement. */
typedef enum { UI_FIELD_TEXT, UI_FIELD_CHECKBOX, UI_FIELD_NUMBER, UI_FIELD_CHOICE, UI_FIELD_ICON, UI_FIELD_INFO,
               UI_FIELD_FILE, UI_FIELD_COLOR, UI_FIELD_CANVAS } ui_field_kind;
typedef struct ui_canvas {
    double height;
    void (*draw)(void *ctx, cairo_t *cr, ui_rect r, bool focused);
    bool (*pointer)(void *ctx, const ui_pointer_event *e, ui_rect r);
    bool (*key)(void *ctx, const ui_key_event *e);
    const char *description;   /* what it is, for screen readers */
    void *ctx;
} ui_canvas;
typedef struct { char *text; int64_t number; bool checked; } ui_value;   /* choice: number is the index */
typedef struct {
    const char *key, *label;
    ui_field_kind kind;
    ui_value value;
    const char *const *choices;
    size_t nchoices;
    bool own;                  /* the object's own value: Default removes it */
    const char *from;          /* an inherited value's source ("Folder default"), shown by the label */
    const char *preview;       /* a colour field's default colour, a file field's picture (above) */
    const ui_canvas *canvas;   /* UI_FIELD_CANVAS: its picture (kept by its owner while the notebook is open) */
    const char *group;         /* (0.9) the group box it is in (fields after each other with one name), or NULL */
} ui_field_desc;
typedef struct { const char *title; const ui_field_desc *fields; size_t nfields; } ui_page_desc;
typedef struct ui_notebook ui_notebook;
typedef void (*ui_notebook_set_fn)(void *ctx, const char *key, ui_field_kind kind, const ui_value *v);
typedef void (*ui_notebook_close_fn)(void *ctx);
ui_notebook *ui_notebook_open(ui_app *a, const char *title, const ui_page_desc *pages, size_t n,
                              ui_notebook_set_fn set, ui_notebook_close_fn closed, void *ctx);
void ui_notebook_update(ui_notebook *nb, const ui_page_desc *pages, size_t n);
/* ... its information lines only (UI_FIELD_INFO): what is typed in the others kept. */
void ui_notebook_update_info(ui_notebook *nb, const ui_page_desc *pages, size_t n);
void ui_notebook_set_status(ui_notebook *nb, const char *msg);
void ui_notebook_redraw(ui_notebook *nb);   /* (a canvas changed by its owner) */
void ui_notebook_close(ui_notebook *nb);
ui_surface *ui_notebook_surface(ui_notebook *nb);
void ui_notebook_show_page(ui_notebook *nb, size_t page);
size_t ui_notebook_page(ui_notebook *nb);     /* the page shown */
size_t ui_notebook_page_count(ui_notebook *nb);
/* Self-tests: whether the shown page's labels and controls fit in it
 * (nothing cut, nothing past its edges); why not, in `why`. */
bool ui_notebook_page_fits(ui_notebook *nb, char *why, size_t n);
/* A text, file or colour field's new value, applied (Browse...'s choice). */
bool ui_notebook_set_value(ui_notebook *nb, const char *key, const char *text);
const char *ui_notebook_field_text(ui_notebook *nb, const char *key);   /* the value shown (text, information) */
const char *ui_notebook_field_hint(ui_notebook *nb, const char *key);   /* a file field's choices[0], or "" */
/* Self-tests: the field's page shown, and its middle (a drop's place). */
bool ui_notebook_field_spot(ui_notebook *nb, const char *key, double *x, double *y);
/* Default (object-properties-design.md 2.2): `fn` gets the keys of the
 * shown page's fields with values of their own, to remove them; Default is
 * enabled when there are any. */
void ui_notebook_on_default(ui_notebook *nb, void (*fn)(void *ctx, const char *const *keys, size_t n));
/* A fourth button (e.g. "Class..."): `fn` gets where it is, to open a menu there. */
void ui_notebook_set_extra(ui_notebook *nb, const char *label,
                           void (*fn)(void *ctx, ui_surface *s, double x, double y, uint32_t serial));
/* "#rrggbb" (or "rrggbb", "#rgb") as 0..1 colour parts; false if not one. */
bool ui_parse_color(const char *t, double rgb[3]);

typedef enum { UI_KIND_FILE, UI_KIND_FOLDER, UI_KIND_PROGRAM, UI_KIND_LINK, UI_KIND_OTHER } ui_kind;

/* ---------------------------------------------------------- action events */

/* Every user action is a named event (gui-design.md: Every action is an
 * event). The toolkit names what it handles itself (window.minimize,
 * window.maximize, window.restore, menu.open, menu.select); the
 * application names the rest and receives them all through one hook. */
typedef void (*ui_action_fn)(const char *name, ui_surface *s, ui_rect at);
void ui_set_action_hook(ui_action_fn fn);
void ui_action(const char *name, ui_surface *s, ui_rect at);

/* ---------------------------------------------------------------- dialogs */

/* A message and a row of buttons; fn gets the chosen button's index
 * (Escape and the close button choose the last one). (0.9 step 5, the
 * owner's OS/2 layout) The kind's icon at the left; the message's first
 * paragraph (to a newline, else its first sentence) in bold, the rest
 * below it; the buttons centred, all as wide as the widest; each button,
 * field and check box a mnemonic (Alt+letter; "~" before a letter
 * chooses it, else one is picked; Cancel and a lone button have none). */
typedef struct ui_dialog ui_dialog;
enum { UI_DIALOG_AUTO = -1, UI_DIALOG_PLAIN, UI_DIALOG_INFO, UI_DIALOG_QUESTION, UI_DIALOG_WARNING, UI_DIALOG_ERROR };
/* The Edit Colour dialog (0.11, was the Colour Palette's): hue and
 * saturation, brightness, #rrggbb. done(ctx, "#rrggbb") on OK, done(ctx,
 * NULL) when cancelled or closed. One at a time: opening it again for
 * another gives up the first (its done told NULL). */
typedef void (*ui_color_edit_fn)(void *ctx, const char *hex);
void ui_color_edit(ui_app *a, const char *title, const char *hex, ui_color_edit_fn done, void *ctx);
bool ui_color_edit_is_open(void);
/* (self-tests) a click in the square (0..1 across, down); the brightness
 * (0..1); what it shows; typed into its field; OK; a picture of it */
bool ui_color_edit_pick(double x, double y);
bool ui_color_edit_bright(double v);
const char *ui_color_edit_hex(void);
bool ui_color_edit_type(const char *hex);
bool ui_color_edit_ok(void);
bool ui_color_edit_snapshot(const char *png);

typedef void (*ui_dialog_fn)(void *ctx, int choice);
ui_dialog *ui_dialog_open(ui_app *a, const char *title, const char *message, const char *const *buttons, size_t n,
                          int default_button, ui_dialog_fn fn, void *ctx);
/* With a text field (secret: a passphrase, shown as dots); its text is
 * ui_dialog_text(d), read in fn (it is wiped after). */
ui_dialog *ui_dialog_open_entry(ui_app *a, const char *title, const char *message, bool secret, const char *const *buttons,
                                size_t n, int default_button, ui_dialog_fn fn, void *ctx);
const char *ui_dialog_text(ui_dialog *d);
void ui_dialog_set_text(ui_dialog *d, const char *text);   /* the field's text, selected */
void ui_dialog_set_text_end(ui_dialog *d, const char *text);   /* ... the cursor after it (a start to type on: "smb://") */
ui_surface *ui_dialog_surface(ui_dialog *d);
/* As if the button were pressed (a time run out: the Screens object's
 * "keep this?"); the message changed (as many lines as it had, or fewer). */
void ui_dialog_choose(ui_dialog *d, int choice);
/* (0.9 step 9) Buttons (bit i: button i) that tell fn and leave the dialog
 * open (Find next); closed by another button, Escape or its owner
 * (ui_dialog_close: fn told -1). */
void ui_dialog_keep_open(ui_dialog *d, unsigned buttons);
void ui_dialog_close(ui_dialog *d);
void ui_dialog_set_message(ui_dialog *d, const char *message);
void ui_dialog_key(ui_dialog *d, const ui_key_event *e);   /* as if typed (self-tests) */
/* (0.9 step 5) Its kind (default AUTO: a question with several buttons or
 * a field, else information); a long text (a server's words) behind a
 * Details disclosure, selectable and copied with Ctrl+C. */
void ui_dialog_set_kind(ui_dialog *d, int kind);
void ui_dialog_set_details(ui_dialog *d, const char *text);
/* Forms: labelled fields and check boxes, in order, below the message
 * (an entry dialog's own field is field 0); their index returned. */
int ui_dialog_add_field(ui_dialog *d, const char *label, const char *text, bool secret);
int ui_dialog_add_check(ui_dialog *d, const char *label, bool on);
const char *ui_dialog_field(ui_dialog *d, int i);
bool ui_dialog_checked(ui_dialog *d, int i);
void ui_dialog_focus_field(ui_dialog *d, int i);
int ui_dialog_kind(ui_dialog *d);
const char *ui_dialog_message(ui_dialog *d);
char ui_dialog_mnemonic(ui_dialog *d, int button);   /* its letter, 0: none */
bool ui_dialog_fits(ui_dialog *d);   /* self-tests: every text inside its place */

/* An object kind's icon (the GUI's own, until icon objects). */
void ui_draw_kind_icon(cairo_t *cr, ui_kind k, double x, double y, double size);

/* ------------------------------------------------------------- containers */


typedef struct {
    bool loaded;               /* false: draw a placeholder */
    bool detailed;             /* size and date known */
    ui_kind kind;
    const char *title, *name;  /* valid until the next call */
    int64_t size, mtime;
    bool shadow;               /* a shadow of another object: drawn as one */
    bool link;                 /* a plain file-system link: drawn as what it points to, with a link mark */
    bool is_template;          /* a template: drawn on a pad of paper (OS/2) */
    bool in_use;               /* in-use emphasis (OS/2): a folder with a window open (drawn open), or a file open in a program */
    cairo_surface_t *image;    /* its own icon (an app's), drawn instead of the kind's; NULL: the kind's */
    bool open_icon;            /* in use, and image is its open icon: drawn without the in-use emphasis, */
    bool hatch_open;           /* ... or with it behind, as without one (Hatched while open) */
    /* Tree view only. */
    int depth;
    bool expandable, expanded;
    bool last_child;           /* no sibling below it (for the joining lines) */
    uint32_t open_levels;      /* bit d: the ancestor at depth d has siblings below */
} ui_item;

/* An object's icon, drawn as a folder draws it (in-use, template, link
 * and shadow marks included), anywhere: the Launcher, drawers. */
void ui_draw_item_icon(cairo_t *cr, const ui_item *it, double x, double y, double size);

typedef struct ui_container ui_container;

typedef struct {
    size_t (*count)(void *ctx);
    void (*item)(void *ctx, size_t i, ui_item *out);
    /* Items first..last are on screen (fetch them). */
    void (*visible)(void *ctx, size_t first, size_t last);
    void (*activate)(void *ctx, size_t i);
    /* Button 2 click: on item i, or on the background (i == SIZE_MAX). */
    void (*menu)(void *ctx, size_t i, double x, double y, uint32_t serial);
    /* In-place rename finished with a new name (NULL: not supported). */
    void (*rename)(void *ctx, size_t i, const char *name);
    /* Tree view: expand or collapse item i (expand: true). */
    void (*expand)(void *ctx, size_t i, bool expand);
    /* The drag button was pressed on item i and moved: start a drag. */
    void (*drag)(void *ctx, size_t i, uint32_t serial);
    /* Icon view with icons placed anywhere (as in OS/2); NULL: a grid that
     * flows with the window. Coordinates are the list's: (0, 0) is the
     * top left of the folder's contents. */
    void (*item_pos)(void *ctx, size_t i, double *x, double *y);
    size_t (*items_in)(void *ctx, ui_rect r, size_t *out, size_t max);   /* items whose cells meet r */
    void (*content_size)(void *ctx, double *w, double *h);
    /* Whole titles (ui_container_set_whole_titles): item i's cell height
     * (ui_icon_cell_height of its title); NULL: a cell's. */
    double (*item_h)(void *ctx, size_t i);
    /* The free layout: item i's cell width; NULL: a cell's. */
    double (*item_w)(void *ctx, size_t i);
} ui_container_src;

/* An icon set (v0.4-design 3): the icon views' and desktop's size, the
 * Launcher's and folder trees' (middle), menus', the Details view's and
 * title bars' (small); an icon view's cell from the large size (titles
 * below, two lines). Logical pixels: a scale of 2 asks for twice. */
typedef struct { int large, middle, small; double cell_w, cell_h; } ui_icon_set;
typedef enum { UI_ICONS_SMALL, UI_ICONS_DEFAULT, UI_ICONS_LARGE } ui_icon_size;
ui_icon_set ui_icon_set_of(ui_icon_size which);
/* "Small", "Default", "Large" (the property's choices); else Default. */
ui_icon_size ui_icon_size_named(const char *name);
/* The System's set (menus, title bars, the Launcher, every folder with
 * none of its own); Default at first. */
const ui_icon_set *ui_icons(void);
void ui_set_icons(ui_icon_size which);
#define UI_CELL_W (ui_icons()->cell_w)   /* the System's set's cell */
#define UI_CELL_H (ui_icons()->cell_h)

/* UI_VIEW_LIST: rows of a small icon and the title, no headings nor
 * indent, a folder marked with an arrow at the right (a Column view's
 * column, 0.6 step 4). */
typedef enum { UI_VIEW_ICON, UI_VIEW_DETAILS, UI_VIEW_TREE, UI_VIEW_LIST } ui_view;

ui_container *ui_container_new(ui_surface *s, const ui_container_src *src, void *ctx, ui_view view);
/* Icon view with icons placed anywhere: every title shown whole, under
 * its icon, in a cell as tall as it needs (OS/2's; v0.3-design 5); off:
 * two lines, the whole title over the neighbours when selected. */
void ui_container_set_whole_titles(ui_container *c, bool on);
/* The height of an icon's cell with its whole title (at least UI_CELL_H),
 * in the interface font or another. */
double ui_icon_cell_height(const char *title);
double ui_icon_cell_height_font(ui_font font, const char *title);
double ui_icon_cell_height_set(ui_font font, const ui_icon_set *set, const char *title);
/* The free layout's: a cell as wide as its title needs (between the icon
 * and a margin, and four icons), and its height at a width. */
double ui_icon_cell_width(ui_font font, const ui_icon_set *set, const char *title);
double ui_icon_gap(const ui_icon_set *set);
double ui_icon_cell_height_w(ui_font font, const ui_icon_set *set, const char *title, double width);
double ui_icon_cell_height_free(ui_font font, const ui_icon_set *set, const char *title, double width, int max_lines);
/* Its icons' set (a folder's own); the System's until set. */
void ui_container_set_icon_set(ui_container *c, const ui_icon_set *set);
const ui_icon_set *ui_container_icon_set(ui_container *c);
/* The items' titles in this font (a folder's, from the Font Palette). */
void ui_container_set_font(ui_container *c, ui_font f);
/* Its icons' titles in this colour (a folder's Title colour; NULL: the
 * scheme's), selected ones aside. */
void ui_container_set_title_color(ui_container *c, const ui_color *col);
void ui_container_free(ui_container *c);
void ui_container_layout(ui_container *c, ui_rect r);
/* Details view: the title of the second column ("Name"), e.g. "Folder"; a
 * string that lives as long as the container. */
void ui_container_set_name_head(ui_container *c, const char *title);
void ui_container_draw(ui_container *c, cairo_t *cr, ui_rect clip);
bool ui_container_pointer(ui_container *c, const ui_pointer_event *e);
bool ui_container_key(ui_container *c, const ui_key_event *e);
/* Forget what was typed (type-ahead), as a pause does. */
void ui_container_typeahead_reset(ui_container *c);
bool ui_container_typing(ui_container *c);   /* a name being typed (type-ahead, within its second) */
void ui_container_set_view(ui_container *c, ui_view v);
ui_view ui_container_view(ui_container *c);
/* Whether it has the keyboard (its cursor is drawn); a new one has. */
void ui_container_set_focused(ui_container *c, bool on);
/* The model changed: items first..last (or the count). */
void ui_container_changed(ui_container *c, size_t first, size_t last);
void ui_container_count_changed(ui_container *c);
void ui_container_scroll_by(ui_container *c, double dy);
void ui_container_scroll_to_fraction(ui_container *c, double f);
double ui_container_scroll_y(ui_container *c);   /* how far down (logical pixels) */
/* A box over the list that stays put as it scrolls (a floating search
 * field): `r` in window coordinates, drawn by `draw` in them (draw NULL:
 * none); damaged again with ui_container_overlay_damage. */
void ui_container_set_overlay(ui_container *c, ui_rect r, ui_layer_draw_fn draw, void *ctx);
/* Its rows on a layer of their own (the default), or on the window (lists side by side). */
void ui_container_set_layered(ui_container *c, bool on);
void ui_container_overlay_damage(ui_container *c);
size_t ui_container_selected_count(ui_container *c);
bool ui_container_is_selected(ui_container *c, size_t i);
void ui_container_select_none(ui_container *c);
/* Draw `fn` behind the items instead of the plain background (content
 * coordinates, as for scroll layers); titles then get a shadow, for
 * reading on a picture (the desktop). NULL: back to the plain one. */
void ui_container_set_backdrop(ui_container *c, ui_layer_draw_fn fn, void *ctx);
/* A folder window's background (its Background page): drawn behind the
 * items in content coordinates (it scrolls with them); `picture`: titles
 * get the backdrop's light text, to read on anything. NULL: the scheme's. */
void ui_container_set_background(ui_container *c, ui_layer_draw_fn fn, void *ctx, bool picture);
/* The list's area: where the items are seen (window coordinates). */
ui_rect ui_container_list_rect(ui_container *c);
/* Details view (v0.3-design 4): columns 1 Title, 2 Real name, 3 Type,
 * 4 Size, 5 Last write. `shown`: bits 1 real name, 2 type, 4 size, 8 last
 * write (the title always); widths[0..5] dragged ones (0, or NULL: as
 * they fit). The sort's column shows an arrow. A heading clicked: clicked
 * (col); an edge dragged: resized(widths). */
void ui_container_set_columns(ui_container *c, unsigned shown, const double *widths);
void ui_container_set_sort_mark(ui_container *c, int col, bool desc);
void ui_container_set_head_fns(ui_container *c, void (*clicked)(void *ctx, int col), void (*resized)(void *ctx, const double *widths),
                               void *ctx);
/* (Drawing then goes straight to the window, with no scroll layer: a
 * layer covering a whole surface stops its frame callbacks in Mutter.) */
void ui_container_select(ui_container *c, size_t i);
size_t ui_container_cursor(ui_container *c);          /* SIZE_MAX: none */
void ui_container_set_cursor(ui_container *c, size_t i);
/* The whole model was replaced (same scroll position): redraw all. */
void ui_container_reset(ui_container *c);
/* In-place rename of item i (F2 or Alt+click start it too). */
void ui_container_begin_rename(ui_container *c, size_t i);
bool ui_container_renaming(ui_container *c);
/* Drops: the item under (x, y) (SIZE_MAX: the background), and the target
 * emphasis on one item (SIZE_MAX: on the background, i.e. none). */
size_t ui_container_item_at(ui_container *c, double x, double y);
/* Surface point to list coordinates (icon view placement), and where the
 * drag that is starting was grabbed. */
void ui_container_to_list(ui_container *c, double x, double y, double *lx, double *ly);
void ui_container_drag_origin(ui_container *c, double *x, double *y);
/* The free layout changed (positions, arrangement): redraw everything. */
void ui_container_layout_changed(ui_container *c);
double ui_container_list_width(ui_container *c);
void ui_container_set_drop_target(ui_container *c, size_t i);
size_t ui_container_rename_item(ui_container *c);           /* SIZE_MAX: none */
/* Start editing item i's title (as F2 does). */
void ui_container_begin_rename(ui_container *c, size_t i);
/* After ui_container_reset: the item being renamed is now at i, or gone
 * (SIZE_MAX cancels the rename). */
void ui_container_rename_moved(ui_container *c, size_t i);

#endif
