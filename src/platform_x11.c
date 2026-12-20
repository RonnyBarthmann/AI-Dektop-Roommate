/* platform_x11.c - X11 backend: ARGB overlay window with XShape input region.
 * Runs on X.org and on Wayland sessions through XWayland (KDE Plasma, GNOME). */
#include "platform.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/extensions/shape.h>
#include <sys/select.h>
#include <locale.h>
#include <dlfcn.h>

struct plat {
    Display *dpy;
    int      screen;
    Window   root, win;
    Visual  *visual;
    int      depth;
    Colormap cmap;
    bool     alpha;
    bool     compositor;
    int      w, h;
    int      ox, oy;                  /* surface origin on the root window */
    irect    work;
    plat_monitor mons[16];
    int      nmons;
    bool     wall;
    cairo_surface_t *surf;
    unsigned char   *pixels;
    XImage  *img;
    GC       gc;
    XIM      xim;
    XIC      xic;
    bool     focused;
    bool     override_redirect;
    irect    last_rects[64];
    int      last_nrects;
    bool     shape_ok;
    Atom     a_clip, a_utf8, a_prop, a_wm_delete, a_targets;
    char    *clip_cache;
    pev      pending[16];
    int      npending;
};

const char *plat_name(void) { return "x11"; }

static int x_error_handler(Display *d, XErrorEvent *e)
{
    char buf[128];
    XGetErrorText(d, e->error_code, buf, sizeof buf);
    LOGD("X error: %s (request %d)", buf, e->request_code);
    return 0;
}


/* ---------- monitors (libXrandr / libXinerama are loaded at runtime: no extra build dependency) ---------- */

typedef struct { Atom name; Bool primary; Bool automatic; int noutput; int x, y, width, height; int mwidth, mheight; XID *outputs; } xrr_monitor;
typedef struct { int screen_number; short x_org, y_org, width, height; } xin_screen;

static int cmp_mon(const void *a, const void *b)
{
    const plat_monitor *m = a, *n = b;
    if (m->x != n->x) return m->x - n->x;
    return m->y - n->y;
}

static int enum_monitors(Display *dpy, Window root, plat_monitor *out, int max)
{
    int n = 0;
    void *h = dlopen("libXrandr.so.2", RTLD_LAZY);
    if (h) {
        xrr_monitor *(*get)(Display *, Window, Bool, int *) = (xrr_monitor *(*)(Display *, Window, Bool, int *))dlsym(h, "XRRGetMonitors");
        void (*freem)(xrr_monitor *) = (void (*)(xrr_monitor *))dlsym(h, "XRRFreeMonitors");
        if (get && freem) {
            int cnt = 0;
            xrr_monitor *ms = get(dpy, root, True, &cnt);
            for (int i = 0; ms && i < cnt && n < max; i++) {
                if (ms[i].width <= 0 || ms[i].height <= 0) continue;
                char *an = ms[i].name ? XGetAtomName(dpy, ms[i].name) : NULL;
                snprintf(out[n].name, sizeof out[n].name, "%s", an ? an : "monitor");
                if (an) XFree(an);
                out[n].x = ms[i].x; out[n].y = ms[i].y; out[n].w = ms[i].width; out[n].h = ms[i].height;
                out[n].primary = ms[i].primary != 0;
                n++;
            }
            if (ms) freem(ms);
        }
        (void)h; /* keep loaded: Xlib holds extension hooks into it */
    }
    if (n == 0) {                                             /* old servers: Xinerama */
        void *hx = dlopen("libXinerama.so.1", RTLD_LAZY);
        if (hx) {
            Bool (*active)(Display *) = (Bool (*)(Display *))dlsym(hx, "XineramaIsActive");
            xin_screen *(*query)(Display *, int *) = (xin_screen *(*)(Display *, int *))dlsym(hx, "XineramaQueryScreens");
            if (active && query && active(dpy)) {
                int cnt = 0;
                xin_screen *sc = query(dpy, &cnt);
                for (int i = 0; sc && i < cnt && n < max; i++) {
                    snprintf(out[n].name, sizeof out[n].name, "screen%d", sc[i].screen_number);
                    out[n].x = sc[i].x_org; out[n].y = sc[i].y_org; out[n].w = sc[i].width; out[n].h = sc[i].height;
                    out[n].primary = false;
                    n++;
                }
                if (sc) XFree(sc);
            }
            (void)hx;
        }
    }
    qsort(out, (size_t)n, sizeof out[0], cmp_mon);
    return n;
}

