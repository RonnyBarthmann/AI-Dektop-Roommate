/* props.c - prop drawing API: parsing of draw commands and cairo rendering */
#include "props.h"
#include <ctype.h>

/* ---------- tokenizer ---------- */

/* splits line in place on whitespace; double/single quoted parts stay together (quotes removed) */
static int tokenize(char *s, char **tok, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s && isspace((unsigned char)*s)) s++;
        if (!*s) break;
        if (*s == '"' || *s == '\'') {
            char q = *s++;
            tok[n++] = s;
            while (*s && *s != q) s++;
            if (*s) *s++ = 0;
        } else {
            tok[n++] = s;
            /* key="quoted value" */
            while (*s && !isspace((unsigned char)*s)) {
                if (*s == '=' && (s[1] == '"' || s[1] == '\'')) {
                    char q = s[1];
                    memmove(s + 1, s + 2, strlen(s + 2) + 1);
                    s++;
                    while (*s && *s != q) s++;
                    if (*s) memmove(s, s + 1, strlen(s + 1) + 1);
                    break;
                }
                s++;
            }
            if (*s) *s++ = 0;
        }
    }
    return n;
}

static bool parse_num(const char *s, float *out)
{
    if (!s || !*s) return false;
    char *end;
    double d = strtod(s, &end);
    if (end == s) return false;
    if (*end && strcmp(end, "px") != 0 && strcmp(end, "deg") != 0 && strcmp(end, ",") != 0) return false;
    if (!isfinite(d)) return false;
    *out = clampf((float)d, -5000.0f, 5000.0f);
    return true;
}

/* ---------- prop lifecycle ---------- */

prop *prop_new(const char *name)
{
    prop *p = xcalloc(1, sizeof *p);
    size_t j = 0;
    for (size_t i = 0; name[i] && j < PROP_NAME_LEN - 1; i++) {
        unsigned char c = (unsigned char)name[i];
        if (isalnum(c) || c == '_' || c == '-') p->name[j++] = (char)tolower(c);
    }
    if (j == 0) str_copy(p->name, sizeof p->name, "thing");
    p->scale = 1.0f;
    p->alpha = 1.0f;
    p->layer = LAYER_BACK;
    p->facing = 1;
    p->minx = p->miny = 1e9f;
    p->maxx = p->maxy = -1e9f;
    return p;
}

void prop_free(prop *p)
{
    if (!p) return;
    for (int i = 0; i < p->nops; i++) { free(p->ops[i].pts); free(p->ops[i].text); }
    free(p->ops);
    free(p);
}

static void bbox_add(prop *p, float x, float y)
{
    if (x < p->minx) p->minx = x;
    if (x > p->maxx) p->maxx = x;
    if (y < p->miny) p->miny = y;
    if (y > p->maxy) p->maxy = y;
}

/* ---------- parsing ---------- */

static pat_type pat_from_name(const char *s)
{
    if (str_istarts(s, "stripe")) return PAT_STRIPES;
    if (str_istarts(s, "dot")) return PAT_DOTS;
    if (str_istarts(s, "check")) return PAT_CHECKS;
    if (str_istarts(s, "grid") || str_istarts(s, "plaid")) return PAT_GRID;
    return PAT_NONE;
}

