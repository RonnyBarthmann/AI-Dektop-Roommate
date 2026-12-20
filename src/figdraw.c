/* figdraw.c - vector rendering of the figure (limbs as tubes, clothes deform with the bones) */
#include "figure.h"
#include "figure_priv.h"

#define OUTLINE_COL 0.14f, 0.09f, 0.11f

/* ---------- primitives ---------- */

static void set_col(cairo_t *cr, color c) { cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a); }

static void capsule_path(cairo_t *cr, vec2 a, vec2 b, float ra, float rb)
{
    float th = atan2f(b.y - a.y, b.x - a.x);
    cairo_new_sub_path(cr);
    cairo_arc(cr, a.x, a.y, ra, th + (float)M_PI / 2, th + 1.5f * (float)M_PI);
    cairo_arc(cr, b.x, b.y, rb, th - (float)M_PI / 2, th + (float)M_PI / 2);
    cairo_close_path(cr);
}

/* filled chain of capsules with outline (outline pass first, then fill, so inner joints stay clean) */
static void tube(cairo_t *cr, const vec2 *p, const float *r, int n, color fill, float ow, bool outline)
{
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 0 && !outline) continue;
        for (int i = 0; i + 1 < n; i++) capsule_path(cr, p[i], p[i + 1], r[i], r[i + 1]);
        if (pass == 0) {
            cairo_set_source_rgba(cr, OUTLINE_COL, fill.a);
            cairo_set_line_width(cr, ow * 2.0f);
            cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
            cairo_stroke_preserve(cr);
            cairo_fill(cr);
        } else {
            set_col(cr, fill);
            cairo_fill(cr);
        }
    }
}

static void circle_fill(cairo_t *cr, vec2 c, float r, color fill, float ow)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, c.x, c.y, r, 0, 2 * M_PI);
    set_col(cr, fill);
    if (ow > 0) {
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, fill.a);
        cairo_set_line_width(cr, ow);
        cairo_stroke(cr);
    } else cairo_fill(cr);
}

static vec2 lerp2(vec2 a, vec2 b, float t) { return v2lerp(a, b, t); }

static vec2 unit(vec2 v)
{
    float l = v2len(v);
    return l > 1e-5f ? v2(v.x / l, v.y / l) : v2(0, -1);
}
static vec2 right_of(vec2 up) { return v2(-up.y, up.x); }

/* ---------- limbs ---------- */

static void draw_arm(cairo_t *cr, const figure *f, int i)
{
    const skeleton *k = &f->sk;
    const outfit *o = &f->of;
    float s = k->s;
    float ow = 1.5f * s;
    vec2 sh = k->shoulder[i], el = k->elbow[i], ha = k->hand[i];
    vec2 skin_p[3] = { sh, el, ha };
    float skin_r[3] = { 6.3f * s, 5.4f * s, 4.5f * s };
    tube(cr, skin_p, skin_r, 3, o->skin, ow, true);

    int top = o->style[SLOT_TOP];
    color tc = o->c1[SLOT_TOP];
    if (top == TOP_TSHIRT || top == TOP_DRESS) {
        vec2 p[2] = { sh, lerp2(sh, el, 0.62f) };
        float r[2] = { 8.4f * s, 7.4f * s };
        tube(cr, p, r, 2, tc, ow, true);
    } else if (top == TOP_LONGSLEEVE || top == TOP_HOODIE) {
        float w = top == TOP_HOODIE ? 1.12f : 1.0f;
        vec2 p[3] = { sh, el, lerp2(el, ha, 0.90f) };
        float r[3] = { 8.6f * s * w, 7.0f * s * w, 6.1f * s * w };
        tube(cr, p, r, 3, tc, ow, true);
        if (top == TOP_HOODIE) {          /* cuff */
            vec2 c[2] = { lerp2(el, ha, 0.80f), lerp2(el, ha, 0.92f) };
            float cr_[2] = { 6.6f * s, 6.6f * s };
            tube(cr, c, cr_, 2, o->c2[SLOT_TOP], ow * 0.8f, true);
        }
    }
    circle_fill(cr, ha, 5.0f * s, o->skin, ow);
}

