/* platform.h - window system abstraction (X11 now; a Windows backend can implement the same API).
 * The platform owns one borderless, always-on-top, per-pixel-transparent window covering the
 * work area. Only regions given to plat_set_input_rects() receive mouse input - everything else
 * is click-through, so windows underneath stay usable. */
#ifndef PLATFORM_H
#define PLATFORM_H

#include "common.h"
#include <cairo.h>

typedef enum {
    PEV_NONE,
    PEV_MOVE,        /* x,y: pointer moved over one of our input regions */
    PEV_DOWN,        /* button pressed (button 1..3) */
    PEV_UP,
    PEV_SCROLL,      /* button = +1 / -1 */
    PEV_KEY,         /* key = PKEY_*, or text for printable input */
    PEV_TEXT,        /* UTF-8 text typed */
    PEV_LEAVE,       /* pointer left our regions */
    PEV_FOCUS_LOST,
    PEV_QUIT
} pev_type;

enum { PKEY_NONE, PKEY_ENTER, PKEY_ESCAPE, PKEY_BACKSPACE, PKEY_DELETE, PKEY_LEFT, PKEY_RIGHT,
       PKEY_HOME, PKEY_END, PKEY_UP, PKEY_DOWN, PKEY_PASTE };

typedef struct {
    pev_type type;
    int      x, y;
    int      button;
    int      key;
    int      mods;          /* bit0 shift, bit1 ctrl, bit2 alt */
    char     text[64];
} pev;

typedef struct {
    int   force_override;   /* use override-redirect (no window manager involvement) */
    int   force_opaque;     /* no ARGB visual (debug) */
    char  screen[40];       /* "" / "primary": primary monitor, "all" / "wall": span all monitors,
                               "1".."n": monitor number (as printed by --screen list), or a monitor name (e.g. DP-1) */
} plat_opts;

typedef struct {
    char  name[32];
    int   x, y, w, h;       /* global desktop coordinates (or surface-relative for plat_surface_monitors) */
    bool  primary;
} plat_monitor;

/* enumerates the monitors without creating a window; returns the count (0 if unknown) */
int  plat_list_monitors(plat_monitor *out, int max);

typedef struct plat plat;

plat       *plat_create(const plat_opts *opts);
/* monitors that lie inside the drawing surface, coordinates relative to the surface */
int  plat_surface_monitors(const plat *p, plat_monitor *out, int max);
void        plat_destroy(plat *p);
const char *plat_name(void);
/* size/position of the drawing surface (screen pixel coordinates == surface coordinates) */
void        plat_surface_size(const plat *p, int *w, int *h);
/* usable desktop area (excluding panels/taskbars) inside the surface */
void        plat_workarea(const plat *p, irect *r);
bool        plat_has_alpha(const plat *p);
bool        plat_has_compositor(const plat *p);
/* the surface the application draws into (ARGB32, premultiplied) */
cairo_surface_t *plat_surface(plat *p);
/* push a region of the surface to the screen */
void        plat_present(plat *p, irect dirty);
/* limit mouse input to these rectangles (surface coordinates); everything else is click-through */
void        plat_set_input_rects(plat *p, const irect *r, int n);
/* wait up to timeout_ms for an event; returns false on timeout */
bool        plat_poll(plat *p, pev *ev, int timeout_ms);
/* global pointer position (works even when the pointer is over other windows) */
bool        plat_pointer(plat *p, int *x, int *y, int *buttons);
/* request keyboard focus (needed for the text field) and release it again */
void        plat_focus(plat *p, bool want);
bool        plat_has_focus(const plat *p);
/* clipboard text (UTF-8) - returned buffer is static, may be NULL */
const char *plat_clipboard_get(plat *p);

#endif