static void apply_attr(drawop *op, const char *key, char *val, bool *fill_set, bool *stroke_set)
{
    color c;
    if (str_ieq(key, "fill") || str_ieq(key, "color") || str_ieq(key, "colour") || str_ieq(key, "bg")) {
        if (str_ieq(val, "none")) { op->has_fill = false; *fill_set = true; }
        else if (color_parse(val, &c)) { op->fill = c; op->has_fill = true; *fill_set = true; }
    } else if (str_ieq(key, "stroke") || str_ieq(key, "outline") || str_ieq(key, "border")) {
        if (str_ieq(val, "none")) { op->has_stroke = false; *stroke_set = true; }
        else if (color_parse(val, &c)) { op->stroke = c; op->has_stroke = true; *stroke_set = true; }
    } else if (str_ieq(key, "sw") || str_ieq(key, "width") || str_ieq(key, "stroke_width") || str_ieq(key, "lw")) {
        float v; if (parse_num(val, &v)) op->sw = clampf(v, 0.0f, 60.0f);
    } else if (str_ieq(key, "alpha") || str_ieq(key, "opacity")) {
        float v; if (parse_num(val, &v)) op->alpha = clampf(v, 0.0f, 1.0f);
    } else if (str_ieq(key, "r") || str_ieq(key, "radius") || str_ieq(key, "round")) {
        float v; if (parse_num(val, &v)) { op->radius = clampf(v, 0.0f, 500.0f); if (op->type == OP_RECT) op->type = OP_RRECT; }
    } else if (str_ieq(key, "size") || str_ieq(key, "fontsize")) {
        float v; if (parse_num(val, &v)) op->size = clampf(v, 4.0f, 400.0f);
    } else if (str_ieq(key, "rot") || str_ieq(key, "rotate") || str_ieq(key, "angle")) {
        float v; if (parse_num(val, &v)) op->rot = v;
    } else if (str_ieq(key, "lin") || str_ieq(key, "gradient") || str_ieq(key, "grad")) {
        char *parts[3] = { NULL, NULL, NULL };
        int np = 0;
        for (char *t = strtok(val, ","); t && np < 3; t = strtok(NULL, ",")) parts[np++] = t;
        if (np >= 2 && color_parse(parts[0], &op->g1) && color_parse(parts[1], &op->g2)) {
            op->grad = true;
            op->gangle = 90.0f;
            if (np == 3) parse_num(parts[2], &op->gangle);
            if (!*fill_set) { op->has_fill = true; op->fill = op->g1; *fill_set = true; }
        }
    } else if (str_ieq(key, "pattern") || str_ieq(key, "texture")) {
        char *parts[3] = { NULL, NULL, NULL };
        int np = 0;
        for (char *t = strtok(val, ","); t && np < 3; t = strtok(NULL, ",")) parts[np++] = t;
        if (np >= 1) {
            op->pat = pat_from_name(parts[0]);
            op->pcol = color_shade(op->has_fill ? op->fill : rgb(0.6f, 0.6f, 0.6f), -0.25f);
            if (np >= 2) color_parse(parts[1], &op->pcol);
            op->psize = 8.0f;
            if (np >= 3) { float v; if (parse_num(parts[2], &v)) op->psize = clampf(v, 2.0f, 100.0f); }
            if (!*fill_set) { op->has_fill = true; op->fill = rgb(0.85f, 0.85f, 0.85f); *fill_set = true; }
        }
    }
}

static bool parse_anchor_name(const char *s, anchor_id *id)
{
    if (str_ieq(s, "seat") || str_ieq(s, "sit")) { *id = ANCHOR_SEAT; return true; }
    if (str_ieq(s, "lie") || str_ieq(s, "bed") || str_ieq(s, "lay")) { *id = ANCHOR_LIE; return true; }
    if (str_ieq(s, "top") || str_ieq(s, "stand") || str_ieq(s, "surface")) { *id = ANCHOR_TOP; return true; }
    if (str_ieq(s, "hold") || str_ieq(s, "grip") || str_ieq(s, "handle")) { *id = ANCHOR_HOLD; return true; }
    return false;
}