static void draw_leg(cairo_t *cr, const figure *f, int i)
{
    const skeleton *k = &f->sk;
    const outfit *o = &f->of;
    float s = k->s;
    float ow = 1.5f * s;
    vec2 hi = k->hip[i], kn = k->knee[i], an = k->ankle[i];
    vec2 sp[3] = { hi, kn, an };
    float sr[3] = { 9.2f * s, 7.4f * s, 5.6f * s };
    tube(cr, sp, sr, 3, o->skin, ow, true);

    /* foot */
    vec2 fp[2] = { an, k->toe[i] };
    float fr[2] = { 5.6f * s, 4.6f * s };
    tube(cr, fp, fr, 2, o->skin, ow, true);

    int bot = o->style[SLOT_BOTTOM];
    int top = o->style[SLOT_TOP];
    color bc = o->c1[SLOT_BOTTOM];
    if (bot == BOT_JEANS && top != TOP_DRESS) {
        vec2 p[3] = { hi, kn, lerp2(kn, an, 0.96f) };
        float r[3] = { 10.8f * s, 8.8f * s, 7.8f * s };
        tube(cr, p, r, 3, bc, ow, true);
        /* turn-up */
        vec2 c[2] = { lerp2(kn, an, 0.84f), lerp2(kn, an, 0.97f) };
        float cr_[2] = { 8.0f * s, 8.0f * s };
        tube(cr, c, cr_, 2, color_shade(bc, 0.18f), ow * 0.7f, true);
    } else if (bot == BOT_SHORTS && top != TOP_DRESS) {
        vec2 p[2] = { hi, lerp2(hi, kn, 0.62f) };
        float r[2] = { 10.8f * s, 10.0f * s };
        tube(cr, p, r, 2, bc, ow, true);
    }

    int sh = o->style[SLOT_SHOES];
    if (sh != SHOE_NONE) {
        vec2 heel = k->heel[i];
        vec2 p[2] = { lerp2(heel, an, 0.5f), k->toe[i] };
        float r[2] = { 7.2f * s, 5.8f * s };
        if (sh == SHOE_BOOTS) {
            vec2 sp2[2] = { lerp2(an, kn, 0.42f), an };
            float sr2[2] = { 7.6f * s, 7.6f * s };
            tube(cr, sp2, sr2, 2, o->c1[SLOT_SHOES], ow, true);
        }
        tube(cr, p, r, 2, o->c1[SLOT_SHOES], ow, true);
        /* sole + toe cap */
        vec2 sole = v2sub(k->toe[i], p[0]);
        vec2 n = unit(sole);
        vec2 nrm = v2(-n.y, n.x);
        if (nrm.y < 0) nrm = v2mul(nrm, -1);          /* pointing downwards on screen */
        vec2 a = v2add(p[0], v2mul(nrm, 5.3f * s)), b = v2add(p[1], v2mul(nrm, 4.4f * s));
        cairo_move_to(cr, a.x, a.y);
        cairo_line_to(cr, b.x, b.y);
        set_col(cr, o->c2[SLOT_SHOES]);
        cairo_set_line_width(cr, 2.6f * s);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_stroke(cr);
    }
}

/* ---------- torso ---------- */

static void draw_skirt(cairo_t *cr, const figure *f, color c)
{
    const skeleton *k = &f->sk;
    float s = k->s;
    vec2 up = unit(v2sub(k->chest, k->pelvis));
    vec2 rt = right_of(up);
    vec2 wl = v2add(k->pelvis, v2mul(rt, -12.5f * s));
    vec2 wr = v2add(k->pelvis, v2mul(rt, 12.5f * s));
    vec2 m0 = lerp2(k->hip[0], k->knee[0], 0.62f), m1 = lerp2(k->hip[1], k->knee[1], 0.62f);
    vec2 hl = v2add(m0, v2mul(v2sub(m0, k->hip[1]), 0.0f));
    vec2 hr = m1;
    /* make the outer edges flare away from the body centre */
    vec2 cen = lerp2(m0, m1, 0.5f);
    vec2 dl = unit(v2sub(hl, cen)), dr = unit(v2sub(hr, cen));
    if (v2len(v2sub(hl, hr)) < 4.0f * s) { dl = v2mul(rt, -1); dr = rt; }
    hl = v2add(hl, v2mul(dl, 9.5f * s));
    hr = v2add(hr, v2mul(dr, 9.5f * s));
    float sway = 3.0f * s * sinf(f->idle_t * 1.7f);
    vec2 low = v2add(v2add(cen, v2mul(v2mul(up, -1), 0)), v2(sway, 9.0f * s));
    cairo_new_sub_path(cr);
    cairo_move_to(cr, wl.x, wl.y);
    cairo_line_to(cr, hl.x, hl.y);
    cairo_curve_to(cr, hl.x * 0.7f + low.x * 0.3f, low.y + 3.0f * s, hr.x * 0.7f + low.x * 0.3f, low.y + 3.0f * s, hr.x, hr.y);
    cairo_line_to(cr, wr.x, wr.y);
    cairo_close_path(cr);
    set_col(cr, c);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, OUTLINE_COL, 1);
    cairo_set_line_width(cr, 1.5f * s);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke(cr);
}