int plat_list_monitors(plat_monitor *out, int max)
{
    Display *d = XOpenDisplay(NULL);
    if (!d) return 0;
    int n = enum_monitors(d, DefaultRootWindow(d), out, max);
    XCloseDisplay(d);
    return n;
}

/* chooses the area the overlay covers. Returns false when the spec was not understood. */
static bool pick_area(const plat_monitor *m, int n, const char *spec, int sw, int sh, irect *area, bool *wall)
{
    *wall = false;
    *area = (irect){ 0, 0, sw, sh };
    if (n == 0) return true;
    if (!spec[0] || str_ieq(spec, "primary") || str_ieq(spec, "main")) {
        int pi = 0;
        for (int i = 0; i < n; i++) if (m[i].primary) { pi = i; break; }
        if (!m[pi].primary) for (int i = 0; i < n; i++) if (m[i].x == 0 && m[i].y == 0) { pi = i; break; }
        *area = (irect){ m[pi].x, m[pi].y, m[pi].w, m[pi].h };
        return true;
    }
    if (str_ieq(spec, "all") || str_ieq(spec, "wall")) {
        int x0 = m[0].x, y0 = m[0].y, x1 = m[0].x + m[0].w, y1 = m[0].y + m[0].h;
        for (int i = 1; i < n; i++) {
            if (m[i].x < x0) x0 = m[i].x;
            if (m[i].y < y0) y0 = m[i].y;
            if (m[i].x + m[i].w > x1) x1 = m[i].x + m[i].w;
            if (m[i].y + m[i].h > y1) y1 = m[i].y + m[i].h;
        }
        *area = (irect){ x0, y0, x1 - x0, y1 - y0 };
        *wall = true;
        return true;
    }
    char *end;
    long idx = strtol(spec, &end, 10);
    if (*end == 0 && idx >= 1 && idx <= n) { const plat_monitor *q = &m[idx - 1]; *area = (irect){ q->x, q->y, q->w, q->h }; return true; }
    for (int i = 0; i < n; i++)
        if (str_ieq(spec, m[i].name)) { *area = (irect){ m[i].x, m[i].y, m[i].w, m[i].h }; return true; }
    return false;
}

static bool detect_compositor(plat *p)
{
    char name[32];
    snprintf(name, sizeof name, "_NET_WM_CM_S%d", p->screen);
    Atom a = XInternAtom(p->dpy, name, False);
    return XGetSelectionOwner(p->dpy, a) != None;
}

static irect irect_isect(irect a, irect b)
{
    int x0 = a.x > b.x ? a.x : b.x, y0 = a.y > b.y ? a.y : b.y;
    int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    return (irect){ x0, y0, x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0 };
}

/* usable area = overlay area minus panels. Uses _NET_WORKAREA (desktop wide) and, for a single monitor,
 * the struts that panels/docks reserve on exactly this monitor. Result is relative to the window. */