bool prop_parse_line(prop *p, const char *line_in)
{
    char buf[1024];
    str_copy(buf, sizeof buf, line_in);
    char *tok[48];
    int nt = tokenize(buf, tok, 48);
    if (nt == 0) return true;
    char *cmd = tok[0];
    /* tolerate "rect:" and leading bullets */
    size_t cl = strlen(cmd);
    if (cl && cmd[cl - 1] == ':') cmd[cl - 1] = 0;

    if (str_ieq(cmd, "layer") && nt >= 2) {
        if (str_ieq(tok[1], "back") || str_ieq(tok[1], "behind")) p->layer = LAYER_BACK;
        else if (str_ieq(tok[1], "front") || str_ieq(tok[1], "over") || str_ieq(tok[1], "top")) p->layer = LAYER_FRONT;
        else p->layer = LAYER_BACK;
        return true;
    }
    if (str_ieq(cmd, "facing") && nt >= 2) {
        p->facing = str_ieq(tok[1], "left") ? -1 : 1;
        return true;
    }
    if (str_ieq(cmd, "anchor") && nt >= 4) {
        anchor_id id;
        float x, y;
        if (parse_anchor_name(tok[1], &id) && parse_num(tok[2], &x) && parse_num(tok[3], &y)) {
            p->anchor_set[id] = true;
            p->anchor[id] = v2(x, y);
            return true;
        }
        return false;
    }

    op_type type;
    int min_nums, max_nums;
    if (str_ieq(cmd, "rect") || str_ieq(cmd, "box") || str_ieq(cmd, "square")) { type = OP_RECT; min_nums = 4; max_nums = 4; }
    else if (str_ieq(cmd, "rrect") || str_ieq(cmd, "roundrect")) { type = OP_RRECT; min_nums = 4; max_nums = 4; }
    else if (str_ieq(cmd, "circle") || str_ieq(cmd, "dot")) { type = OP_CIRCLE; min_nums = 3; max_nums = 3; }
    else if (str_ieq(cmd, "ellipse") || str_ieq(cmd, "oval")) { type = OP_ELLIPSE; min_nums = 4; max_nums = 4; }
    else if (str_ieq(cmd, "line")) { type = OP_LINE; min_nums = 4; max_nums = 4; }
    else if (str_ieq(cmd, "poly") || str_ieq(cmd, "polygon") || str_ieq(cmd, "triangle")) { type = OP_POLY; min_nums = 6; max_nums = MAX_PROP_POINTS * 2; }
    else if (str_ieq(cmd, "curve") || str_ieq(cmd, "bezier") || str_ieq(cmd, "path")) { type = OP_CURVE; min_nums = 6; max_nums = 8; }
    else if (str_ieq(cmd, "arc")) { type = OP_ARC; min_nums = 5; max_nums = 5; }
    else if (str_ieq(cmd, "text") || str_ieq(cmd, "label")) { type = OP_TEXT; min_nums = 2; max_nums = 2; }
    else return false;

    if (p->nops >= MAX_PROP_OPS) { LOGW("prop '%s': too many draw ops", p->name); return true; }

    drawop op;
    memset(&op, 0, sizeof op);
    op.type = type;
    op.sw = (type == OP_LINE || type == OP_CURVE || type == OP_ARC) ? 3.0f : 0.0f;
    op.alpha = 1.0f;
    op.size = 20.0f;
    op.gangle = 90.0f;
    op.layer = p->layer;

    /* leading numbers */
    float nums[MAX_PROP_POINTS * 2];
    int nn = 0, ti = 1;
    while (ti < nt && nn < max_nums && parse_num(tok[ti], &nums[nn])) { nn++; ti++; }
    if (nn < min_nums) { LOGD("prop op '%s' needs %d numbers, got %d", cmd, min_nums, nn); return false; }

    if (type == OP_TEXT) {
        if (ti >= nt) return false;
        op.text = xstrdup(tok[ti++]);
    }
    if (type == OP_POLY) {
        if (nn % 2) nn--;
        op.npts = nn / 2;
        op.pts = xmalloc((size_t)op.npts * sizeof(vec2));
        for (int i = 0; i < op.npts; i++) op.pts[i] = v2(nums[i * 2], nums[i * 2 + 1]);
    } else {
        for (int i = 0; i < nn && i < 8; i++) op.p[i] = nums[i];
        if (type == OP_CURVE && nn == 6) {               /* quadratic -> cubic */
            float x1 = op.p[0], y1 = op.p[1], cx = op.p[2], cy = op.p[3], x2 = op.p[4], y2 = op.p[5];
            op.p[2] = x1 + 2.0f / 3.0f * (cx - x1); op.p[3] = y1 + 2.0f / 3.0f * (cy - y1);
            op.p[4] = x2 + 2.0f / 3.0f * (cx - x2); op.p[5] = y2 + 2.0f / 3.0f * (cy - y2);
            op.p[6] = x2; op.p[7] = y2;
            op.p[0] = x1; op.p[1] = y1;
        }
        if (type == OP_RECT || type == OP_RRECT) { if (op.p[2] < 0) { op.p[0] += op.p[2]; op.p[2] = -op.p[2]; } if (op.p[3] < 0) { op.p[1] += op.p[3]; op.p[3] = -op.p[3]; } }
        if (type == OP_CIRCLE) op.p[2] = fabsf(op.p[2]);
    }

    bool fill_set = false, stroke_set = false;
    for (; ti < nt; ti++) {
        char *eq = strchr(tok[ti], '=');
        if (eq) {
            *eq = 0;
            apply_attr(&op, tok[ti], eq + 1, &fill_set, &stroke_set);
        } else {
            color c;
            if (color_parse(tok[ti], &c)) {               /* bare colors: first fill, second stroke */
                if (!fill_set) { op.fill = c; op.has_fill = true; fill_set = true; }
                else if (!stroke_set) { op.stroke = c; op.has_stroke = true; stroke_set = true; }
            } else {
                float v;
                if (parse_num(tok[ti], &v) && type != OP_TEXT) op.sw = clampf(v, 0.0f, 60.0f);   /* trailing number = stroke width */
            }
        }
    }

    /* defaults */
    bool closed = !(type == OP_LINE || type == OP_CURVE || type == OP_ARC);
    if (type == OP_TEXT) {
        if (!op.has_fill) { op.has_fill = true; op.fill = rgb(0.1f, 0.1f, 0.1f); }
    } else if (closed) {
        if (!fill_set && !stroke_set) { op.has_fill = true; op.fill = rgb(0.6f, 0.6f, 0.62f); }
        if (op.has_stroke && op.sw <= 0) op.sw = 2.0f;
    } else {
        if (!op.has_stroke) {
            op.has_stroke = true;
            op.stroke = (fill_set && op.has_fill) ? op.fill : rgb(0.12f, 0.12f, 0.14f);
        }
        if (op.sw <= 0) op.sw = 3.0f;
    }

    /* bounding box (local, y up) */
    float pad = op.has_stroke ? op.sw * 0.5f : 0.0f;
    switch (type) {
    case OP_RECT: case OP_RRECT:
        bbox_add(p, op.p[0] - pad, op.p[1] - pad); bbox_add(p, op.p[0] + op.p[2] + pad, op.p[1] + op.p[3] + pad); break;
    case OP_CIRCLE:
        bbox_add(p, op.p[0] - op.p[2] - pad, op.p[1] - op.p[2] - pad); bbox_add(p, op.p[0] + op.p[2] + pad, op.p[1] + op.p[2] + pad); break;
    case OP_ARC:
        bbox_add(p, op.p[0] - op.p[2] - pad, op.p[1] - op.p[2] - pad); bbox_add(p, op.p[0] + op.p[2] + pad, op.p[1] + op.p[2] + pad); break;
    case OP_ELLIPSE:
        bbox_add(p, op.p[0] - op.p[2] - pad, op.p[1] - op.p[3] - pad); bbox_add(p, op.p[0] + op.p[2] + pad, op.p[1] + op.p[3] + pad); break;
    case OP_LINE:
        bbox_add(p, op.p[0] - pad, op.p[1] - pad); bbox_add(p, op.p[2] + pad, op.p[3] + pad);
        bbox_add(p, op.p[0] + pad, op.p[1] + pad); bbox_add(p, op.p[2] - pad, op.p[3] - pad); break;
    case OP_CURVE:
        for (int i = 0; i < 8; i += 2) bbox_add(p, op.p[i], op.p[i + 1]);
        break;
    case OP_POLY:
        for (int i = 0; i < op.npts; i++) {
            bbox_add(p, op.pts[i].x - pad, op.pts[i].y - pad);
            bbox_add(p, op.pts[i].x + pad, op.pts[i].y + pad);
        }
        break;
    case OP_TEXT:
        bbox_add(p, op.p[0], op.p[1] - op.size * 0.25f);
        bbox_add(p, op.p[0] + op.size * 0.6f * (float)strlen(op.text), op.p[1] + op.size); break;
    }

    p->ops = xrealloc(p->ops, (size_t)(p->nops + 1) * sizeof(drawop));
    p->ops[p->nops++] = op;
    return true;
}