static void draw_torso(cairo_t *cr, const figure *f)
{
    const skeleton *k = &f->sk;
    const outfit *o = &f->of;
    float s = k->s;
    float ow = 1.5f * s;
    vec2 up = unit(v2sub(k->chest, k->pelvis));
    vec2 p[3] = { k->pelvis, lerp2(k->pelvis, k->chest, 0.55f), k->chest };
    float r[3] = { 12.5f * s, 12.0f * s, 14.5f * s };
    tube(cr, p, r, 3, o->skin, ow, true);

    int top = o->style[SLOT_TOP], bot = o->style[SLOT_BOTTOM];
    /* skirt goes below the top, drawn first */
    if (top == TOP_DRESS) draw_skirt(cr, f, o->c1[SLOT_TOP]);
    else if (bot == BOT_SKIRT) draw_skirt(cr, f, o->c1[SLOT_BOTTOM]);
    else if (bot == BOT_JEANS || bot == BOT_SHORTS) {
        vec2 bp[2] = { k->pelvis, lerp2(k->pelvis, k->chest, 0.28f) };
        float br[2] = { 12.8f * s, 12.4f * s };
        tube(cr, bp, br, 2, o->c1[SLOT_BOTTOM], ow, true);
    }
    if (top != TOP_NONE) {
        float w = top == TOP_HOODIE ? 1.15f : (top == TOP_TANK ? 0.96f : 1.0f);
        vec2 tp[3] = { lerp2(k->pelvis, k->chest, 0.14f), lerp2(k->pelvis, k->chest, 0.6f), lerp2(k->chest, k->neck, 0.55f) };
        float tr[3] = { 13.6f * s * w, 13.0f * s * w, 15.8f * s * w };
        if (top == TOP_DRESS) { tr[0] = 12.6f * s; tr[1] = 12.0f * s; }
        tube(cr, tp, tr, 3, o->c1[SLOT_TOP], ow, true);
        if (top == TOP_HOODIE) {                       /* drawstrings and pocket line */
            vec2 rt = right_of(up);
            vec2 nk = lerp2(k->chest, k->neck, 0.2f);
            for (int i = -1; i <= 1; i += 2) {
                vec2 a = v2add(nk, v2mul(rt, 4.0f * s * (float)i));
                vec2 b = v2add(lerp2(k->chest, k->pelvis, 0.3f), v2mul(rt, 4.5f * s * (float)i));
                cairo_move_to(cr, a.x, a.y);
                cairo_line_to(cr, b.x, b.y);
                set_col(cr, o->c2[SLOT_TOP]);
                cairo_set_line_width(cr, 1.8f * s);
                cairo_stroke(cr);
            }
        }
    }
    /* neck */
    vec2 np[2] = { k->chest, k->neck };
    float nr[2] = { 5.2f * s, 4.8f * s };
    (void)np; (void)nr;
}

/* ---------- head ---------- */

static void heart_path(cairo_t *cr, float x, float y, float sz)
{
    cairo_move_to(cr, x, y + sz * 0.9f);
    cairo_curve_to(cr, x - sz * 1.6f, y - sz * 0.2f, x - sz * 0.7f, y - sz * 1.1f, x, y - sz * 0.35f);
    cairo_curve_to(cr, x + sz * 0.7f, y - sz * 1.1f, x + sz * 1.6f, y - sz * 0.2f, x, y + sz * 0.9f);
    cairo_close_path(cr);
}

