/* props.h - props (objects the figure can interact with), defined by the LLM through a
 * small vector drawing API ("draw lists"). Local prop coordinates: origin = bottom center of
 * the object, x to the right, y UP (so a table top is at positive y). */
#ifndef PROPS_H
#define PROPS_H

#include "common.h"
#include <cairo.h>

#define MAX_PROPS        24
#define MAX_PROP_OPS     400
#define MAX_PROP_POINTS  64
#define PROP_NAME_LEN    32

typedef enum {
    OP_RECT, OP_RRECT, OP_CIRCLE, OP_ELLIPSE, OP_LINE, OP_POLY, OP_CURVE, OP_TEXT, OP_ARC
} op_type;

typedef enum { PAT_NONE, PAT_STRIPES, PAT_DOTS, PAT_CHECKS, PAT_GRID } pat_type;
typedef enum { LAYER_BACK, LAYER_FRONT } prop_layer;   /* behind / in front of the figure */
typedef enum { ANCHOR_SEAT, ANCHOR_LIE, ANCHOR_TOP, ANCHOR_HOLD, ANCHOR_COUNT } anchor_id;

typedef struct {
    op_type type;
    float   p[8];            /* numeric parameters (meaning depends on type) */
    vec2   *pts;             /* POLY points */
    int     npts;
    char   *text;            /* OP_TEXT */
    bool    has_fill, has_stroke;
    color   fill, stroke;
    float   sw;              /* stroke width */
    float   alpha;           /* 0..1 multiplier */
    float   radius;          /* rrect corner radius */
    float   size;            /* font size */
    bool    grad;            /* linear gradient fill */
    color   g1, g2;
    float   gangle;          /* degrees: 0 = left->right, 90 = bottom->top */
    pat_type pat;
    color   pcol;
    float   psize;
    float   rot;             /* degrees, rotates the op around its own center */
    prop_layer layer;        /* which pass draws this op */
} drawop;

typedef struct prop {
    char       name[PROP_NAME_LEN];
    vec2       pos;           /* world position of the origin (bottom center), screen pixels */
    float      scale;
    float      alpha;
    prop_layer layer;         /* layer applied to ops parsed from now on */
    int        facing;        /* +1 / -1: direction the "front" of the object looks at */
    drawop    *ops;
    int        nops;
    bool       anchor_set[ANCHOR_COUNT];
    vec2       anchor[ANCHOR_COUNT];   /* local coordinates (y up) */
    float      minx, miny, maxx, maxy; /* local bounding box (y up) */
    /* runtime state */
    bool       held;          /* attached to a hand */
    int        held_hand;     /* 0 = far, 1 = near */
    bool       covering;      /* follows the figure body (blanket) */
    bool       dragged;       /* currently moved by the user's mouse */
    float      vy;            /* falling speed after being dropped */
    int        uses;          /* how often the figure interacted with it (shown to the model) */
    float      wobble;        /* small impulse animation */
    float      wobble_t;
} prop;

typedef struct {
    prop *items[MAX_PROPS];
    int   count;
} propset;

prop *prop_new(const char *name);
void  prop_free(prop *p);
/* parses one drawing line ("rect 0 0 100 20 fill=#f00", "anchor seat 0 40", "layer front", ...)
 * returns false (and logs) if the line is not understood */
bool  prop_parse_line(prop *p, const char *line);
void  prop_finalize(prop *p);                 /* computes defaults (anchors, bbox) */
/* world <-> local */
vec2  prop_to_world(const prop *p, vec2 local);
vec2  prop_anchor_world(const prop *p, anchor_id a);
void  prop_world_bbox(const prop *p, float *x0, float *y0, float *x1, float *y1);
bool  prop_hit(const prop *p, float x, float y);
void  prop_draw(cairo_t *cr, const prop *p, prop_layer pass);

void  propset_init(propset *ps);
void  propset_clear(propset *ps);
prop *propset_find(propset *ps, const char *name);
/* takes ownership; replaces an existing prop with the same name. Returns false if the set is full. */
bool  propset_add(propset *ps, prop *p);
bool  propset_remove(propset *ps, const char *name);

#endif