void prop_finalize(prop *p)
{
    if (p->nops == 0 || p->minx > p->maxx) {
        p->minx = -20; p->maxx = 20; p->miny = 0; p->maxy = 40;
    }
    float cx = (p->minx + p->maxx) * 0.5f;
    if (!p->anchor_set[ANCHOR_TOP])  { p->anchor[ANCHOR_TOP]  = v2(cx, p->maxy); }
    if (!p->anchor_set[ANCHOR_SEAT]) { p->anchor[ANCHOR_SEAT] = v2(cx, p->maxy); }
    if (!p->anchor_set[ANCHOR_LIE])  { p->anchor[ANCHOR_LIE]  = v2(cx, p->maxy); }
    if (!p->anchor_set[ANCHOR_HOLD]) { p->anchor[ANCHOR_HOLD] = v2(cx, (p->miny + p->maxy) * 0.5f); }
}

/* ---------- geometry ---------- */

vec2 prop_to_world(const prop *p, vec2 l)
{
    return v2(p->pos.x + l.x * p->scale, p->pos.y - l.y * p->scale);
}

vec2 prop_anchor_world(const prop *p, anchor_id a) { return prop_to_world(p, p->anchor[a]); }

void prop_world_bbox(const prop *p, float *x0, float *y0, float *x1, float *y1)
{
    vec2 a = prop_to_world(p, v2(p->minx, p->maxy));
    vec2 b = prop_to_world(p, v2(p->maxx, p->miny));
    *x0 = fminf(a.x, b.x); *x1 = fmaxf(a.x, b.x);
    *y0 = fminf(a.y, b.y); *y1 = fmaxf(a.y, b.y);
}