static void draw_eye(cairo_t *cr, const figure *f, float ex, float ey, float R, float width_scale, bool is_near)
{
    const outfit *o = &f->of;
    float ew = 0.21f * R * width_scale, eh = 0.31f * R;
    float open = f->eye_cur;
    float ow = 1.3f * f->scale;
    if (f->hearts > 0.5f) {
        heart_path(cr, ex, ey, 0.30f * R * width_scale);
        cairo_set_source_rgba(cr, 0.92f, 0.2f, 0.35f, 1);
        cairo_fill(cr);
        return;
    }
    bool wink = f->wink && is_near;
    if (open < 0.22f || wink) {                        /* closed eye: arc */
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_set_line_width(cr, 2.2f * f->scale);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        float up = (wink || f->smile > 0.6f) ? -0.18f * R : 0.10f * R;
        cairo_move_to(cr, ex - ew * 1.1f, ey);
        cairo_curve_to(cr, ex - ew * 0.5f, ey + up, ex + ew * 0.5f, ey + up, ex + ew * 1.1f, ey);
        cairo_stroke(cr);
        return;
    }
    float h = eh * clampf(open, 0.1f, 1.2f);
    cairo_save(cr);
    cairo_translate(cr, ex, ey);
    cairo_scale(cr, ew, h);
    cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
    cairo_restore(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, OUTLINE_COL, 1);
    cairo_set_line_width(cr, ow);
    cairo_stroke(cr);
    /* iris follows gaze */
    float gx = f->gaze.x * ew * 0.45f, gy = f->gaze.y * h * 0.35f;
    cairo_save(cr);
    cairo_translate(cr, ex + gx, ey + gy);
    cairo_scale(cr, ew * 0.72f, h * 0.84f);
    cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
    cairo_restore(cr);
    set_col(cr, o->eyes);
    cairo_fill(cr);
    cairo_save(cr);
    cairo_translate(cr, ex + gx, ey + gy);
    cairo_scale(cr, ew * 0.38f, h * 0.5f);
    cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
    cairo_restore(cr);
    cairo_set_source_rgba(cr, 0.05f, 0.05f, 0.1f, 1);
    cairo_fill(cr);
    cairo_arc(cr, ex + gx - ew * 0.28f, ey + gy - h * 0.32f, ew * 0.2f, 0, 2 * M_PI);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.95f);
    cairo_fill(cr);
    /* upper lid line */
    cairo_save(cr);
    cairo_translate(cr, ex, ey);
    cairo_scale(cr, ew, h);
    cairo_arc(cr, 0, 0, 1.0, M_PI * 1.05, M_PI * 1.95);
    cairo_restore(cr);
    cairo_set_source_rgba(cr, OUTLINE_COL, 1);
    cairo_set_line_width(cr, 2.0f * f->scale);
    cairo_stroke(cr);
}

static void hair_back(cairo_t *cr, const figure *f, float R)
{
    const outfit *o = &f->of;
    color hc = o->c1[SLOT_HAIR];
    float ow = 1.5f * f->scale;
    int st = o->style[SLOT_HAIR];
    if (st == HAIR_LONG || st == HAIR_BOB) {
        float bottom = st == HAIR_LONG ? 2.5f * R : 1.15f * R;
        cairo_new_sub_path(cr);
        cairo_move_to(cr, -R * 1.08f, -R * 0.2f);
        cairo_line_to(cr, -R * 1.12f, bottom);
        cairo_curve_to(cr, -R * 0.6f, bottom + R * 0.2f, R * 0.6f, bottom + R * 0.2f, R * 1.12f, bottom);
        cairo_line_to(cr, R * 1.08f, -R * 0.2f);
        cairo_close_path(cr);
        set_col(cr, color_shade(hc, -0.12f));
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_set_line_width(cr, ow);
        cairo_stroke(cr);
    } else if (st == HAIR_BUN) {
        circle_fill(cr, v2(-R * 0.15f * 0 + (f->face >= 0 ? -R * 0.55f : R * 0.55f), -R * 1.2f), R * 0.38f, hc, ow);
    }
}

static void hair_front(cairo_t *cr, const figure *f, float R)
{
    const outfit *o = &f->of;
    color hc = o->c1[SLOT_HAIR];
    float ow = 1.5f * f->scale;
    if (o->style[SLOT_HAIR] == HAIR_NONE) return;
    float sh = f->face * R * 0.12f;
    cairo_new_sub_path(cr);
    cairo_arc(cr, 0, 0, R * 1.05f, M_PI * 0.93f, M_PI * 2.07f);
    cairo_line_to(cr, R * 0.95f + sh, -R * 0.15f);
    cairo_curve_to(cr, R * 0.7f + sh, -R * 0.05f, R * 0.55f + sh, -R * 0.55f, R * 0.25f + sh, -R * 0.52f);
    cairo_curve_to(cr, R * 0.1f + sh, -R * 0.2f, -R * 0.15f + sh, -R * 0.62f, -R * 0.35f + sh, -R * 0.45f);
    cairo_curve_to(cr, -R * 0.5f + sh, -R * 0.1f, -R * 0.8f + sh, -R * 0.35f, -R * 0.95f + sh, -R * 0.1f);
    cairo_close_path(cr);
    set_col(cr, hc);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, OUTLINE_COL, 1);
    cairo_set_line_width(cr, ow);
    cairo_stroke(cr);
    /* shine */
    cairo_arc(cr, -R * 0.2f + sh, -R * 0.5f, R * 0.42f, M_PI * 1.2f, M_PI * 1.5f);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.28f);
    cairo_set_line_width(cr, 3.0f * f->scale);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_stroke(cr);
}

