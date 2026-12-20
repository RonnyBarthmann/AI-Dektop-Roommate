/* ui.c */
#include "ui.h"

#define BUBBLE_MAX_W 300.0f
#define FONT_SIZE    17.0

static const char *k_menu_de[MENU_COUNT] = { "Chat \xC3\xB6" "ffnen", "Aufwecken / Anstupsen", "Beenden", "Info anzeigen", "Entfernen" };
static const char *k_menu_en[MENU_COUNT] = { "Open chat", "Wake up / nudge", "Quit", "Show info", "Remove" };

void ui_init(ui_state *u, const char *lang)
{
    memset(u, 0, sizeof *u);
    str_copy(u->lang, sizeof u->lang, lang ? lang : "de");
    u->menu_hot = -1;
}

static void set_font(cairo_t *cr, double size, bool bold)
{
    cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
}

static void round_rect(cairo_t *cr, double x, double y, double w, double h, double r)
{
    r = fmin(r, fmin(w, h) / 2);
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
}

/* ---------- text wrapping ---------- */

#define MAX_LINES 16
typedef struct { char text[200]; float w; } wline;

static int wrap_text(cairo_t *cr, const char *text, float max_w, wline *lines)
{
    int n = 0;
    char word[120];
    char cur[200] = "";
    const char *p = text;
    cairo_text_extents_t te;
    while (*p && n < MAX_LINES) {
        while (*p == ' ') p++;
        if (*p == '\n') { str_copy(lines[n].text, sizeof lines[n].text, cur); n++; cur[0] = 0; p++; continue; }
        size_t wl = 0;
        while (p[wl] && p[wl] != ' ' && p[wl] != '\n' && wl < sizeof word - 1) wl++;
        memcpy(word, p, wl);
        word[wl] = 0;
        p += wl;
        char trial[320];
        snprintf(trial, sizeof trial, "%s%s%s", cur, cur[0] ? " " : "", word);
        cairo_text_extents(cr, trial, &te);
        if (te.x_advance > max_w && cur[0]) {
            str_copy(lines[n].text, sizeof lines[n].text, cur);
            n++;
            str_copy(cur, sizeof cur, word);
        } else {
            str_copy(cur, sizeof cur, trial);
        }
    }
    if (cur[0] && n < MAX_LINES) { str_copy(lines[n].text, sizeof lines[n].text, cur); n++; }
    for (int i = 0; i < n; i++) {
        cairo_text_extents(cr, lines[i].text, &te);
        lines[i].w = (float)te.x_advance;
    }
    return n;
}

/* ---------- chat ---------- */

void ui_open_chat(ui_state *u, bool open)
{
    u->chat_open = open;
    u->blink_t = 0;
    if (open) u->menu_open = false;
}

void ui_open_menu(ui_state *u, int x, int y, const char *prop)
{
    u->menu_open = true;
    u->menu_hot = -1;
    u->menu_opened_at = now_sec();
    u->tip_on = false;
    if (prop) {
        str_copy(u->menu_prop, sizeof u->menu_prop, prop);
        u->menu_n = 2;
        u->menu_ids[0] = MENU_PROP_INFO;
        u->menu_ids[1] = MENU_PROP_REMOVE;
    } else {
        u->menu_prop[0] = 0;
        u->menu_n = 3;
        u->menu_ids[0] = MENU_CHAT;
        u->menu_ids[1] = MENU_WAKE;
        u->menu_ids[2] = MENU_QUIT;
    }
    u->menu_rect = (irect){ x, y, 190, u->menu_n * 30 + 8 };
}

void ui_show_tip(ui_state *u, int x, int y, const char *title, const char *info, double seconds)
{
    u->tip_on = true;
    str_copy(u->tip_title, sizeof u->tip_title, title);
    str_copy(u->tip_info, sizeof u->tip_info, info);
    u->tip_x = x;
    u->tip_y = y;
    u->tip_until = seconds > 0 ? now_sec() + seconds : 0;
}

void ui_hide_tip(ui_state *u) { u->tip_on = false; }