static void read_workarea(plat *p)
{
    irect area = { p->ox, p->oy, p->w, p->h };
    irect wa = area;
    Atom a = XInternAtom(p->dpy, "_NET_WORKAREA", True);
    if (a != None) {
        Atom type;
        int fmt;
        unsigned long n, after;
        unsigned char *data = NULL;
        if (XGetWindowProperty(p->dpy, p->root, a, 0, 4, False, XA_CARDINAL, &type, &fmt, &n, &after, &data) == Success && data) {
            if (n >= 4 && fmt == 32) {
                long *v = (long *)data;
                irect r = { (int)v[0], (int)v[1], (int)v[2], (int)v[3] };
                if (r.w > 100 && r.h > 100) wa = irect_isect(area, r);
            }
            XFree(data);
        }
    }
    int left = wa.x, top = wa.y, right = wa.x + wa.w, bottom = wa.y + wa.h;

    if (!p->wall) {
        int W = DisplayWidth(p->dpy, p->screen), H = DisplayHeight(p->dpy, p->screen);
        Atom cl = XInternAtom(p->dpy, "_NET_CLIENT_LIST", True);
        Atom sp = XInternAtom(p->dpy, "_NET_WM_STRUT_PARTIAL", True);
        Atom sf = XInternAtom(p->dpy, "_NET_WM_STRUT", True);
        if (cl != None) {
            Atom type;
            int fmt;
            unsigned long n, after;
            unsigned char *data = NULL;
            if (XGetWindowProperty(p->dpy, p->root, cl, 0, 1024, False, XA_WINDOW, &type, &fmt, &n, &after, &data) == Success && data) {
                Window *wins = (Window *)data;
                for (unsigned long i = 0; i < n; i++) {
                    long st[12] = { 0 };
                    bool have = false;
                    unsigned long cnt, aft;
                    unsigned char *d2 = NULL;
                    if (sp != None && XGetWindowProperty(p->dpy, wins[i], sp, 0, 12, False, XA_CARDINAL, &type, &fmt, &cnt, &aft, &d2) == Success && d2) {
                        if (cnt >= 12 && fmt == 32) { memcpy(st, d2, sizeof st); have = true; }
                        XFree(d2);
                        d2 = NULL;
                    }
                    if (!have && sf != None && XGetWindowProperty(p->dpy, wins[i], sf, 0, 4, False, XA_CARDINAL, &type, &fmt, &cnt, &aft, &d2) == Success && d2) {
                        if (cnt >= 4 && fmt == 32) {
                            memcpy(st, d2, 4 * sizeof(long));
                            st[5] = H; st[7] = H; st[9] = W; st[11] = W;      /* no ranges: whole edge */
                            have = true;
                        }
                        XFree(d2);
                    }
                    if (!have) continue;
                    /* st: left right top bottom, left_y0 left_y1 right_y0 right_y1 top_x0 top_x1 bottom_x0 bottom_x1 */
                    if (st[0] > 0 && st[5] >= area.y && st[4] < area.y + area.h && st[0] > area.x && st[0] < area.x + area.w && st[0] > left) left = (int)st[0];
                    if (st[1] > 0 && st[7] >= area.y && st[6] < area.y + area.h) { int e = W - (int)st[1]; if (e > area.x && e < area.x + area.w && e < right) right = e; }
                    if (st[2] > 0 && st[9] >= area.x && st[8] < area.x + area.w && st[2] > area.y && st[2] < area.y + area.h && st[2] > top) top = (int)st[2];
                    if (st[3] > 0 && st[11] >= area.x && st[10] < area.x + area.w) { int e = H - (int)st[3]; if (e > area.y && e < area.y + area.h && e < bottom) bottom = e; }
                }
                XFree(data);
            }
        }
    }
    irect r = { left, top, right - left, bottom - top };
    if (r.w < 200 || r.h < 200) r = area;                 /* implausible: ignore panels */
    p->work = (irect){ r.x - p->ox, r.y - p->oy, r.w, r.h };
}

static void set_atoms_prop(plat *p, Atom prop, const char **names, int n)
{
    Atom a[8];
    for (int i = 0; i < n && i < 8; i++) a[i] = XInternAtom(p->dpy, names[i], False);
    XChangeProperty(p->dpy, p->win, prop, XA_ATOM, 32, PropModeReplace, (unsigned char *)a, n);
}