static void draw_hat(cairo_t *cr, const figure *f, float R)
{
    const outfit *o = &f->of;
    float ow = 1.5f * f->scale;
    color c = o->c1[SLOT_HAT];
    float sh = f->face * R * 0.10f;
    switch (o->style[SLOT_HAT]) {
    case HAT_BEANIE:
        cairo_new_sub_path(cr);
        cairo_arc(cr, sh, -R * 0.1f, R * 1.1f, M_PI * 1.02f, M_PI * 1.98f);
        cairo_close_path(cr);
        set_col(cr, c);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_set_line_width(cr, ow);
        cairo_stroke(cr);
        cairo_rectangle(cr, sh - R * 1.1f, -R * 0.35f, R * 2.2f, R * 0.28f);
        set_col(cr, color_shade(c, 0.18f));
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_stroke(cr);
        circle_fill(cr, v2(sh, -R * 1.22f), R * 0.2f, color_shade(c, 0.35f), ow);
        break;
    case HAT_CAP: {
        cairo_new_sub_path(cr);
        cairo_arc(cr, sh, -R * 0.1f, R * 1.08f, M_PI * 1.0f, M_PI * 2.0f);
        cairo_close_path(cr);
        set_col(cr, c);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_set_line_width(cr, ow);
        cairo_stroke(cr);
        float dir = f->face >= 0 ? 1.0f : -1.0f;
        cairo_move_to(cr, sh + dir * R * 0.4f, -R * 0.12f);
        cairo_curve_to(cr, sh + dir * R * 1.1f, -R * 0.2f, sh + dir * R * 1.6f, -R * 0.05f, sh + dir * R * 1.6f, R * 0.05f);
        cairo_curve_to(cr, sh + dir * R * 1.2f, R * 0.02f, sh + dir * R * 0.8f, -R * 0.02f, sh + dir * R * 0.4f, 0);
        cairo_close_path(cr);
        set_col(cr, color_shade(c, -0.15f));
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_stroke(cr);
        break;
    }
    case HAT_CATEARS:
        for (int i = -1; i <= 1; i += 2) {
            float x = sh + (float)i * R * 0.62f;
            cairo_move_to(cr, x - R * 0.34f, -R * 0.78f);
            cairo_line_to(cr, x + (float)i * R * 0.08f, -R * 1.5f);
            cairo_line_to(cr, x + R * 0.34f, -R * 0.9f);
            cairo_close_path(cr);
            set_col(cr, c);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, OUTLINE_COL, 1);
            cairo_set_line_width(cr, ow);
            cairo_stroke(cr);
            cairo_move_to(cr, x - R * 0.17f, -R * 0.9f);
            cairo_line_to(cr, x + (float)i * R * 0.07f, -R * 1.27f);
            cairo_line_to(cr, x + R * 0.18f, -R * 0.95f);
            cairo_close_path(cr);
            set_col(cr, o->c2[SLOT_HAT].a > 0 ? o->c2[SLOT_HAT] : rgb(0.95f, 0.6f, 0.7f));
            cairo_fill(cr);
        }
        break;
    default: break;
    }
}