static void chat_insert(ui_state *u, const char *s)
{
    size_t n = strlen(s), len = strlen(u->chat);
    if (len + n >= CHAT_MAX) return;
    memmove(u->chat + u->cursor + n, u->chat + u->cursor, len - (size_t)u->cursor + 1);
    memcpy(u->chat + u->cursor, s, n);
    u->cursor += (int)n;
}

bool ui_event(ui_state *u, plat *p, const pev *ev, char **submit, int *menu_action)
{
    *submit = NULL;
    *menu_action = MENU_NONE;
    if (u->menu_open) {
        if (ev->type == PEV_MOVE) {
            int i = (ev->y - u->menu_rect.y - 4) / 30;
            bool inside = ev->x >= u->menu_rect.x && ev->x < u->menu_rect.x + u->menu_rect.w &&
                          ev->y >= u->menu_rect.y && ev->y < u->menu_rect.y + u->menu_rect.h;
            u->menu_hot = inside && i >= 0 && i < u->menu_n ? i : -1;
            return inside;
        }
        if (ev->type == PEV_DOWN) {
            bool inside = ev->x >= u->menu_rect.x && ev->x < u->menu_rect.x + u->menu_rect.w &&
                          ev->y >= u->menu_rect.y && ev->y < u->menu_rect.y + u->menu_rect.h;
            int i = (ev->y - u->menu_rect.y - 4) / 30;
            u->menu_open = false;
            if (inside && i >= 0 && i < u->menu_n) { *menu_action = u->menu_ids[i]; return true; }
            return inside;
        }
        if (ev->type == PEV_LEAVE || ev->type == PEV_FOCUS_LOST) { u->menu_open = false; return false; }
        if (ev->type == PEV_KEY && ev->key == PKEY_ESCAPE) { u->menu_open = false; return true; }
    }
    if (!u->chat_open) return false;

    switch (ev->type) {
    case PEV_DOWN: {
        bool inside = ev->x >= u->chat_rect.x && ev->x < u->chat_rect.x + u->chat_rect.w &&
                      ev->y >= u->chat_rect.y && ev->y < u->chat_rect.y + u->chat_rect.h;
        if (inside) { plat_focus(p, true); return true; }
        return false;
    }
    case PEV_TEXT:
        chat_insert(u, ev->text);
        u->blink_t = 0;
        return true;
    case PEV_KEY:
        u->blink_t = 0;
        switch (ev->key) {
        case PKEY_ENTER:
            if (u->chat[0]) { *submit = xstrdup(u->chat); u->chat[0] = 0; u->cursor = 0; u->chat_scroll = 0; }
            return true;
        case PKEY_ESCAPE: u->chat_open = false; plat_focus(p, false); return true;
        case PKEY_BACKSPACE:
            if (u->cursor > 0) {
                int pv = utf8_prev(u->chat, u->cursor);
                memmove(u->chat + pv, u->chat + u->cursor, strlen(u->chat) - (size_t)u->cursor + 1);
                u->cursor = pv;
            }
            return true;
        case PKEY_DELETE:
            if (u->chat[u->cursor]) {
                int nx = utf8_next(u->chat, u->cursor);
                memmove(u->chat + u->cursor, u->chat + nx, strlen(u->chat) - (size_t)nx + 1);
            }
            return true;
        case PKEY_LEFT: u->cursor = utf8_prev(u->chat, u->cursor); return true;
        case PKEY_RIGHT: u->cursor = utf8_next(u->chat, u->cursor); return true;
        case PKEY_HOME: u->cursor = 0; return true;
        case PKEY_END: u->cursor = (int)strlen(u->chat); return true;
        case PKEY_PASTE: {
            const char *t = plat_clipboard_get(p);
            if (t) {
                char tmp[CHAT_MAX];
                str_copy(tmp, sizeof tmp, t);
                for (char *c = tmp; *c; c++) if (*c == '\n' || *c == '\r' || *c == '\t') *c = ' ';
                chat_insert(u, tmp);
            }
            return true;
        }
        default: return false;
        }
    default: return false;
    }
}

void ui_update(ui_state *u, world *w, float dt)
{
    (void)w;
    u->blink_t += dt;
    if (u->menu_open && now_sec() - u->menu_opened_at > 12.0) u->menu_open = false;
}

/* ---------- drawing ---------- */

