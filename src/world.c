/* world.c - world state and the director (command executor) */
#include "world.h"
#include <ctype.h>

#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION mutex_t;
#define MTX_INIT(m) InitializeCriticalSection(m)
#define MTX_LOCK(m) EnterCriticalSection(m)
#define MTX_UNLOCK(m) LeaveCriticalSection(m)
#define MTX_DESTROY(m) DeleteCriticalSection(m)
#else
#include <pthread.h>
typedef pthread_mutex_t mutex_t;
#define MTX_INIT(m) pthread_mutex_init(m, NULL)
#define MTX_LOCK(m) pthread_mutex_lock(m)
#define MTX_UNLOCK(m) pthread_mutex_unlock(m)
#define MTX_DESTROY(m) pthread_mutex_destroy(m)
#endif

#define LOCK(w) MTX_LOCK((mutex_t *)(w)->mtx)
#define UNLOCK(w) MTX_UNLOCK((mutex_t *)(w)->mtx)

/* geometry constants of the figure in units (see figure_priv.h) */
#define PELVIS_ABOVE_SEAT 12.5f

float world_pct_to_x(const world *w, float pct) { return (float)w->work.x + pct / 100.0f * (float)w->work.w; }
float world_x_to_pct(const world *w, float x) { return (x - (float)w->work.x) / (float)w->work.w * 100.0f; }

void world_init(world *w, int sw, int sh, irect work, float fig_scale)
{
    memset(w, 0, sizeof *w);
    w->sw = sw;
    w->sh = sh;
    w->work = work;
    w->fig_scale = fig_scale;
    w->base_ground = (float)(work.y + work.h);
    propset_init(&w->props);
    w->mtx = xmalloc(sizeof(mutex_t));
    MTX_INIT((mutex_t *)w->mtx);
    figure_init(&w->fig, world_pct_to_x(w, 50), w->base_ground, fig_scale);
}

void world_destroy(world *w)
{
    world_drop_pending(w);
    cmd_free(w->blk_cmd);
    w->blk_cmd = NULL;
    propset_clear(&w->props);
    MTX_DESTROY((mutex_t *)w->mtx);
    free(w->mtx);
}

void world_resize(world *w, int sw, int sh, irect work)
{
    float pct = world_x_to_pct(w, w->fig.x);
    w->sw = sw;
    w->sh = sh;
    w->work = work;
    w->base_ground = (float)(work.y + work.h);
    w->fig.ground_y = w->base_ground;
    w->fig.x = world_pct_to_x(w, pct);
}

/* ---------- queue ---------- */

void world_push(world *w, cmd *c)
{
    c->next = NULL;
    LOCK(w);
    if (w->qtail) w->qtail->next = c; else w->qhead = c;
    w->qtail = c;
    w->qlen++;
    UNLOCK(w);
}

void world_drop_pending(world *w)
{
    LOCK(w);
    cmd *c = w->qhead;
    w->qhead = w->qtail = NULL;
    w->qlen = 0;
    UNLOCK(w);
    while (c) { cmd *n = c->next; cmd_free(c); c = n; }
}

int world_pending(world *w)
{
    LOCK(w);
    int n = w->qlen;
    UNLOCK(w);
    return n;
}

bool world_busy(world *w) { return world_pending(w) > 0 || w->blk != BLK_NONE || w->bub.active; }

static cmd *pop(world *w)
{
    LOCK(w);
    cmd *c = w->qhead;
    if (c) {
        w->qhead = c->next;
        if (!w->qhead) w->qtail = NULL;
        w->qlen--;
    }
    UNLOCK(w);
    return c;
}

/* ---------- helpers ---------- */

void world_show_bubble(world *w, const char *text, bool think)
{
    if (g_chat_log) { printf(think ? "Pet (denkt): %s\n" : "Pet: %s\n", text); fflush(stdout); }
    str_copy(w->bub.text, sizeof w->bub.text, text);
    w->bub.think = think;
    w->bub.active = true;
    w->bub.t = 0;
    int n = 0;
    for (const char *p = text; *p; p++) if (((unsigned char)*p & 0xC0) != 0x80) n++;
    w->bub.dur = clampf(2.0f + 0.06f * (float)n, 2.5f, 14.0f);
}