static void draw_head(cairo_t *cr, const figure *f)
{
    const skeleton *k = &f->sk;
    const outfit *o = &f->of;
    float s = k->s;
    float R = U_HEAD_R * s;
    float ow = 1.6f * s;
    float face = clampf(f->face, -1.0f, 1.0f);

    cairo_save(cr);
    cairo_translate(cr, k->head.x, k->head.y);
    cairo_rotate(cr, k->head_rot + f->face_shake * 0.12f);

    /* hood behind head */
    if (o->style[SLOT_TOP] == TOP_HOODIE) {
        circle_fill(cr, v2(-face * R * 0.15f, R * 0.95f), R * 0.62f, color_shade(o->c1[SLOT_TOP], -0.08f), ow);
    }
    hair_back(cr, f, R);

    /* ponytail chains are drawn in world space by the caller (see draw_tails) */

    /* face base: ellipse slightly narrower than tall */
    cairo_save(cr);
    cairo_scale(cr, 1.0, 1.04);
    cairo_arc(cr, 0, 0, R, 0, 2 * M_PI);
    cairo_restore(cr);
    set_col(cr, o->skin);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, OUTLINE_COL, 1);
    cairo_set_line_width(cr, ow);
    cairo_stroke(cr);

    /* ear on the side that is turned away from the view */
    {
        float ex = -face * R * 0.95f;
        if (fabsf(face) > 0.25f) circle_fill(cr, v2(ex, R * 0.12f), R * 0.17f, o->skin, ow * 0.9f);
    }

    /* blush */
    if (f->blush > 0.02f) {
        for (int i = -1; i <= 1; i += 2) {
            float bx = face * R * 0.42f + (float)i * R * 0.46f * (1 - 0.3f * fabsf(face));
            cairo_save(cr);
            cairo_translate(cr, bx, R * 0.44f);
            cairo_scale(cr, R * 0.2f, R * 0.12f);
            cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
            cairo_restore(cr);
            cairo_set_source_rgba(cr, 1.0f, 0.35f, 0.4f, 0.55f * f->blush);
            cairo_fill(cr);
        }
    }

    /* eyes */
    float ecx = face * R * 0.36f;
    float espread = R * 0.40f * (1 - 0.35f * fabsf(face));
    float ey = R * 0.08f;
    float farw = 1 - 0.35f * fabsf(face), neare = 1 + 0.08f * fabsf(face);
    float lx = ecx - espread, rx = ecx + espread;
    bool right_is_near = face < 0;       /* the near eye lies opposite to the facing direction */
    draw_eye(cr, f, lx, ey, R, right_is_near ? farw : neare, !right_is_near);
    draw_eye(cr, f, rx, ey, R, right_is_near ? neare : farw, right_is_near);

    /* eyebrows */
    cairo_set_source_rgba(cr, o->c1[SLOT_HAIR].r * 0.6f, o->c1[SLOT_HAIR].g * 0.6f, o->c1[SLOT_HAIR].b * 0.6f, 1);
    cairo_set_line_width(cr, 2.4f * s);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    for (int side = 0; side < 2; side++) {
        float bx = side == 0 ? lx : rx;
        float raise = (side == 0 ? f->brow_l : f->brow_r) * R * 0.22f;
        float yb = ey - R * 0.40f - raise;
        float inner = side == 0 ? 1.0f : -1.0f;       /* inner end is toward the face centre */
        float tilt = f->brow_tilt * R * 0.16f;
        float w = R * 0.24f * (side == 0 ? (right_is_near ? farw : neare) : (right_is_near ? neare : farw));
        cairo_move_to(cr, bx - inner * w, yb + tilt * 0.9f * -1.0f * 0 + tilt * 0.0f + (f->brow_tilt < 0 ? -tilt : tilt) * 0);
        /* tilt>0 (sad): inner end up; tilt<0 (angry): inner end down */
        cairo_move_to(cr, bx - inner * w, yb + tilt * 0.8f);
        cairo_line_to(cr, bx + inner * w, yb - tilt * 0.8f);
        cairo_stroke(cr);
    }

    /* nose */
    cairo_set_source_rgba(cr, 0.55f, 0.32f, 0.25f, 0.8f);
    cairo_set_line_width(cr, 1.6f * s);
    cairo_move_to(cr, ecx - R * 0.03f, R * 0.33f);
    cairo_line_to(cr, ecx + face * R * 0.06f + R * 0.02f, R * 0.40f);
    cairo_stroke(cr);

    /* mouth */
    float mx = ecx, my = R * 0.62f, mw = R * 0.26f * (1 - 0.25f * fabsf(face));
    float curve = f->smile * R * 0.22f;
    float mo = f->mouth_open;
    cairo_set_line_width(cr, 2.0f * s);
    if (mo > 0.08f) {
        float h = R * 0.30f * mo;
        cairo_new_sub_path(cr);
        cairo_move_to(cr, mx - mw, my);
        cairo_curve_to(cr, mx - mw * 0.6f, my + curve * 0.4f, mx + mw * 0.6f, my + curve * 0.4f, mx + mw, my);
        cairo_curve_to(cr, mx + mw * 0.7f, my + h * 1.6f + curve * 0.5f, mx - mw * 0.7f, my + h * 1.6f + curve * 0.5f, mx - mw, my);
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, 0.55f, 0.15f, 0.2f, 1);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_stroke(cr);
        if (mo > 0.3f) {                              /* tongue */
            cairo_save(cr);
            cairo_translate(cr, mx, my + h * 0.95f);
            cairo_scale(cr, mw * 0.5f, h * 0.28f);
            cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
            cairo_restore(cr);
            cairo_set_source_rgba(cr, 0.95f, 0.45f, 0.5f, 0.9f);
            cairo_fill(cr);
        }
    } else {
        cairo_set_source_rgba(cr, OUTLINE_COL, 1);
        cairo_move_to(cr, mx - mw, my);
        cairo_curve_to(cr, mx - mw * 0.5f, my + curve, mx + mw * 0.5f, my + curve, mx + mw, my);
        cairo_stroke(cr);
    }

    /* glasses */
    int g = o->style[SLOT_GLASSES];
    if (g != GLASS_NONE) {
        cairo_set_line_width(cr, 2.0f * s);
        float gr = R * 0.30f;
        for (int side = 0; side < 2; side++) {
            float gx = side == 0 ? lx : rx;
            float wscale = side == 0 ? (right_is_near ? farw : neare) : (right_is_near ? neare : farw);
            cairo_save(cr);
            cairo_translate(cr, gx, ey);
            cairo_scale(cr, wscale, 1);
            if (g == GLASS_SQUARE) cairo_rectangle(cr, -gr, -gr * 0.8f, gr * 2, gr * 1.6f);
            else cairo_arc(cr, 0, 0, gr, 0, 2 * M_PI);
            cairo_restore(cr);
            if (g == GLASS_SUN) { cairo_set_source_rgba(cr, 0.05f, 0.05f, 0.08f, 0.88f); cairo_fill_preserve(cr); }
            set_col(cr, o->c1[SLOT_GLASSES]);
            cairo_stroke(cr);
        }
        cairo_move_to(cr, lx + gr * 0.9f, ey);
        cairo_line_to(cr, rx - gr * 0.9f, ey);
        cairo_stroke(cr);
    }

    hair_front(cr, f, R);
    draw_hat(cr, f, R);

    /* headphones */
    if (o->style[SLOT_ACCESSORY] == ACC_HEADPHONES) {
        cairo_arc(cr, 0, 0, R * 1.12f, M_PI * 1.05f, M_PI * 1.95f);
        set_col(cr, o->c1[SLOT_ACCESSORY]);
        cairo_set_line_width(cr, 4.0f * s);
        cairo_stroke(cr);
        for (int i = -1; i <= 1; i += 2) {
            float x = (float)i * R * 1.04f - face * R * 0.1f * (float)i;
            cairo_save(cr);
            cairo_translate(cr, x, R * 0.12f);
            cairo_scale(cr, R * 0.2f, R * 0.34f);
            cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
            cairo_restore(cr);
            set_col(cr, o->c1[SLOT_ACCESSORY]);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, OUTLINE_COL, 1);
            cairo_set_line_width(cr, ow);
            cairo_stroke(cr);
        }
    }
    if (o->style[SLOT_ACCESSORY] == ACC_BOW) {
        float bx = -face * R * 0.0f + (face >= 0 ? -R * 0.7f : R * 0.7f), by = -R * 0.85f;
        for (int i = -1; i <= 1; i += 2) {
            cairo_move_to(cr, bx, by);
            cairo_line_to(cr, bx + (float)i * R * 0.5f, by - R * 0.28f);
            cairo_line_to(cr, bx + (float)i * R * 0.5f, by + R * 0.28f);
            cairo_close_path(cr);
            set_col(cr, o->c1[SLOT_ACCESSORY]);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, OUTLINE_COL, 1);
            cairo_set_line_width(cr, ow);
            cairo_stroke(cr);
        }
        circle_fill(cr, v2(bx, by), R * 0.14f, color_shade(o->c1[SLOT_ACCESSORY], -0.15f), ow);
    }
    cairo_restore(cr);
}

