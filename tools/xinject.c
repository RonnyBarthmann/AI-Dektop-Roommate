/* xinject - sends synthetic pointer / key events to the roommate window (testing only, needs no XTEST)
 *   xinject move X Y | down B X Y | up B X Y | key KEYSYM [shift]            */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Window find(Display *d, Window w)
{
    char *name = NULL;
    if (XFetchName(d, w, &name) && name) { int ok = strcmp(name, "AI Desktop Roommate") == 0; XFree(name); if (ok) return w; }
    Window r, p, *kids; unsigned n;
    if (!XQueryTree(d, w, &r, &p, &kids, &n)) return 0;
    Window res = 0;
    for (unsigned i = 0; i < n && !res; i++) res = find(d, kids[i]);
    if (kids) XFree(kids);
    return res;
}

int main(int argc, char **argv)
{
    Display *d = XOpenDisplay(NULL);
    if (!d || argc < 2) return 1;
    Window w = find(d, DefaultRootWindow(d));
    if (!w) { fprintf(stderr, "window not found\n"); return 2; }
    XEvent e;
    memset(&e, 0, sizeof e);
    if (!strcmp(argv[1], "move") && argc >= 4) {
        e.type = MotionNotify; e.xmotion.window = w; e.xmotion.x = atoi(argv[2]); e.xmotion.y = atoi(argv[3]);
        e.xmotion.root = DefaultRootWindow(d); e.xmotion.same_screen = True;
    } else if ((!strcmp(argv[1], "down") || !strcmp(argv[1], "up")) && argc >= 5) {
        e.type = argv[1][0] == 'd' ? ButtonPress : ButtonRelease;
        e.xbutton.window = w; e.xbutton.button = (unsigned)atoi(argv[2]); e.xbutton.x = atoi(argv[3]); e.xbutton.y = atoi(argv[4]);
        e.xbutton.root = DefaultRootWindow(d); e.xbutton.same_screen = True;
    } else if (!strcmp(argv[1], "key") && argc >= 3) {
        KeySym ks = XStringToKeysym(argv[2]);
        e.type = KeyPress; e.xkey.window = w; e.xkey.keycode = XKeysymToKeycode(d, ks);
        e.xkey.root = DefaultRootWindow(d); e.xkey.same_screen = True;
        if (argc >= 4) e.xkey.state = ShiftMask;
    } else return 1;
    XSendEvent(d, w, False, NoEventMask, &e);
    XFlush(d);
    XCloseDisplay(d);
    return 0;
}