static bool is_number(const char *s)
{
    if (!*s) return false;
    char *end;
    strtod(s, &end);
    return *end == 0;
}

/* resolve "left", "right", "center", "mouse", "45", "chair" to a world x coordinate */
static bool resolve_x(world *w, const char *s, float *x)
{
    if (str_ieq(s, "left")) { *x = world_pct_to_x(w, 9); return true; }
    if (str_ieq(s, "right")) { *x = world_pct_to_x(w, 91); return true; }
    if (str_ieq(s, "center") || str_ieq(s, "middle") || str_ieq(s, "centre")) { *x = world_pct_to_x(w, 50); return true; }
    if (str_ieq(s, "mouse") || str_ieq(s, "cursor") || str_ieq(s, "user")) {
        if (!w->mouse_valid) return false;
        *x = w->mouse.x;
        return true;
    }
    if (is_number(s)) { *x = world_pct_to_x(w, clampf((float)atof(s), 0, 100)); return true; }
    prop *p = propset_find(&w->props, s);
    if (p) { *x = prop_to_world(p, p->anchor[ANCHOR_TOP]).x; return true; }
    return false;
}

static float clamp_x(const world *w, float x)
{
    float m = 60.0f * w->fig_scale / 1.4f;
    return clampf(x, (float)w->work.x + m, (float)(w->work.x + w->work.w) - m);
}

static void release_figure(world *w)
{
    if (w->sitting_on) {
        w->sitting_on = NULL;
        w->using_mode[0] = 0;
    }
    figure_release(&w->fig);
    w->fig.ground_y = w->base_ground;
}

static void ensure_standing(world *w)
{
    figure *f = &w->fig;
    const char *pn = f->pose_name;
    if (strcmp(pn, "sit") == 0 || strcmp(pn, "sit_floor") == 0 || strcmp(pn, "lie") == 0 || strcmp(pn, "sleep") == 0 ||
        strcmp(pn, "kneel") == 0 || strcmp(pn, "crouch") == 0 || strcmp(pn, "bow") == 0)
        figure_set_pose(f, w->holding ? "hold" : "stand");
}

static void parse_colors(const char *both, color *c1, bool *has1, color *c2, bool *has2)
{
    char buf[100];
    str_copy(buf, sizeof buf, both);
    char *bar = strchr(buf, '|');
    if (bar) *bar = 0;
    *has1 = buf[0] && color_parse(buf, c1);
    *has2 = bar && bar[1] && color_parse(bar + 1, c2);
}

/* ---------- executing one command; returns true if the command blocks the queue ---------- */

static bool exec_use_begin(world *w, cmd *c);
static bool exec_use_update(world *w);