plat *plat_create(const plat_opts *opts)
{
    setlocale(LC_ALL, "");
    setlocale(LC_NUMERIC, "C");          /* keep "0.8" instead of "0,8": numbers go into JSON */
    XSetLocaleModifiers("");
    plat *p = xcalloc(1, sizeof *p);
    p->dpy = XOpenDisplay(NULL);
    if (!p->dpy) { LOGE("cannot open X display (is DISPLAY set?)"); free(p); return NULL; }
    XSetErrorHandler(x_error_handler);
    p->screen = DefaultScreen(p->dpy);
    p->root = RootWindow(p->dpy, p->screen);
    p->w = DisplayWidth(p->dpy, p->screen);
    p->h = DisplayHeight(p->dpy, p->screen);
    p->ox = p->oy = 0;
    p->nmons = enum_monitors(p->dpy, p->root, p->mons, 16);
    {
        irect area;
        bool wall = false;
        if (!pick_area(p->mons, p->nmons, opts->screen, p->w, p->h, &area, &wall)) {
            LOGW("unknown --screen '%s' - using the primary monitor (see --screen list)", opts->screen);
            pick_area(p->mons, p->nmons, "", p->w, p->h, &area, &wall);
        }
        p->ox = area.x; p->oy = area.y; p->w = area.w; p->h = area.h;
        p->wall = wall;
        LOGI("overlay area: %dx%d at +%d+%d (%s, %d monitor%s found)", p->w, p->h, p->ox, p->oy,
             wall ? "all monitors" : "single monitor", p->nmons, p->nmons == 1 ? "" : "s");
    }

    int sev, ser;
    p->shape_ok = XShapeQueryExtension(p->dpy, &sev, &ser);
    if (!p->shape_ok) LOGW("X SHAPE extension missing - the overlay cannot be click-through");

    p->compositor = detect_compositor(p);

    XVisualInfo vi;
    p->alpha = false;
    if (!opts->force_opaque && XMatchVisualInfo(p->dpy, p->screen, 32, TrueColor, &vi)) {
        p->visual = vi.visual;
        p->depth = 32;
        p->alpha = true;
    } else {
        p->visual = DefaultVisual(p->dpy, p->screen);
        p->depth = DefaultDepth(p->dpy, p->screen);
        LOGW("no 32-bit ARGB visual available - the window will not be transparent");
    }
    if (p->alpha && !p->compositor)
        LOGW("no compositing manager detected - transparency may show black. On KDE/GNOME this should not happen.");

    p->cmap = XCreateColormap(p->dpy, p->root, p->visual, AllocNone);
    XSetWindowAttributes at;
    memset(&at, 0, sizeof at);
    at.colormap = p->cmap;
    at.border_pixel = 0;
    at.background_pixel = 0;
    at.override_redirect = opts->force_override ? True : False;
    at.event_mask = ExposureMask | PointerMotionMask | ButtonPressMask | ButtonReleaseMask |
                    KeyPressMask | KeyReleaseMask | LeaveWindowMask | EnterWindowMask | FocusChangeMask |
                    StructureNotifyMask | PropertyChangeMask;
    p->override_redirect = opts->force_override != 0;
    p->win = XCreateWindow(p->dpy, p->root, p->ox, p->oy, (unsigned)p->w, (unsigned)p->h, 0, p->depth, InputOutput,
                           p->visual, CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &at);

    XStoreName(p->dpy, p->win, "AI Desktop Roommate");
    XClassHint ch = { (char *)"ai-desktop-roommate", (char *)"AI-Desktop-Roommate" };
    XSetClassHint(p->dpy, p->win, &ch);
    XWMHints wmh;
    memset(&wmh, 0, sizeof wmh);
    wmh.flags = InputHint | StateHint;
    wmh.input = True;
    wmh.initial_state = NormalState;
    XSetWMHints(p->dpy, p->win, &wmh);
    XSizeHints sh;
    memset(&sh, 0, sizeof sh);
    sh.flags = PPosition | PSize | PMinSize | PMaxSize;
    sh.x = p->ox; sh.y = p->oy; sh.width = p->w; sh.height = p->h;
    sh.min_width = sh.max_width = p->w;
    sh.min_height = sh.max_height = p->h;
    XSetWMNormalHints(p->dpy, p->win, &sh);

    p->a_wm_delete = XInternAtom(p->dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(p->dpy, p->win, &p->a_wm_delete, 1);
    p->a_clip = XInternAtom(p->dpy, "CLIPBOARD", False);
    p->a_utf8 = XInternAtom(p->dpy, "UTF8_STRING", False);
    p->a_prop = XInternAtom(p->dpy, "ROOMMATE_PASTE", False);
    p->a_targets = XInternAtom(p->dpy, "TARGETS", False);

    if (!p->override_redirect) {
        /* no decorations */
        Atom motif = XInternAtom(p->dpy, "_MOTIF_WM_HINTS", False);
        long mh[5] = { 2, 0, 0, 0, 0 };
        XChangeProperty(p->dpy, p->win, motif, motif, 32, PropModeReplace, (unsigned char *)mh, 5);
        /* normal window type (so it can take keyboard focus), always on top, no taskbar entry, on every desktop */
        const char *types[] = { "_NET_WM_WINDOW_TYPE_NORMAL" };
        set_atoms_prop(p, XInternAtom(p->dpy, "_NET_WM_WINDOW_TYPE", False), types, 1);
        const char *states[] = { "_NET_WM_STATE_ABOVE", "_NET_WM_STATE_SKIP_TASKBAR", "_NET_WM_STATE_SKIP_PAGER", "_NET_WM_STATE_STICKY" };
        set_atoms_prop(p, XInternAtom(p->dpy, "_NET_WM_STATE", False), states, 4);
        long desk = (long)0xFFFFFFFF;
        XChangeProperty(p->dpy, p->win, XInternAtom(p->dpy, "_NET_WM_DESKTOP", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&desk, 1);
    }

    /* start fully click-through: empty input region */
    if (p->shape_ok) XShapeCombineRectangles(p->dpy, p->win, ShapeInput, 0, 0, NULL, 0, ShapeSet, 0);

    XMapRaised(p->dpy, p->win);
    XMoveResizeWindow(p->dpy, p->win, p->ox, p->oy, (unsigned)p->w, (unsigned)p->h);

    /* backing store: a cairo image surface we blit with XPutImage */
    p->surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, p->w, p->h);
    p->pixels = cairo_image_surface_get_data(p->surf);
    int stride = cairo_image_surface_get_stride(p->surf);
    p->img = XCreateImage(p->dpy, p->visual, (unsigned)p->depth, ZPixmap, 0, (char *)p->pixels, (unsigned)p->w, (unsigned)p->h, 32, stride);
    p->gc = XCreateGC(p->dpy, p->win, 0, NULL);

    p->xim = XOpenIM(p->dpy, NULL, NULL, NULL);
    if (p->xim) {
        p->xic = XCreateIC(p->xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, p->win, XNFocusWindow, p->win, NULL);
    }
    if (!p->xic) LOGW("no X input method - typing is limited to Latin-1");

    read_workarea(p);
    XFlush(p->dpy);
    LOGI("x11 overlay %dx%d, depth %d, alpha=%d, compositor=%d, mode=%s", p->w, p->h, p->depth, p->alpha, p->compositor,
         p->override_redirect ? "override-redirect" : "managed");
    return p;
}

void plat_destroy(plat *p)
{
    if (!p) return;
    if (p->xic) XDestroyIC(p->xic);
    if (p->xim) XCloseIM(p->xim);
    if (p->img) { p->img->data = NULL; XDestroyImage(p->img); }
    if (p->gc) XFreeGC(p->dpy, p->gc);
    if (p->surf) cairo_surface_destroy(p->surf);
    if (p->win) XDestroyWindow(p->dpy, p->win);
    if (p->cmap) XFreeColormap(p->dpy, p->cmap);
    XCloseDisplay(p->dpy);
    free(p->clip_cache);
    free(p);
}

void plat_surface_size(const plat *p, int *w, int *h) { *w = p->w; *h = p->h; }
void plat_workarea(const plat *p, irect *r) { *r = p->work; }
bool plat_has_alpha(const plat *p) { return p->alpha; }
bool plat_has_compositor(const plat *p) { return p->compositor; }
cairo_surface_t *plat_surface(plat *p) { return p->surf; }
bool plat_has_focus(const plat *p) { return p->focused; }

void plat_present(plat *p, irect d)
{
    int x0 = clampi(d.x, 0, p->w), y0 = clampi(d.y, 0, p->h);
    int x1 = clampi(d.x + d.w, 0, p->w), y1 = clampi(d.y + d.h, 0, p->h);
    if (x1 <= x0 || y1 <= y0) return;
    cairo_surface_flush(p->surf);
    XPutImage(p->dpy, p->win, p->gc, p->img, x0, y0, x0, y0, (unsigned)(x1 - x0), (unsigned)(y1 - y0));
    XFlush(p->dpy);
}

void plat_set_input_rects(plat *p, const irect *r, int n)
{
    if (!p->shape_ok) return;
    if (n > 64) n = 64;
    if (n == p->last_nrects && (n == 0 || memcmp(r, p->last_rects, (size_t)n * sizeof(irect)) == 0)) return;
    XRectangle xr[64];
    for (int i = 0; i < n; i++) {
        int x0 = clampi(r[i].x, 0, p->w), y0 = clampi(r[i].y, 0, p->h);
        int x1 = clampi(r[i].x + r[i].w, 0, p->w), y1 = clampi(r[i].y + r[i].h, 0, p->h);
        xr[i].x = (short)x0; xr[i].y = (short)y0;
        xr[i].width = (unsigned short)(x1 - x0); xr[i].height = (unsigned short)(y1 - y0);
    }
    XShapeCombineRectangles(p->dpy, p->win, ShapeInput, 0, 0, xr, n, ShapeSet, 0);
    memcpy(p->last_rects, r, (size_t)n * sizeof(irect));
    p->last_nrects = n;
}

bool plat_pointer(plat *p, int *x, int *y, int *buttons)
{
    Window rw, cw;
    int rx, ry, wx, wy;
    unsigned mask;
    if (!XQueryPointer(p->dpy, p->root, &rw, &cw, &rx, &ry, &wx, &wy, &mask)) return false;
    *x = rx - p->ox;
    *y = ry - p->oy;
    if (buttons) *buttons = (int)((mask & Button1Mask ? 1 : 0) | (mask & Button2Mask ? 2 : 0) | (mask & Button3Mask ? 4 : 0));
    return true;
}

void plat_focus(plat *p, bool want)
{
    if (want) {
        if (p->override_redirect) XSetInputFocus(p->dpy, p->win, RevertToParent, CurrentTime);
        else {
            /* ask the window manager to activate us */
            XEvent e;
            memset(&e, 0, sizeof e);
            e.xclient.type = ClientMessage;
            e.xclient.window = p->win;
            e.xclient.message_type = XInternAtom(p->dpy, "_NET_ACTIVE_WINDOW", False);
            e.xclient.format = 32;
            e.xclient.data.l[0] = 1;
            e.xclient.data.l[1] = CurrentTime;
            XSendEvent(p->dpy, p->root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
            XSetInputFocus(p->dpy, p->win, RevertToParent, CurrentTime);
        }
        if (p->xic) XSetICFocus(p->xic);
    } else {
        if (p->xic) XUnsetICFocus(p->xic);
        if (p->focused) XSetInputFocus(p->dpy, PointerRoot, RevertToPointerRoot, CurrentTime);
    }
    XFlush(p->dpy);
}

const char *plat_clipboard_get(plat *p)
{
    Window owner = XGetSelectionOwner(p->dpy, p->a_clip);
    if (owner == None) return NULL;
    XConvertSelection(p->dpy, p->a_clip, p->a_utf8, p->a_prop, p->win, CurrentTime);
    XFlush(p->dpy);
    /* wait briefly for SelectionNotify */
    for (int i = 0; i < 60; i++) {
        XEvent e;
        if (XCheckTypedWindowEvent(p->dpy, p->win, SelectionNotify, &e)) {
            if (e.xselection.property == None) return NULL;
            Atom type;
            int fmt;
            unsigned long n, after;
            unsigned char *data = NULL;
            if (XGetWindowProperty(p->dpy, p->win, p->a_prop, 0, 65536, True, AnyPropertyType, &type, &fmt, &n, &after, &data) == Success && data) {
                free(p->clip_cache);
                p->clip_cache = xstrdup((const char *)data);
                XFree(data);
                return p->clip_cache;
            }
            return NULL;
        }
        sleep_ms(5);
    }
    return NULL;
}

static int mods_of(unsigned state)
{
    return ((state & ShiftMask) ? 1 : 0) | ((state & ControlMask) ? 2 : 0) | ((state & Mod1Mask) ? 4 : 0);
}

static int key_of(KeySym ks)
{
    switch (ks) {
    case XK_Return: case XK_KP_Enter: return PKEY_ENTER;
    case XK_Escape: return PKEY_ESCAPE;
    case XK_BackSpace: return PKEY_BACKSPACE;
    case XK_Delete: return PKEY_DELETE;
    case XK_Left: return PKEY_LEFT;
    case XK_Right: return PKEY_RIGHT;
    case XK_Home: return PKEY_HOME;
    case XK_End: return PKEY_END;
    case XK_Up: return PKEY_UP;
    case XK_Down: return PKEY_DOWN;
    }
    return PKEY_NONE;
}

static bool translate(plat *p, XEvent *e, pev *out)
{
    memset(out, 0, sizeof *out);
    switch (e->type) {
    case MotionNotify:
        out->type = PEV_MOVE; out->x = e->xmotion.x; out->y = e->xmotion.y; out->mods = mods_of(e->xmotion.state);
        return true;
    case ButtonPress:
        out->x = e->xbutton.x; out->y = e->xbutton.y; out->mods = mods_of(e->xbutton.state);
        if (e->xbutton.button == 4) { out->type = PEV_SCROLL; out->button = 1; return true; }
        if (e->xbutton.button == 5) { out->type = PEV_SCROLL; out->button = -1; return true; }
        out->type = PEV_DOWN; out->button = (int)e->xbutton.button;
        return true;
    case ButtonRelease:
        if (e->xbutton.button > 3) return false;
        out->type = PEV_UP; out->button = (int)e->xbutton.button; out->x = e->xbutton.x; out->y = e->xbutton.y;
        return true;
    case LeaveNotify:
        out->type = PEV_LEAVE; out->x = e->xcrossing.x; out->y = e->xcrossing.y;
        return true;
    case FocusIn:
        p->focused = true;
        if (p->xic) XSetICFocus(p->xic);
        return false;
    case FocusOut:
        p->focused = false;
        out->type = PEV_FOCUS_LOST;
        return true;
    case ClientMessage:
        if ((Atom)e->xclient.data.l[0] == p->a_wm_delete) { out->type = PEV_QUIT; return true; }
        return false;
    case KeyPress: {
        char buf[64];
        KeySym ks = NoSymbol;
        int n;
        Status st = 0;
        out->mods = mods_of(e->xkey.state);
        if (p->xic) n = Xutf8LookupString(p->xic, &e->xkey, buf, (int)sizeof buf - 1, &ks, &st);
        else { n = XLookupString(&e->xkey, buf, (int)sizeof buf - 1, &ks, NULL); }
        if (n < 0) n = 0;
        buf[n] = 0;
        if (ks == NoSymbol) ks = XLookupKeysym(&e->xkey, 0);
        int k = key_of(ks);
        if ((out->mods & 2) && (ks == XK_v || ks == XK_V)) { out->type = PEV_KEY; out->key = PKEY_PASTE; return true; }
        if (k != PKEY_NONE) { out->type = PEV_KEY; out->key = k; return true; }
        if (n > 0 && !(out->mods & 2) && (unsigned char)buf[0] >= 0x20 && (unsigned char)buf[0] != 0x7f) {
            out->type = PEV_TEXT;
            str_copy(out->text, sizeof out->text, buf);
            return true;
        }
        return false;
    }
    case SelectionRequest: {                        /* we never own the clipboard; refuse politely */
        XSelectionEvent r;
        memset(&r, 0, sizeof r);
        r.type = SelectionNotify;
        r.requestor = e->xselectionrequest.requestor;
        r.selection = e->xselectionrequest.selection;
        r.target = e->xselectionrequest.target;
        r.property = None;
        r.time = e->xselectionrequest.time;
        XSendEvent(p->dpy, r.requestor, False, 0, (XEvent *)&r);
        return false;
    }
    default: return false;
    }
}

bool plat_poll(plat *p, pev *ev, int timeout_ms)
{
    for (;;) {
        while (XPending(p->dpy)) {
            XEvent e;
            XNextEvent(p->dpy, &e);
            if (XFilterEvent(&e, None)) continue;
            if (translate(p, &e, ev)) return true;
        }
        if (timeout_ms <= 0) return false;
        int fd = ConnectionNumber(p->dpy);
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(fd, &rf);
        struct timeval tv = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };
        int r = select(fd + 1, &rf, NULL, NULL, &tv);
        if (r <= 0) return false;
        timeout_ms = 0;                              /* drain what arrived, then return */
    }
}

int plat_surface_monitors(const plat *p, plat_monitor *out, int max)
{
    int n = 0;
    for (int i = 0; i < p->nmons && n < max; i++) {
        const plat_monitor *m = &p->mons[i];
        if (m->x + m->w <= p->ox || m->x >= p->ox + p->w || m->y + m->h <= p->oy || m->y >= p->oy + p->h) continue;
        out[n] = *m;
        out[n].x -= p->ox;
        out[n].y -= p->oy;
        n++;
    }
    if (n == 0 && max > 0) { snprintf(out[0].name, sizeof out[0].name, "screen"); out[0].x = out[0].y = 0; out[0].w = p->w; out[0].h = p->h; out[0].primary = true; n = 1; }
    return n;
}