bool prop_hit(const prop *p, float x, float y)
{
    float x0, y0, x1, y1;
    prop_world_bbox(p, &x0, &y0, &x1, &y1);
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
}

/* ---------- rendering ---------- */

static void set_color(cairo_t *cr, color c, float alpha)
{
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a * alpha);
}

static cairo_pattern_t *make_tile_pattern(const drawop *op, float alpha)
{
    int s = (int)clampf(op->psize, 2.0f, 100.0f);
    int w = s * 2, h = s * 2;
    cairo_surface_t *tile = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *t = cairo_create(tile);
    set_color(t, op->fill, alpha);
    cairo_paint(t);
    set_color(t, op->pcol, alpha);
    switch (op->pat) {
    case PAT_STRIPES: cairo_rectangle(t, 0, 0, w, s); cairo_fill(t); break;
    case PAT_DOTS:    cairo_arc(t, s, s, s * 0.45, 0, 2 * M_PI); cairo_fill(t); break;
    case PAT_CHECKS:  cairo_rectangle(t, 0, 0, s, s); cairo_rectangle(t, s, s, s, s); cairo_fill(t); break;
    case PAT_GRID:    cairo_rectangle(t, 0, 0, w, s * 0.25); cairo_rectangle(t, 0, 0, s * 0.25, h); cairo_fill(t); break;
    default: break;
    }
    cairo_destroy(t);
    cairo_pattern_t *pat = cairo_pattern_create_for_surface(tile);
    cairo_surface_destroy(tile);
    cairo_pattern_set_extend(pat, CAIRO_EXTEND_REPEAT);
    cairo_pattern_set_filter(pat, CAIRO_FILTER_NEAREST);
    return pat;
}