static bool exec(world *w, cmd *c)
{
    figure *f = &w->fig;
    w->cmds_run++;
    switch (c->type) {
    case C_SAY:
        if (w->bub.active) {                         /* wait until the previous line was read */
            w->blk = BLK_SAY; w->blk_t = 0; w->blk_limit = 15; w->blk_cmd = c;
            return true;
        }
        world_show_bubble(w, c->text, false);
        break;
    case C_THINK:
        if (w->bub.active) { w->blk = BLK_SAY; w->blk_t = 0; w->blk_limit = 15; w->blk_cmd = c; return true; }
        world_show_bubble(w, c->text, true);
        break;
    case C_EMOTE:
        if (!figure_set_emotion(f, c->arg[0])) LOGD("unknown emotion '%s'", c->arg[0]);
        break;
    case C_POSE:
        if (w->sitting_on && (str_ieq(c->arg[0], "stand") || str_ieq(c->arg[0], "standing"))) release_figure(w);
        if (!w->sitting_on && (str_ieq(c->arg[0], "sit") || str_ieq(c->arg[0], "sitting"))) figure_set_pose(f, "sit_floor");
        else if (!figure_set_pose(f, c->arg[0])) LOGD("unknown pose '%s'", c->arg[0]);
        if (!w->sitting_on) f->walking = false;
        break;
    case C_ANIM:
        if (!figure_play_anim(f, c->arg[0], c->flag)) { LOGD("unknown animation '%s'", c->arg[0]); break; }
        w->blk = BLK_ANIM; w->blk_t = 0; w->blk_limit = 8.0f * (float)c->flag + 3.0f; w->blk_cmd = c;
        return true;
    case C_JUMP:
        figure_jump(f);
        w->blk = BLK_ANIM; w->blk_t = 0; w->blk_limit = 3.0f; w->blk_cmd = c;
        return true;
    case C_WALK: {
        float x;
        if (!resolve_x(w, c->arg[0], &x)) { LOGD("WALK: unknown target '%s'", c->arg[0]); break; }
        x = clamp_x(w, x);
        if (w->sitting_on) release_figure(w);
        ensure_standing(w);
        figure_look_at(f, false, v2(0, 0));
        figure_walk_to(f, x, c->flag != 0);
        w->blk = BLK_WALK; w->blk_t = 0; w->blk_limit = 40.0f; w->blk_cmd = c;
        return true;
    }
    case C_FACE: {
        if (str_ieq(c->arg[0], "left")) figure_face_dir(f, -1);
        else if (str_ieq(c->arg[0], "right")) figure_face_dir(f, 1);
        else {
            float x;
            if (resolve_x(w, c->arg[0], &x)) figure_face_dir(f, x < f->x ? -1 : 1);
        }
        break;
    }
    case C_LOOK: {
        if (str_ieq(c->arg[0], "mouse") || str_ieq(c->arg[0], "cursor") || str_ieq(c->arg[0], "user")) figure_look_at(f, false, v2(0, 0));
        else if (str_ieq(c->arg[0], "none") || str_ieq(c->arg[0], "ahead") || str_ieq(c->arg[0], "forward") || str_ieq(c->arg[0], "away"))
            figure_look_at(f, true, v2(f->sk.head.x + (float)f->dir * 400.0f, f->sk.head.y));
        else if (str_ieq(c->arg[0], "up")) figure_look_at(f, true, v2(f->sk.head.x, f->sk.head.y - 400.0f));
        else if (str_ieq(c->arg[0], "down")) figure_look_at(f, true, v2(f->sk.head.x, f->sk.head.y + 400.0f));
        else if (is_number(c->arg[0]) && is_number(c->arg[1])) {
            figure_look_at(f, true, v2(world_pct_to_x(w, (float)atof(c->arg[0])),
                                       (float)w->work.y + (float)atof(c->arg[1]) / 100.0f * (float)w->work.h));
        } else {
            prop *p = propset_find(&w->props, c->arg[0]);
            if (p) figure_look_at(f, true, prop_to_world(p, p->anchor[ANCHOR_TOP]));
        }
        break;
    }
    case C_WAIT:
        w->blk = BLK_WAIT; w->blk_t = 0; w->blk_limit = c->num[0]; w->blk_cmd = c;
        return true;
    case C_WEAR: {
        int slot = outfit_slot_from_name(c->arg[0]);
        if (slot < 0) { LOGD("WEAR: unknown slot '%s'", c->arg[0]); break; }
        int style = outfit_style_from_name(slot, c->arg[1]);
        if (style < 0) { LOGD("WEAR: unknown style '%s' for %s", c->arg[1], c->arg[0]); break; }
        f->of.style[slot] = style;
        color c1, c2;
        bool h1, h2;
        parse_colors(c->text ? c->text : "|", &c1, &h1, &c2, &h2);
        if (h1) f->of.c1[slot] = c1;
        if (h2) f->of.c2[slot] = c2;
        f->ponytail[0].init = f->ponytail[1].init = false;   /* re-seed hair physics */
        break;
    }
    case C_COLOR: {
        color c1, c2;
        if (!color_parse(c->arg[1], &c1)) break;
        bool h2 = c->arg[2][0] && color_parse(c->arg[2], &c2);
        if (str_ieq(c->arg[0], "skin")) f->of.skin = c1;
        else if (str_ieq(c->arg[0], "eyes") || str_ieq(c->arg[0], "eye")) f->of.eyes = c1;
        else {
            int slot = outfit_slot_from_name(c->arg[0]);
            if (slot >= 0) { f->of.c1[slot] = c1; if (h2) f->of.c2[slot] = c2; }
        }
        break;
    }
    case C_PROP: {
        prop *p = c->pr;
        c->pr = NULL;
        prop *old = propset_find(&w->props, p->name);
        if (old && (old == w->sitting_on || old == w->holding || old == w->covered_by)) {
            if (old == w->holding) w->holding = NULL;
            if (old == w->covered_by) w->covered_by = NULL;
            if (old == w->sitting_on) release_figure(w);
        }
        float pct = c->num[0] < 0 ? 50.0f : c->num[0];
        p->scale = c->num[1] > 0 ? c->num[1] : 1.0f;
        p->pos = v2(world_pct_to_x(w, pct), w->base_ground);
        p->wobble = 1.0f;
        if (!propset_add(&w->props, p)) LOGW("too many props");
        break;
    }
    case C_PLACE:
    case C_MOVE: {
        prop *p = propset_find(&w->props, c->arg[0]);
        if (!p) break;
        float x;
        if (c->arg[1][0] && resolve_x(w, c->arg[1], &x)) p->pos.x = x;
        if (c->num[0] > 0) p->scale = c->num[0];
        p->wobble = 0.6f;
        break;
    }
    case C_REMOVE:
        if (str_ieq(c->arg[0], "all")) {
            release_figure(w);
            w->holding = NULL;
            w->covered_by = NULL;
            propset_clear(&w->props);
        } else {
            prop *p = propset_find(&w->props, c->arg[0]);
            if (p) {
                if (p == w->sitting_on) release_figure(w);
                if (p == w->holding) w->holding = NULL;
                if (p == w->covered_by) w->covered_by = NULL;
                propset_remove(&w->props, c->arg[0]);
            }
        }
        break;
    case C_USE:
        return exec_use_begin(w, c);
    case C_DROP:
        if (w->holding) {
            prop *p = w->holding;
            p->held = false;
            p->pos.y = w->base_ground;
            w->holding = NULL;
            ensure_standing(w);
            figure_set_pose(f, "stand");
        }
        if (w->covered_by) { w->covered_by->covering = false; w->covered_by = NULL; }
        break;
    case C_GETUP:
        release_figure(w);
        figure_set_pose(f, "stand");
        break;
    case C_WAKE:
        w->wake_s = c->num[0];
        w->wake_set = true;
        break;
    }
    cmd_free(c);
    return false;
}