static void draw_bubble(ui_state *u, world *w, cairo_t *cr)
{
    u->bubble_visible = false;
    bool thinking_only = u->thinking && !w->bub.active;
    if (!w->bub.active && !thinking_only) return;

    const figure *f = &w->fig;
    float bs = clampf(f->scale / 1.4f, 0.5f, 3.0f);     /* follows --scale */
    set_font(cr, FONT_SIZE * bs, false);
    wline lines[MAX_LINES];
    int n;
    char dots[8] = "...";
    if (thinking_only) {
        int k = 1 + ((int)(now_sec() * 2.5)) % 3;
        for (int i = 0; i < 3; i++) dots[i] = i < k ? '.' : ' ';
        dots[3] = 0;
        str_copy(lines[0].text, sizeof lines[0].text, "...");
        lines[0].w = 40 * bs;
        n = 1;
    } else {
        n = wrap_text(cr, w->bub.text, BUBBLE_MAX_W * bs, lines);
    }
    float tw = 0;
    for (int i = 0; i < n; i++) tw = fmaxf(tw, lines[i].w);
    float lh = 23.0f * bs, padx = 14.0f * bs, pady = 10.0f * bs;
    float bw = tw + padx * 2, bh = (float)n * lh + pady * 2 - 4.0f * bs;
    float hx = f->sk.head.x, hy = f->sk.head.y - 34.0f * f->scale - 14.0f * bs;
    float bx = hx - bw * 0.35f;
    float by = hy - bh - 12.0f * bs;
    /* stay on screen */
    bx = clampf(bx, 6.0f, (float)w->sw - bw - 6.0f);
    bool below = false;
    if (by < 6.0f) { by = f->sk.head.y + 36.0f * f->scale; below = true; hy = by; }
    float tail_x = clampf(hx, bx + 18.0f, bx + bw - 18.0f);

    float alpha = 1.0f;
    if (w->bub.active) {
        float fade_in = clampf(w->bub.t / 0.12f, 0, 1);
        float fade_out = clampf((w->bub.dur - w->bub.t) / 0.4f, 0, 1);
        alpha = fminf(fade_in, fade_out);
    }

    cairo_save(cr);
    /* soft shadow */
    round_rect(cr, bx + 2, by + 3, bw, bh, 14);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.18 * alpha);
    cairo_fill(cr);

    bool think = w->bub.active && w->bub.think;
    round_rect(cr, bx, by, bw, bh, 14 * bs);
    if (think) cairo_set_source_rgba(cr, 0.93, 0.95, 1.0, 0.97 * alpha);
    else cairo_set_source_rgba(cr, 1, 1, 1, 0.98 * alpha);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.14, 0.09, 0.11, alpha);
    cairo_set_line_width(cr, 2.0);
    if (think) { double d[2] = { 5, 4 }; cairo_set_dash(cr, d, 2, 0); }
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);

    /* tail */
    if (think || thinking_only) {
        for (int i = 0; i < 3; i++) {
            float k = (float)i / 2.0f;
            float cx = lerpf(tail_x, hx, k * 0.6f), cy = below ? by - 6 - (float)i * 9 : by + bh + 8 + (float)i * 9;
            cairo_arc(cr, cx, cy, 5.0 - (double)i * 1.3, 0, 2 * M_PI);
            cairo_set_source_rgba(cr, 0.96, 0.97, 1.0, alpha);
            cairo_fill_preserve(cr);
            cairo_set_source_rgba(cr, 0.14, 0.09, 0.11, alpha);
            cairo_set_line_width(cr, 1.6);
            cairo_stroke(cr);
        }
    } else {
        float ty = below ? by : by + bh;
        float dir = below ? -1.0f : 1.0f;
        cairo_move_to(cr, tail_x - 9, ty - dir * 1.0f);
        cairo_line_to(cr, tail_x + (hx - tail_x) * 0.3f + 2, ty + dir * 15.0f);
        cairo_line_to(cr, tail_x + 9, ty - dir * 1.0f);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.98 * alpha);
        cairo_fill_preserve(cr);
        cairo_new_path(cr);
        cairo_move_to(cr, tail_x - 9, ty);
        cairo_line_to(cr, tail_x + (hx - tail_x) * 0.3f + 2, ty + dir * 15.0f);
        cairo_line_to(cr, tail_x + 9, ty);
        cairo_set_source_rgba(cr, 0.14, 0.09, 0.11, alpha);
        cairo_set_line_width(cr, 2.0);
        cairo_stroke(cr);
        /* cover the outline seam between bubble and tail */
        cairo_move_to(cr, tail_x - 8, ty);
        cairo_line_to(cr, tail_x + 8, ty);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.98 * alpha);
        cairo_set_line_width(cr, 3.0);
        cairo_stroke(cr);
    }

    /* text */
    set_font(cr, FONT_SIZE * bs, false);
    cairo_set_source_rgba(cr, 0.12, 0.10, 0.14, alpha);
    for (int i = 0; i < n; i++) {
        float x = bx + padx + (tw - lines[i].w) * 0.5f;
        cairo_move_to(cr, x, by + pady + 12.0f * bs + (float)i * lh);
        cairo_show_text(cr, thinking_only ? dots : lines[i].text);
    }
    cairo_restore(cr);

    u->bubble_visible = true;
    u->bubble_rect = (irect){ (int)bx - 4, (int)(fminf(by, hy) - 24.0f * bs), (int)bw + 10, (int)(bh + 70.0f * bs) };
}

