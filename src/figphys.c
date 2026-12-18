/* figphys.c - outfit tables and verlet chains (ponytails, scarf, skirt hem) */
#include "figure.h"
#include "figure_priv.h"

/* ---------- outfit tables ---------- */

static const char *k_slot_names[SLOT_COUNT] = { "hair", "top", "bottom", "shoes", "hat", "glasses", "accessory" };

static const char *k_hair[]  = { "none", "short", "bob", "long", "ponytail", "twintails", "bun" };
static const char *k_top[]   = { "none", "tshirt", "longsleeve", "hoodie", "tank", "dress" };
static const char *k_bot[]   = { "none", "shorts", "jeans", "skirt" };
static const char *k_shoe[]  = { "none", "sneakers", "boots" };
static const char *k_hat[]   = { "none", "beanie", "cap", "catears" };
static const char *k_glass[] = { "none", "round", "square", "sun" };
static const char *k_acc[]   = { "none", "scarf", "headphones", "bow", "tie" };

static const char **style_table(int slot, int *n)
{
    switch (slot) {
    case SLOT_HAIR:      *n = HAIR_COUNT;  return k_hair;
    case SLOT_TOP:       *n = TOP_COUNT;   return k_top;
    case SLOT_BOTTOM:    *n = BOT_COUNT;   return k_bot;
    case SLOT_SHOES:     *n = SHOE_COUNT;  return k_shoe;
    case SLOT_HAT:       *n = HAT_COUNT;   return k_hat;
    case SLOT_GLASSES:   *n = GLASS_COUNT; return k_glass;
    case SLOT_ACCESSORY: *n = ACC_COUNT;   return k_acc;
    }
    *n = 0;
    return NULL;
}

const char *outfit_slot_name(int slot) { return (slot >= 0 && slot < SLOT_COUNT) ? k_slot_names[slot] : "?"; }

int outfit_slot_from_name(const char *s)
{
    for (int i = 0; i < SLOT_COUNT; i++) if (str_ieq(s, k_slot_names[i])) return i;
    if (str_ieq(s, "shirt") || str_ieq(s, "jacket") || str_ieq(s, "clothes")) return SLOT_TOP;
    if (str_ieq(s, "pants") || str_ieq(s, "trousers") || str_ieq(s, "legs")) return SLOT_BOTTOM;
    if (str_ieq(s, "shoe") || str_ieq(s, "feet")) return SLOT_SHOES;
    if (str_ieq(s, "head")) return SLOT_HAT;
    if (str_ieq(s, "glass") || str_ieq(s, "eyewear")) return SLOT_GLASSES;
    if (str_ieq(s, "acc") || str_ieq(s, "extra")) return SLOT_ACCESSORY;
    return -1;
}

int outfit_style_count(int slot) { int n; style_table(slot, &n); return n; }

const char *outfit_style_name(int slot, int style)
{
    int n;
    const char **t = style_table(slot, &n);
    return (t && style >= 0 && style < n) ? t[style] : "none";
}

int outfit_style_from_name(int slot, const char *s)
{
    int n;
    const char **t = style_table(slot, &n);
    if (!t) return -1;
    for (int i = 0; i < n; i++) if (str_ieq(s, t[i])) return i;
    if (str_ieq(s, "off") || str_ieq(s, "remove") || str_ieq(s, "-")) return 0;
    if (slot == SLOT_TOP && str_ieq(s, "shirt")) return TOP_TSHIRT;
    if (slot == SLOT_TOP && str_ieq(s, "sweater")) return TOP_LONGSLEEVE;
    if (slot == SLOT_TOP && str_ieq(s, "pullover")) return TOP_HOODIE;
    if (slot == SLOT_BOTTOM && str_ieq(s, "pants")) return BOT_JEANS;
    if (slot == SLOT_HAT && str_ieq(s, "cat_ears")) return HAT_CATEARS;
    if (slot == SLOT_HAIR && str_ieq(s, "pigtails")) return HAIR_TWINTAILS;
    if (slot == SLOT_GLASSES && str_ieq(s, "sunglasses")) return GLASS_SUN;
    if (slot == SLOT_GLASSES && str_ieq(s, "glasses")) return GLASS_ROUND;
    return -1;
}