/* ---------- USE ---------- */

static float pelvis_offset(const world *w) { return PELVIS_ABOVE_SEAT * w->fig.scale; }

static bool exec_use_begin(world *w, cmd *c)
{
    prop *p = propset_find(&w->props, c->arg[0]);
    if (!p) { LOGD("USE: no prop '%s'", c->arg[0]); cmd_free(c); return false; }
    const char *m = c->arg[1];
    if (str_ieq(m, "hold") || str_ieq(m, "grab") || str_ieq(m, "carry") || str_ieq(m, "take") || str_ieq(m, "pick")) {
        if (w->holding && w->holding != p) { w->holding->held = false; w->holding->pos.y = w->base_ground; }
        w->holding = p;
        p->uses++;
        p->held = true;
        p->held_hand = 1;
        if (!w->sitting_on) figure_set_pose(&w->fig, "hold");
        p->wobble = 0.5f;
        cmd_free(c);
        return false;
    }
    if (str_ieq(m, "cover") || str_ieq(m, "blanket")) {
        for (int i = 0; i < p->nops; i++) p->ops[i].layer = LAYER_FRONT;
        if (w->covered_by && w->covered_by != p) w->covered_by->covering = false;
        w->covered_by = p;
        p->uses++;
        p->covering = true;
        p->wobble = 0.8f;
        cmd_free(c);
        return false;
    }
    /* sit / lie / sleep / stand_on / look need the figure to walk there first */
    bool look = str_ieq(m, "look") || str_ieq(m, "admire") || str_ieq(m, "watch") || str_ieq(m, "inspect") || str_ieq(m, "visit");
    float x = prop_to_world(p, p->anchor[str_ieq(m, "sit") || str_ieq(m, "sitting") ? ANCHOR_SEAT :
                                         (str_ieq(m, "lie") || str_ieq(m, "sleep") || str_ieq(m, "lay") ? ANCHOR_LIE : ANCHOR_TOP)]).x;
    if (look) {                                        /* stand next to it, on the side we come from */
        float x0, y0, x1, y1;
        prop_world_bbox(p, &x0, &y0, &x1, &y1);
        float gap = (28.0f + 40.0f * (1.0f + (float)(p->maxy - p->miny) / 200.0f)) * w->fig.scale / 1.4f;
        x = w->fig.x < (x0 + x1) * 0.5f ? x0 - gap * 0.55f : x1 + gap * 0.55f;
    }
    x = clamp_x(w, x);
    if (w->sitting_on) release_figure(w);
    ensure_standing(w);
    w->blk = BLK_USE;
    w->blk_t = 0;
    w->blk_limit = 45.0f;
    w->blk_cmd = c;
    w->blk_phase = 0;
    str_copy(w->blk_prop, sizeof w->blk_prop, p->name);
    if (fabsf(x - w->fig.x) > 4.0f) figure_walk_to(&w->fig, x, false);
    return true;
}

