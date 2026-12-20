/* figure.h - the desktop character: skeleton, poses, animation, face, outfit, soft-body bits */
#ifndef FIGURE_H
#define FIGURE_H

#include "common.h"
#include <cairo.h>

/* ---------- joints ---------- */
/* Angle convention (facing right): 0 = limb points straight down, positive = towards +x (forward).
 * Index [0] = near limb (screen-left when facing right, drawn last), [1] = far limb (facing side, drawn first). Facing left mirrors everything. */
enum {
    J_ROOT,            /* whole body rotation around the pelvis, + = head towards +x (lying down: pi/2) */
    J_TORSO,           /* torso lean, + = forward */
    J_HEAD,            /* head tilt, + = forward */
    J_SH0, J_SH1,      /* upper arms */
    J_EL0, J_EL1,      /* elbows (relative), + = forearm flexes forward/up */
    J_HIP0, J_HIP1,    /* thighs */
    J_KN0, J_KN1,      /* knees: >0 bends the shin backwards */
    J_FT0, J_FT1,      /* feet relative to shin */
    J_COUNT
};

typedef struct { float v[J_COUNT]; } jointpose;

typedef enum {
    EMO_NEUTRAL, EMO_HAPPY, EMO_SAD, EMO_ANGRY, EMO_SURPRISED, EMO_SLEEPY, EMO_BLUSH,
    EMO_LOVE, EMO_SMUG, EMO_WINK, EMO_WORRIED, EMO_LAUGH, EMO_COUNT
} emotion;

typedef enum { PART_NONE, PART_HEAD, PART_BODY, PART_ARM, PART_LEG } body_part;

/* ---------- outfit ---------- */
typedef enum { SLOT_HAIR, SLOT_TOP, SLOT_BOTTOM, SLOT_SHOES, SLOT_HAT, SLOT_GLASSES, SLOT_ACCESSORY, SLOT_COUNT } outfit_slot;

enum { HAIR_NONE, HAIR_SHORT, HAIR_BOB, HAIR_LONG, HAIR_PONYTAIL, HAIR_TWINTAILS, HAIR_BUN, HAIR_COUNT };
enum { TOP_NONE, TOP_TSHIRT, TOP_LONGSLEEVE, TOP_HOODIE, TOP_TANK, TOP_DRESS, TOP_COUNT };
enum { BOT_NONE, BOT_SHORTS, BOT_JEANS, BOT_SKIRT, BOT_COUNT };
enum { SHOE_NONE, SHOE_SNEAKERS, SHOE_BOOTS, SHOE_COUNT };
enum { HAT_NONE, HAT_BEANIE, HAT_CAP, HAT_CATEARS, HAT_COUNT };
enum { GLASS_NONE, GLASS_ROUND, GLASS_SQUARE, GLASS_SUN, GLASS_COUNT };
enum { ACC_NONE, ACC_SCARF, ACC_HEADPHONES, ACC_BOW, ACC_TIE, ACC_COUNT };

typedef struct {
    int   style[SLOT_COUNT];
    color c1[SLOT_COUNT];
    color c2[SLOT_COUNT];
    color skin, eyes;
} outfit;

/* style names for parsing / prompt generation */
const char *outfit_slot_name(int slot);
int         outfit_slot_from_name(const char *s);          /* -1 if unknown */
int         outfit_style_count(int slot);
const char *outfit_style_name(int slot, int style);
int         outfit_style_from_name(int slot, const char *s); /* -1 if unknown */
void        outfit_default(outfit *o);

/* ---------- verlet chain (hair tails, scarf, skirt hem) ---------- */
#define CHAIN_MAX 8
typedef struct {
    vec2  p[CHAIN_MAX], prev[CHAIN_MAX];
    int   n;
    float seg;
    bool  init;
} chain;

/* ---------- skeleton (world coordinates, computed every frame) ---------- */
typedef struct {
    vec2 pelvis, chest, neck, head;
    vec2 shoulder[2], elbow[2], hand[2];
    vec2 hip[2], knee[2], ankle[2], toe[2], heel[2];
    float head_rot;      /* screen rotation of the head (radians) */
    float torso_rot;
    float s;             /* world scale (pixels per unit) */
} skeleton;