void outfit_default(outfit *o)
{
    memset(o, 0, sizeof *o);
    o->skin = rgb(0.96f, 0.80f, 0.66f);
    o->eyes = rgb(0.25f, 0.45f, 0.75f);
    o->style[SLOT_HAIR] = HAIR_PONYTAIL;     o->c1[SLOT_HAIR] = rgb(0.45f, 0.27f, 0.16f);
    o->style[SLOT_TOP] = TOP_HOODIE;         o->c1[SLOT_TOP] = rgb(0.85f, 0.35f, 0.40f); o->c2[SLOT_TOP] = rgb(0.95f, 0.95f, 0.95f);
    o->style[SLOT_BOTTOM] = BOT_JEANS;       o->c1[SLOT_BOTTOM] = rgb(0.25f, 0.35f, 0.62f);
    o->style[SLOT_SHOES] = SHOE_SNEAKERS;    o->c1[SLOT_SHOES] = rgb(0.95f, 0.95f, 0.95f); o->c2[SLOT_SHOES] = rgb(0.80f, 0.25f, 0.25f);
    o->style[SLOT_HAT] = HAT_NONE;           o->c1[SLOT_HAT] = rgb(0.2f, 0.2f, 0.25f);
    o->style[SLOT_GLASSES] = GLASS_NONE;     o->c1[SLOT_GLASSES] = rgb(0.1f, 0.1f, 0.12f);
    o->style[SLOT_ACCESSORY] = ACC_NONE;     o->c1[SLOT_ACCESSORY] = rgb(0.9f, 0.7f, 0.2f);
}

/* ---------- verlet chains ---------- */

static void chain_setup(chain *c, vec2 root, int n, float seg)
{
    c->n = n;
    c->seg = seg;
    for (int i = 0; i < n; i++) {
        c->p[i] = v2(root.x, root.y + seg * (float)i);
        c->prev[i] = c->p[i];
    }
    c->init = true;
}

static void chain_step(chain *c, vec2 root, float dt, vec2 gravity, float damping)
{
    c->p[0] = root;
    c->prev[0] = root;
    for (int i = 1; i < c->n; i++) {
        vec2 v = v2mul(v2sub(c->p[i], c->prev[i]), damping);
        c->prev[i] = c->p[i];
        c->p[i] = v2add(v2add(c->p[i], v), v2mul(gravity, dt * dt));
    }
    for (int it = 0; it < 4; it++) {
        c->p[0] = root;
        for (int i = 1; i < c->n; i++) {
            vec2 d = v2sub(c->p[i], c->p[i - 1]);
            float l = v2len(d);
            if (l < 1e-4f) continue;
            c->p[i] = v2add(c->p[i - 1], v2mul(d, c->seg / l));
        }
    }
}

void fig_update_physics(figure *f, float dt)
{
    if (dt <= 0) return;
    const skeleton *k = &f->sk;
    float s = k->s;
    vec2 g = v2(0, 2400.0f * s / 1.4f * 0.5f);
    vec2 head_up = fig_rotv(v2(0, -1), -k->head_rot);

    /* ponytails / twintails hang from the sides or back of the head */
    for (int i = 0; i < 2; i++) {
        float side = i == 0 ? -1.0f : 1.0f;
        vec2 root;
        if (f->of.style[SLOT_HAIR] == HAIR_TWINTAILS)
            root = v2add(k->head, v2add(v2mul(fig_rotv(v2(side * 1.0f, 0), -k->head_rot), U_HEAD_R * 0.95f * s), v2mul(head_up, U_HEAD_R * 0.3f * s)));
        else
            root = v2add(k->head, v2add(v2mul(fig_rotv(v2((float)-f->dir, 0), -k->head_rot), U_HEAD_R * 0.9f * s), v2mul(head_up, U_HEAD_R * 0.5f * s)));
        if (!f->ponytail[i].init) chain_setup(&f->ponytail[i], root, 6, 9.0f * s);
        f->ponytail[i].seg = 9.0f * s;
        chain_step(&f->ponytail[i], root, dt, g, 0.985f);
    }

    /* scarf tail at the neck */
    {
        vec2 root = v2add(k->neck, v2(-(float)f->dir * 6.0f * s, 3.0f * s));
        if (!f->scarf.init) chain_setup(&f->scarf, root, 5, 9.0f * s);
        f->scarf.seg = 9.0f * s;
        chain_step(&f->scarf, root, dt, g, 0.98f);
    }
}