static bool exec_use_update(world *w)
{
    cmd *c = w->blk_cmd;
    prop *p = propset_find(&w->props, w->blk_prop);
    if (!p) return false;                              /* prop vanished: done */
    figure *f = &w->fig;
    const char *m = c->arg[1];
    if (w->blk_phase == 0) {
        if (!figure_arrived(f)) return true;
        if (str_ieq(m, "look") || str_ieq(m, "admire") || str_ieq(m, "watch") || str_ieq(m, "inspect") || str_ieq(m, "visit")) {
            float x0, y0, x1, y1;
            prop_world_bbox(p, &x0, &y0, &x1, &y1);
            figure_face_dir(f, (x0 + x1) * 0.5f > f->x ? 1 : -1);
            figure_look_at(f, true, v2((x0 + x1) * 0.5f, (y0 + y1) * 0.5f));
            figure_set_pose(f, (p->maxy - p->miny) * p->scale < 75.0f ? "crouch" : "stand");
            if (f->emo == EMO_NEUTRAL) figure_set_emotion(f, "happy");
            p->uses++;
            p->wobble = 0.5f;
            return false;                              /* done: the next commands (WAIT, SAY ...) play out while she looks */
        }
        w->blk_phase = 1;
        p->uses++;
        w->blk_t = 0;
        w->blk_limit = 6.0f;
        figure_play_anim(f, "jump", 1);                 /* hop up */
        if (str_ieq(m, "sit") || str_ieq(m, "sitting")) {
            figure_face_dir(f, p->facing);
        } else if (str_ieq(m, "lie") || str_ieq(m, "sleep") || str_ieq(m, "lay")) {
            figure_face_dir(f, p->facing);
        }
        return true;
    }
    /* phase 1: wait for the hop to be mostly over, then snap into place */
    if (w->blk_t < 0.45f) return true;
    if (str_ieq(m, "sit") || str_ieq(m, "sitting")) {
        figure_stop_anim(f);
        figure_set_pose(f, "sit");
        vec2 a = prop_anchor_world(p, ANCHOR_SEAT);
        figure_anchor_to(f, v2(a.x, a.y - pelvis_offset(w)));
        w->sitting_on = p;
        str_copy(w->using_mode, sizeof w->using_mode, "sit");
    } else if (str_ieq(m, "lie") || str_ieq(m, "sleep") || str_ieq(m, "lay")) {
        figure_stop_anim(f);
        figure_set_pose(f, str_ieq(m, "sleep") ? "sleep" : "lie");
        vec2 a = prop_anchor_world(p, ANCHOR_LIE);
        figure_anchor_to(f, v2(a.x, a.y - 14.0f * f->scale));
        w->sitting_on = p;
        str_copy(w->using_mode, sizeof w->using_mode, str_ieq(m, "sleep") ? "sleep" : "lie");
    } else {                                           /* stand_on */
        figure_stop_anim(f);
        w->sitting_on = p;
        str_copy(w->using_mode, sizeof w->using_mode, "stand_on");
    }
    return false;
}

/* ---------- per-frame update ---------- */

