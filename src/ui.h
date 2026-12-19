/* ui.h - speech bubbles, the floating chat field and the small context menu */
#ifndef UI_H
#define UI_H

#include "world.h"
#include "platform.h"

#define CHAT_MAX 480

typedef enum { MENU_NONE = -1, MENU_CHAT, MENU_WAKE, MENU_QUIT, MENU_PROP_INFO, MENU_PROP_REMOVE, MENU_COUNT } menu_item;

typedef struct {
    /* chat field */
    bool   chat_open;
    char   chat[CHAT_MAX];
    int    cursor;              /* byte index */
    float  chat_scroll;
    double blink_t;
    irect  chat_rect;
    /* context menu */
    bool   menu_open;
    irect  menu_rect;
    int    menu_hot;
    double menu_opened_at;
    int    menu_n;              /* number of items */
    int    menu_ids[4];         /* menu_item per row */
    char   menu_prop[32];       /* prop the menu belongs to (prop menu) or empty (figure menu) */
    /* tooltip next to the pointer (prop name and info) */
    bool   tip_on;
    char   tip_title[40], tip_info[120];
    int    tip_x, tip_y;
    double tip_until;           /* 0 = shown while hovering */
    irect  tip_rect;
    /* status */
    bool   thinking;            /* model request in flight */
    bool   offline_warn;        /* server unreachable */
    char   lang[8];
    /* layout results of the last draw (for dirty rects / input regions) */
    irect  bubble_rect;
    bool   bubble_visible;
    irect  status_rect;
} ui_state;

void ui_init(ui_state *u, const char *lang);
void ui_open_chat(ui_state *u, bool open);
/* prop == NULL: menu of the figure, otherwise the menu of that prop name */
void ui_open_menu(ui_state *u, int x, int y, const char *prop);
void ui_show_tip(ui_state *u, int x, int y, const char *title, const char *info, double seconds);
void ui_hide_tip(ui_state *u);
/* returns true if the event was consumed; *submit receives a malloc'd line when the user pressed Enter,
 * *menu_action receives the chosen menu item */
bool ui_event(ui_state *u, plat *p, const pev *ev, char **submit, int *menu_action);
void ui_update(ui_state *u, world *w, float dt);
/* draws bubble, status marker, chat field and menu on top of everything */
void ui_draw(ui_state *u, world *w, cairo_t *cr);
/* input rectangles that must receive the mouse (chat field and menu); returns count */
int  ui_input_rects(const ui_state *u, irect *out, int max);

#endif