/* hair tails and scarf are drawn in world space from the verlet chains */
static void draw_chain_tube(cairo_t *cr, const chain *c, float r0, float r1, color col, float ow)
{
    if (!c->init || c->n < 2) return;
    vec2 p[CHAIN_MAX];
    float r[CHAIN_MAX];
    for (int i = 0; i < c->n; i++) {
        p[i] = c->p[i];
        r[i] = lerpf(r0, r1, (float)i / (float)(c->n - 1));
    }
    tube(cr, p, r, c->n, col, ow, true);
}

static void draw_tails_back(cairo_t *cr, const figure *f)
{
    int st = f->of.style[SLOT_HAIR];
    float s = f->sk.s;
    if (st == HAIR_PONYTAIL) {
        draw_chain_tube(cr, &f->ponytail[0], 7.0f * s, 2.0f * s, f->of.c1[SLOT_HAIR], 1.5f * s);
    } else if (st == HAIR_TWINTAILS) {
        draw_chain_tube(cr, &f->ponytail[0], 6.0f * s, 2.0f * s, f->of.c1[SLOT_HAIR], 1.5f * s);
        draw_chain_tube(cr, &f->ponytail[1], 6.0f * s, 2.0f * s, f->of.c1[SLOT_HAIR], 1.5f * s);
    }
}