static void run_queue(world *w, float dt)
{
    /* progress the blocking command */
    if (w->blk != BLK_NONE) {
        w->blk_t += dt;
        bool done = false;
        switch (w->blk) {
        case BLK_WAIT: done = w->blk_t >= w->blk_limit; break;
        case BLK_WALK: done = figure_arrived(&w->fig) || w->blk_t >= w->blk_limit; break;
        case BLK_ANIM: done = !figure_anim_busy(&w->fig) || w->blk_t >= w->blk_limit; break;
        case BLK_SAY:  done = !w->bub.active || w->blk_t >= w->blk_limit; break;
        case BLK_USE:  done = !exec_use_update(w) || w->blk_t >= w->blk_limit; break;
        case BLK_NONE: break;
        }
        if (!done) return;
        cmd *c = w->blk_cmd;
        blocktype was = w->blk;
        w->blk = BLK_NONE;
        w->blk_cmd = NULL;
        if (was == BLK_SAY && c) {                      /* the deferred SAY/THINK now runs */
            exec(w, c);                                 /* may block again, that is fine */
            return;
        }
        cmd_free(c);
    }
    /* run instantaneous commands until one blocks (bounded to avoid hogging a frame) */
    for (int guard = 0; guard < 64 && w->blk == BLK_NONE; guard++) {
        cmd *c = pop(w);
        if (!c) break;
        exec(w, c);
    }
}

void world_update(world *w, float dt)
{
    figure *f = &w->fig;
    run_queue(w, dt);

    /* bubble lifetime and talking animation */
    if (w->bub.active) {
        w->bub.t += dt;
        if (w->bub.t >= w->bub.dur) w->bub.active = false;
    }
    figure_set_talking(f, w->bub.active && !w->bub.think);

    /* standing on a prop: the ground follows the object's top while we are above it */
    if (w->sitting_on && strcmp(w->using_mode, "stand_on") == 0) {
        float x0, y0, x1, y1;
        prop *p = w->sitting_on;
        prop_world_bbox(p, &x0, &y0, &x1, &y1);
        if (f->x >= x0 && f->x <= x1) f->ground_y = prop_anchor_world(p, ANCHOR_TOP).y;
        else { f->ground_y = w->base_ground; w->sitting_on = NULL; w->using_mode[0] = 0; }
    } else if (!w->sitting_on || f->mode == FM_FREE) {
        f->ground_y = w->base_ground;
    }
    if (w->sitting_on && f->mode == FM_ANCHORED) {      /* follow a prop that moves */
        prop *p = w->sitting_on;
        if (strcmp(w->using_mode, "sit") == 0) {
            vec2 a = prop_anchor_world(p, ANCHOR_SEAT);
            f->anchor = v2(a.x, a.y - pelvis_offset(w));
        } else {
            vec2 a = prop_anchor_world(p, ANCHOR_LIE);
            f->anchor = v2(a.x, a.y - 14.0f * f->scale);
        }
    }

    figure_update(f, dt, w->mouse_valid, w->mouse);

    /* props that follow the figure */
    for (int i = 0; i < w->props.count; i++) {
        prop *p = w->props.items[i];
        if (p->wobble > 0) { p->wobble_t += dt; p->wobble = fmaxf(0.0f, p->wobble - dt * 1.6f); }
        if (!p->held && !p->covering && !p->dragged) {          /* dropped props fall to the floor */
            if (p->pos.y < w->base_ground - 0.5f) {
                p->vy += 2600.0f * dt;
                p->pos.y += p->vy * dt;
                if (p->pos.y >= w->base_ground) { p->pos.y = w->base_ground; p->vy = 0; p->wobble = 0.7f; }
            } else { p->pos.y = w->base_ground; p->vy = 0; }
        }
        if (p->held) {
            vec2 h = figure_hand_pos(f, p->held_hand);
            vec2 a = p->anchor[ANCHOR_HOLD];
            p->pos = v2(h.x - a.x * p->scale * (float)f->dir, h.y + a.y * p->scale);
        }
        if (p->covering) {
            float x0, y0, x1, y1;
            figure_bounds(f, &x0, &y0, &x1, &y1);
            p->pos.x = f->sk.pelvis.x;
            p->pos.y = fminf(y1, f->ground_y + 4.0f);
            if (f->mode == FM_ANCHORED && w->sitting_on) p->pos.y = fminf(y1 - 40.0f * f->scale, w->sitting_on->pos.y);
        }
    }
}