static void draw_chat(ui_state *u, world *w, cairo_t *cr)
{
    if (!u->chat_open) return;
    const figure *f = &w->fig;
    float fw = 330.0f, fh = 38.0f;
    float side = f->x < (float)w->sw * 0.55f ? 1.0f : -1.0f;
    float fx = side > 0 ? f->x + 80.0f * f->scale / 1.4f : f->x - 80.0f * f->scale / 1.4f - fw;
    fx = clampf(fx, 8.0f, (float)w->sw - fw - 8.0f);
    float fy = f->ground_y - 26.0f - fh;
    u->chat_rect = (irect){ (int)fx, (int)fy, (int)fw, (int)fh };

    cairo_save(cr);
    round_rect(cr, fx + 2, fy + 3, fw, fh, 12);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.2);
    cairo_fill(cr);
    round_rect(cr, fx, fy, fw, fh, 12);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.97);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.25, 0.45, 0.85, 1);
    cairo_set_line_width(cr, 2.2);
    cairo_stroke(cr);

    set_font(cr, 17.0, false);
    cairo_text_extents_t te;
    char head[CHAT_MAX];
    str_copy(head, sizeof head, u->chat);
    head[u->cursor] = 0;
    cairo_text_extents(cr, head, &te);
    float cur_x = (float)te.x_advance;
    float inner = fw - 24.0f;
    if (cur_x - u->chat_scroll > inner) u->chat_scroll = cur_x - inner;
    if (cur_x - u->chat_scroll < 0) u->chat_scroll = cur_x;

    cairo_rectangle(cr, fx + 12, fy + 2, inner, fh - 4);
    cairo_clip(cr);
    if (!u->chat[0]) {
        cairo_set_source_rgba(cr, 0.55, 0.55, 0.6, 1);
        cairo_move_to(cr, fx + 12, fy + fh / 2 + 6);
        cairo_show_text(cr, strcmp(u->lang, "en") == 0 ? "Say something..." : "Sag etwas...");
    } else {
        cairo_set_source_rgba(cr, 0.1, 0.1, 0.14, 1);
        cairo_move_to(cr, fx + 12 - u->chat_scroll, fy + fh / 2 + 6);
        cairo_show_text(cr, u->chat);
    }
    if (fmodf((float)u->blink_t, 1.0f) < 0.55f) {
        cairo_set_source_rgba(cr, 0.2, 0.4, 0.85, 1);
        cairo_set_line_width(cr, 2);
        cairo_move_to(cr, fx + 12 + cur_x - u->chat_scroll, fy + 8);
        cairo_line_to(cr, fx + 12 + cur_x - u->chat_scroll, fy + fh - 8);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

static void draw_menu(ui_state *u, cairo_t *cr)
{
    if (!u->menu_open) return;
    const char **items = strcmp(u->lang, "en") == 0 ? k_menu_en : k_menu_de;
    irect r = u->menu_rect;
    cairo_save(cr);
    round_rect(cr, r.x + 2, r.y + 3, r.w, r.h, 10);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.2);
    cairo_fill(cr);
    round_rect(cr, r.x, r.y, r.w, r.h, 10);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.97);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.3, 0.3, 0.4, 1);
    cairo_set_line_width(cr, 1.6);
    cairo_stroke(cr);
    set_font(cr, 16.0, false);
    for (int i = 0; i < u->menu_n; i++) {
        double y = r.y + 4 + i * 30;
        if (i == u->menu_hot) {
            round_rect(cr, r.x + 4, y + 1, r.w - 8, 28, 7);
            cairo_set_source_rgba(cr, 0.25, 0.45, 0.85, 1);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, 1, 1, 1, 1);
        } else cairo_set_source_rgba(cr, 0.12, 0.12, 0.16, 1);
        cairo_move_to(cr, r.x + 16, y + 20);
        cairo_show_text(cr, items[u->menu_ids[i]]);
    }
    cairo_restore(cr);
}