static void op_extent(const drawop *op, float *x0, float *y0, float *x1, float *y1)
{
    switch (op->type) {
    case OP_RECT: case OP_RRECT: *x0 = op->p[0]; *y0 = op->p[1]; *x1 = op->p[0] + op->p[2]; *y1 = op->p[1] + op->p[3]; break;
    case OP_CIRCLE: case OP_ARC: *x0 = op->p[0] - op->p[2]; *x1 = op->p[0] + op->p[2]; *y0 = op->p[1] - op->p[2]; *y1 = op->p[1] + op->p[2]; break;
    case OP_ELLIPSE: *x0 = op->p[0] - op->p[2]; *x1 = op->p[0] + op->p[2]; *y0 = op->p[1] - op->p[3]; *y1 = op->p[1] + op->p[3]; break;
    case OP_POLY: {
        *x0 = *y0 = 1e9f; *x1 = *y1 = -1e9f;
        for (int i = 0; i < op->npts; i++) {
            *x0 = fminf(*x0, op->pts[i].x); *x1 = fmaxf(*x1, op->pts[i].x);
            *y0 = fminf(*y0, op->pts[i].y); *y1 = fmaxf(*y1, op->pts[i].y);
        }
        break;
    }
    default: *x0 = op->p[0]; *y0 = op->p[1]; *x1 = op->p[2]; *y1 = op->p[3]; break;
    }
}

static void op_path(cairo_t *cr, const drawop *op)
{
    switch (op->type) {
    case OP_RECT: cairo_rectangle(cr, op->p[0], op->p[1], op->p[2], op->p[3]); break;
    case OP_RRECT: {
        double x = op->p[0], y = op->p[1], w = op->p[2], h = op->p[3];
        double r = fmin(op->radius, fmin(w, h) * 0.5);
        cairo_new_sub_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
        cairo_close_path(cr);
        break;
    }
    case OP_CIRCLE: cairo_new_sub_path(cr); cairo_arc(cr, op->p[0], op->p[1], op->p[2], 0, 2 * M_PI); break;
    case OP_ELLIPSE:
        cairo_save(cr);
        cairo_translate(cr, op->p[0], op->p[1]);
        cairo_scale(cr, fmax(op->p[2], 0.01), fmax(op->p[3], 0.01));
        cairo_new_sub_path(cr);
        cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
        cairo_restore(cr);
        break;
    case OP_LINE: cairo_move_to(cr, op->p[0], op->p[1]); cairo_line_to(cr, op->p[2], op->p[3]); break;
    case OP_POLY:
        for (int i = 0; i < op->npts; i++) {
            if (i == 0) cairo_move_to(cr, op->pts[i].x, op->pts[i].y);
            else cairo_line_to(cr, op->pts[i].x, op->pts[i].y);
        }
        cairo_close_path(cr);
        break;
    case OP_CURVE:
        cairo_move_to(cr, op->p[0], op->p[1]);
        cairo_curve_to(cr, op->p[2], op->p[3], op->p[4], op->p[5], op->p[6], op->p[7]);
        break;
    case OP_ARC: {
        double a0 = op->p[3] * M_PI / 180.0, a1 = op->p[4] * M_PI / 180.0;
        cairo_new_sub_path(cr);
        cairo_arc(cr, op->p[0], op->p[1], op->p[2], a0, a1);
        break;
    }
    default: break;
    }
}