static void draw_accessories_body(cairo_t *cr, const figure *f)
{
    const skeleton *k = &f->sk;
    const outfit *o = &f->of;
    float s = k->s;
    float ow = 1.5f * s;
    int a = o->style[SLOT_ACCESSORY];
    vec2 up = unit(v2sub(k->neck, k->chest));
    vec2 rt = right_of(up);
    if (a == ACC_SCARF) {
        vec2 c0 = v2add(k->neck, v2mul(rt, -8.0f * s)), c1 = v2add(k->neck, v2mul(rt, 8.0f * s));
        vec2 p[2] = { c0, c1 };
        float r[2] = { 6.0f * s, 6.0f * s };
        tube(cr, p, r, 2, o->c1[SLOT_ACCESSORY], ow, true);
        draw_chain_tube(cr, &f->scarf, 5.0f * s, 4.0f * s, o->c1[SLOT_ACCESSORY], ow);
    } else if (a == ACC_TIE) {
        vec2 a0 = lerp2(k->chest, k->neck, 0.8f);
        vec2 b0 = lerp2(k->chest, k->pelvis, 0.35f);
        vec2 p[2] = { a0, b0 };
        float r[2] = { 2.8f * s, 4.2f * s };
        tube(cr, p, r, 2, o->c1[SLOT_ACCESSORY], ow * 0.8f, true);
    }
}

/* ---------- main ---------- */

static void draw_zzz(cairo_t *cr, const figure *f)
{
    const skeleton *k = &f->sk;
    float s = k->s;
    for (int i = 0; i < 3; i++) {
        float ph = fmodf(f->idle_t * 0.5f + (float)i * 0.33f, 1.0f);
        float x = k->head.x + (30.0f + 18.0f * ph) * s * (float)f->dir + 6.0f * s * sinf(ph * 6.0f);
        float y = k->head.y - (30.0f + 50.0f * ph) * s;
        float sz = (10.0f + 10.0f * ph) * s;
        cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_ITALIC, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, sz);
        cairo_set_source_rgba(cr, 0.35f, 0.4f, 0.85f, 1.0f - ph);
        cairo_move_to(cr, x, y);
        cairo_show_text(cr, "z");
    }
}

void figure_draw(cairo_t *cr, figure *f)
{
    const skeleton *k = &f->sk;
    float s = k->s;

    /* contact shadow */
    if (f->mode == FM_FREE) {
        float air = clampf(f->lift / 60.0f, 0, 1);
        cairo_save(cr);
        cairo_translate(cr, f->x, f->ground_y - 1.0f);
        float w = (lerpf(46.0f, 30.0f, air)) * s * (figure_is_lying(f) ? 2.6f : 1.0f);
        cairo_scale(cr, w, 5.0f * s);
        cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
        cairo_restore(cr);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.20f * (1 - 0.6f * air));
        cairo_fill(cr);
    }

    draw_tails_back(cr, f);
    draw_arm(cr, f, 1);
    draw_leg(cr, f, 1);
    draw_leg(cr, f, 0);
    draw_torso(cr, f);
    /* neck */
    {
        vec2 np[2] = { k->chest, k->neck };
        float nr[2] = { 5.4f * s, 5.0f * s };
        tube(cr, np, nr, 2, f->of.skin, 1.5f * s, true);
        /* re-cover the top of the shirt collar */
    }
    draw_accessories_body(cr, f);
    draw_head(cr, f);
    draw_arm(cr, f, 0);

    if (f->emo == EMO_SLEEPY && figure_is_lying(f)) draw_zzz(cr, f);
}