typedef enum { FM_FREE, FM_ANCHORED, FM_CARRIED } figmode;

typedef struct figure {
    /* placement */
    float   x;                 /* pelvis x (world px) */
    float   ground_y;          /* y of the supporting surface (world px) */
    float   scale;             /* px per unit; default makes the figure ~250px tall */
    float   lift;              /* extra height above the ground (jumping), px */
    figmode mode;
    vec2    anchor;            /* pelvis target when anchored / carried position */
    vec2    pelvis_pos;        /* resulting pelvis position */
    bool    pelvis_pos_valid;

    /* facing */
    float   face;              /* current facing -1..1 */
    float   face_target;
    int     dir;               /* mirror sign, +1 / -1 */

    /* joints: spring-driven */
    float   j[J_COUNT], jv[J_COUNT], jt[J_COUNT];
    jointpose base;            /* current base pose target (before animation overlay) */
    char    pose_name[24];

    /* locomotion */
    bool    walking;
    float   walk_target, walk_speed, walk_phase, walk_blend;
    bool    running;

    /* one-shot animation overlay */
    char    anim_name[24];
    float   anim_t, anim_dur;
    int     anim_loops_left;
    bool    anim_active;

    /* face */
    emotion emo;
    float   brow_l, brow_r;    /* -1 (angry/sad) .. +1 (raised) */
    float   brow_tilt;         /* + = sad/worried inner raised, - = angry */
    float   smile;             /* -1..1 */
    float   mouth_open;        /* 0..1 */
    float   eye_open;          /* 0..1 target (sleepy etc.) */
    float   eye_cur;           /* animated openness */
    float   blush;             /* 0..1 */
    float   hearts;            /* love eyes */
    bool    wink;
    float   blink_t, next_blink;
    bool    talking;
    float   talk_t;
    vec2    look_target;       /* world position the eyes look at */
    bool    look_valid;
    vec2    gaze;              /* smoothed pupil offset in head space, -1..1 */
    float   idle_t;            /* running clock for breathing, sway */
    float   sleep_z;           /* zzz timer when sleeping */

    /* appearance */
    outfit  of;
    chain   ponytail[2], scarf, hem;

    /* per-frame side channels written by animations (reset every update) */
    float   smile_boost, mouth_boost, eye_squint, surprise_boost, face_shake;
    bool    face_force;
    float   face_forced;
    float   react_t, react_blush;

    /* derived */
    skeleton sk;
    bool    on_ground;
} figure;

void figure_init(figure *f, float x, float ground_y, float scale);
void figure_update(figure *f, float dt, bool mouse_valid, vec2 mouse);
void figure_draw(cairo_t *cr, figure *f);          /* the whole body incl. clothes */

/* control */
bool  figure_set_pose(figure *f, const char *name);
bool  figure_play_anim(figure *f, const char *name, int loops);
bool  figure_anim_busy(const figure *f);
void  figure_stop_anim(figure *f);
bool  figure_set_emotion(figure *f, const char *name);
void  figure_face_dir(figure *f, int dir);          /* -1 left, +1 right */
void  figure_walk_to(figure *f, float x, bool run);
bool  figure_arrived(const figure *f);
void  figure_stop_walk(figure *f);
void  figure_anchor_to(figure *f, vec2 pelvis_world);   /* sit on chair / lie on bed */
void  figure_release(figure *f);
void  figure_set_talking(figure *f, bool talking);
void  figure_look_at(figure *f, bool valid, vec2 world);
void  figure_jump(figure *f);
void  figure_poke(figure *f, body_part part);       /* reflex animation when clicked */
const char *figure_pose_names(void);                /* for the prompt */
const char *figure_anim_names(void);
const char *figure_emotion_names(void);
const char *figure_emotion_name(emotion e);

/* queries */
body_part figure_hit(const figure *f, float x, float y);
int       figure_input_rects(const figure *f, irect *out, int max);
void      figure_bounds(const figure *f, float *x0, float *y0, float *x1, float *y1);
vec2      figure_hand_pos(const figure *f, int hand);
bool      figure_is_lying(const figure *f);
bool      figure_is_sitting(const figure *f);

#endif