void prop_draw(cairo_t *cr, const prop *p, prop_layer pass)
{
    float wob = p->wobble * sinf(p->wobble_t * 22.0f) * 0.06f;
    cairo_save(cr);
    cairo_translate(cr, p->pos.x, p->pos.y);
    cairo_rotate(cr, wob);
    cairo_scale(cr, p->scale, -p->scale);          /* local y points up */
    for (int i = 0; i < p->nops; i++) {
        const drawop *op = &p->ops[i];
        if (op->layer != pass) continue;
        float alpha = op->alpha * p->alpha;
        cairo_save(cr);
        if (op->rot != 0.0f) {
            float x0, y0, x1, y1;
            op_extent(op, &x0, &y0, &x1, &y1);
            float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
            cairo_translate(cr, cx, cy);
            cairo_rotate(cr, op->rot * (float)M_PI / 180.0f);
            cairo_translate(cr, -cx, -cy);
        }
        if (op->type == OP_TEXT) {
            cairo_save(cr);
            cairo_translate(cr, op->p[0], op->p[1]);
            cairo_scale(cr, 1, -1);                 /* un-flip text */
            cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
            cairo_set_font_size(cr, op->size);
            set_color(cr, op->fill, alpha);
            cairo_move_to(cr, 0, 0);
            cairo_show_text(cr, op->text);
            cairo_restore(cr);
            cairo_restore(cr);
            continue;
        }
        op_path(cr, op);
        if (op->has_fill && op->type != OP_LINE && op->type != OP_CURVE && op->type != OP_ARC) {
            cairo_pattern_t *pat = NULL;
            if (op->grad) {
                float x0, y0, x1, y1;
                op_extent(op, &x0, &y0, &x1, &y1);
                float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
                float a = op->gangle * (float)M_PI / 180.0f;
                float hx = fabsf(cosf(a)) * (x1 - x0) * 0.5f + fabsf(sinf(a)) * (y1 - y0) * 0.5f;
                float dx = cosf(a) * hx, dy = sinf(a) * hx;
                pat = cairo_pattern_create_linear(cx - dx, cy - dy, cx + dx, cy + dy);
                cairo_pattern_add_color_stop_rgba(pat, 0, op->g1.r, op->g1.g, op->g1.b, op->g1.a * alpha);
                cairo_pattern_add_color_stop_rgba(pat, 1, op->g2.r, op->g2.g, op->g2.b, op->g2.a * alpha);
            } else if (op->pat != PAT_NONE) {
                pat = make_tile_pattern(op, alpha);
                if (op->pat == PAT_STRIPES) { cairo_matrix_t m; cairo_matrix_init_rotate(&m, -M_PI / 4); cairo_pattern_set_matrix(pat, &m); }
            }
            if (pat) { cairo_set_source(cr, pat); cairo_pattern_destroy(pat); }
            else set_color(cr, op->fill, alpha);
            if (op->has_stroke) cairo_fill_preserve(cr); else cairo_fill(cr);
        }
        if (op->has_stroke) {
            set_color(cr, op->stroke, alpha);
            cairo_set_line_width(cr, op->sw);
            cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
            cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
            cairo_stroke(cr);
        } else {
            cairo_new_path(cr);
        }
        cairo_restore(cr);
    }
    cairo_restore(cr);
}

/* ---------- propset ---------- */

void propset_init(propset *ps) { memset(ps, 0, sizeof *ps); }

void propset_clear(propset *ps)
{
    for (int i = 0; i < ps->count; i++) prop_free(ps->items[i]);
    ps->count = 0;
}

prop *propset_find(propset *ps, const char *name)
{
    char norm[PROP_NAME_LEN];
    size_t j = 0;
    for (size_t i = 0; name[i] && j < sizeof norm - 1; i++) {
        unsigned char c = (unsigned char)name[i];
        if (isalnum(c) || c == '_' || c == '-') norm[j++] = (char)tolower(c);
    }
    norm[j] = 0;
    for (int i = 0; i < ps->count; i++)
        if (strcmp(ps->items[i]->name, norm) == 0) return ps->items[i];
    return NULL;
}

bool propset_add(propset *ps, prop *p)
{
    for (int i = 0; i < ps->count; i++) {
        if (strcmp(ps->items[i]->name, p->name) == 0) {
            prop_free(ps->items[i]);
            ps->items[i] = p;
            return true;
        }
    }
    if (ps->count >= MAX_PROPS) { prop_free(p); return false; }
    ps->items[ps->count++] = p;
    return true;
}

bool propset_remove(propset *ps, const char *name)
{
    prop *p = propset_find(ps, name);
    if (!p) return false;
    for (int i = 0; i < ps->count; i++) {
        if (ps->items[i] == p) {
            memmove(&ps->items[i], &ps->items[i + 1], (size_t)(ps->count - i - 1) * sizeof(prop *));
            ps->count--;
            break;
        }
    }
    prop_free(p);
    return true;
}
