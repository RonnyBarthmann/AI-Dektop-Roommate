/* world.h - everything that lives on the desktop: the figure, props, the speech bubble, and the
 * "director" that executes commands coming from the language model one after another. */
#ifndef WORLD_H
#define WORLD_H

#include "common.h"
#include "figure.h"
#include "props.h"
#include "cmd.h"
#include "json.h"

typedef struct {
    char  text[512];
    bool  think;
    bool  active;
    float t, dur;
} bubble;

typedef enum { BLK_NONE, BLK_WAIT, BLK_WALK, BLK_ANIM, BLK_SAY, BLK_USE } blocktype;

typedef struct world world;

struct world {
    figure   fig;
    propset  props;
    int      sw, sh;            /* surface size */
    irect    work;              /* usable area */
    float    base_ground;       /* y of the desktop floor */
    float    fig_scale;
    bubble   bub;

    /* pointer (for gaze / WALK mouse) */
    bool     mouse_valid;
    vec2     mouse;

    /* interaction state */
    prop    *sitting_on;        /* prop the figure is seated / lying on / standing on */
    char     using_mode[12];
    prop    *holding;
    prop    *covered_by;
    float    wake_s;            /* seconds until the next spontaneous prompt, requested by the model; 0 = default */
    bool     wake_set;

    /* director */
    void    *mtx;               /* mutex protecting the queue */
    cmd     *qhead, *qtail;
    int      qlen;
    blocktype blk;
    float    blk_t, blk_limit;
    cmd     *blk_cmd;
    char     blk_prop[PROP_NAME_LEN];
    int      blk_phase;
    int      cmds_run;          /* counter, used by the app to detect activity */
};

void world_init(world *w, int sw, int sh, irect work, float fig_scale);
void world_destroy(world *w);
void world_resize(world *w, int sw, int sh, irect work);

/* thread-safe: append a command / drop everything not yet started */
void world_push(world *w, cmd *c);
void world_drop_pending(world *w);
int  world_pending(world *w);
bool world_busy(world *w);

void world_update(world *w, float dt);
/* drawing order: back props, figure, front props */
void world_draw(world *w, cairo_t *cr);
void world_show_bubble(world *w, const char *text, bool think);
/* immediate removal of a prop (used by the user's context menu); false if it does not exist */
bool world_remove_prop(world *w, const char *name);
/* short human readable description of a prop for tooltips (lang "de" or "en") */
void world_prop_info(const world *w, const prop *p, const char *lang, char *out, size_t cap);
/* snapshot of what is going on, formatted for the model */
void world_describe(const world *w, strbuf *out);

float world_pct_to_x(const world *w, float pct);
float world_x_to_pct(const world *w, float x);

#endif