static void draw_status(ui_state *u, world *w, cairo_t *cr)
{
    u->status_rect = (irect){ 0, 0, 0, 0 };
    if (!u->offline_warn) return;
    const figure *f = &w->fig;
    float x = f->sk.head.x + 40.0f * f->scale / 1.4f, y = f->sk.head.y - 50.0f * f->scale / 1.4f;
    cairo_save(cr);
    cairo_arc(cr, x, y, 11, 0, 2 * M_PI);
    cairo_set_source_rgba(cr, 0.95, 0.7, 0.15, 0.95);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.3, 0.2, 0.0, 1);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    set_font(cr, 15.0, true);
    cairo_move_to(cr, x - 3.5, y + 5.5);
    cairo_show_text(cr, "!");
    cairo_restore(cr);
    u->status_rect = (irect){ (int)x - 14, (int)y - 14, 28, 28 };
}

static void draw_tip(ui_state *u, world *w, cairo_t *cr)
{
    u->tip_rect = (irect){ 0, 0, 0, 0 };
    if (u->tip_on && u->tip_until > 0 && now_sec() > u->tip_until) u->tip_on = false;
    if (!u->tip_on) return;
    cairo_text_extents_t t1, t2;
    set_font(cr, 16.0, true);
    cairo_text_extents(cr, u->tip_title, &t1);
    set_font(cr, 13.0, false);
    cairo_text_extents(cr, u->tip_info, &t2);
    float tw = (float)fmax(t1.x_advance, t2.x_advance), bw = tw + 22.0f, bh = 52.0f;
    float bx = clampf((float)u->tip_x + 14.0f, 4.0f, (float)w->sw - bw - 4.0f);
    float by = clampf((float)u->tip_y - bh - 10.0f, 4.0f, (float)w->sh - bh - 4.0f);
    cairo_save(cr);
    round_rect(cr, bx + 2, by + 3, bw, bh, 9);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.2);
    cairo_fill(cr);
    round_rect(cr, bx, by, bw, bh, 9);
    cairo_set_source_rgba(cr, 0.99, 0.97, 0.85, 0.98);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0.35, 0.3, 0.15, 1);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    set_font(cr, 16.0, true);
    cairo_set_source_rgba(cr, 0.15, 0.12, 0.05, 1);
    cairo_move_to(cr, bx + 11, by + 21);
    cairo_show_text(cr, u->tip_title);
    set_font(cr, 13.0, false);
    cairo_set_source_rgba(cr, 0.3, 0.27, 0.15, 1);
    cairo_move_to(cr, bx + 11, by + 41);
    cairo_show_text(cr, u->tip_info);
    cairo_restore(cr);
    u->tip_rect = (irect){ (int)bx - 6, (int)by - 6, (int)bw + 14, (int)bh + 14 };
}

void ui_draw(ui_state *u, world *w, cairo_t *cr)
{
    draw_bubble(u, w, cr);
    draw_status(u, w, cr);
    draw_chat(u, w, cr);
    draw_menu(u, cr);
    draw_tip(u, w, cr);
}

int ui_input_rects(const ui_state *u, irect *out, int max)
{
    int n = 0;
    if (u->chat_open && n < max) out[n++] = u->chat_rect;
    if (u->menu_open && n < max) out[n++] = u->menu_rect;
    return n;
}