void world_draw(world *w, cairo_t *cr)
{
    for (int i = 0; i < w->props.count; i++) {
        prop *p = w->props.items[i];
        if (p->held && p->layer == LAYER_FRONT) continue;
        prop_draw(cr, p, LAYER_BACK);
    }
    figure_draw(cr, &w->fig);
    for (int i = 0; i < w->props.count; i++) prop_draw(cr, w->props.items[i], LAYER_FRONT);
}

/* ---------- description for the model ---------- */

void world_describe(const world *w, strbuf *out)
{
    const figure *f = &w->fig;
    sb_printf(out, "pose=%s emotion=%s x=%d%% facing=%s", f->pose_name, figure_emotion_name(f->emo),
              (int)world_x_to_pct(w, f->x), f->dir > 0 ? "right" : "left");
    if (w->sitting_on) sb_printf(out, " using=%s(%s)", w->sitting_on->name, w->using_mode);
    if (w->holding) sb_printf(out, " holding=%s", w->holding->name);
    if (w->covered_by) sb_printf(out, " covered_by=%s", w->covered_by->name);
    sb_puts(out, "\n  wearing:");
    for (int s = 0; s < SLOT_COUNT; s++) {
        int st = f->of.style[s];
        if (st == 0) continue;
        color c = f->of.c1[s];
        sb_printf(out, " %s=%s(#%02x%02x%02x)", outfit_slot_name(s), outfit_style_name(s, st),
                  (int)(c.r * 255), (int)(c.g * 255), (int)(c.b * 255));
    }
    sb_puts(out, "\n  props:");
    if (w->props.count == 0) sb_puts(out, " none");
    for (int i = 0; i < w->props.count; i++) {
        const prop *p = w->props.items[i];
        sb_printf(out, " %s@%d%%%s", p->name, (int)world_x_to_pct(w, p->pos.x), p->uses == 0 ? "(never used yet)" : "");
        bool any = false;
        for (int a = 0; a < ANCHOR_COUNT; a++) {
            if (!p->anchor_set[a]) continue;
            sb_puts(out, any ? "," : "[");
            sb_puts(out, a == ANCHOR_SEAT ? "seat" : a == ANCHOR_LIE ? "lie" : a == ANCHOR_TOP ? "top" : "hold");
            any = true;
        }
        if (any) sb_putc(out, ']');
    }
}

bool world_remove_prop(world *w, const char *name)
{
    prop *p = propset_find(&w->props, name);
    if (!p) return false;
    if (p == w->sitting_on) release_figure(w);
    if (p == w->holding) { w->holding = NULL; ensure_standing(w); }
    if (p == w->covered_by) w->covered_by = NULL;
    if (w->blk == BLK_USE && strcmp(w->blk_prop, p->name) == 0) w->blk_prop[0] = 0;
    char nm[PROP_NAME_LEN];
    str_copy(nm, sizeof nm, p->name);
    return propset_remove(&w->props, nm);
}

void world_prop_info(const world *w, const prop *p, const char *lang, char *out, size_t cap)
{
    bool en = lang && strcmp(lang, "en") == 0;
    char anchors[80] = "";
    static const char *de[] = { "sitzen", "liegen", "draufstehen", "halten" };
    static const char *enn[] = { "sit", "lie", "stand on", "hold" };
    for (int a = 0; a < ANCHOR_COUNT; a++) {
        if (!p->anchor_set[a]) continue;
        if (anchors[0]) strcat(anchors, ", ");
        strcat(anchors, en ? enn[a] : de[a]);
    }
    char use[48];
    if (p->uses == 0) snprintf(use, sizeof use, "%s", en ? "never used" : "noch nie benutzt");
    else snprintf(use, sizeof use, en ? "used %dx" : "%dx benutzt", p->uses);
    snprintf(out, cap, "%s  \xC2\xB7  x=%d%%  \xC2\xB7  %s", use, (int)world_x_to_pct(w, p->pos.x),
             anchors[0] ? anchors : (en ? "decoration" : "Deko"));
}
