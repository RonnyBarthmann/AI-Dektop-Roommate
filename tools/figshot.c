/* figshot - renders the figure in several poses to a PNG contact sheet (no display needed) */
#include "../src/figure.h"
#include <cairo.h>

int main(int argc, char **argv)
{
    const char *out = argc > 1 ? argv[1] : "figshot.png";
    const char *poses[] = { "stand", "sit", "sit_floor", "lie", "crouch", "hug_self", "arms_up", "think" };
    const char *emos[]  = { "neutral", "happy", "sad", "angry", "surprised", "blush", "love", "laugh" };
    int n = 8, cw = 300, ch = 400;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cw * n, ch * 2);
    cairo_t *cr = cairo_create(sf);
    cairo_set_source_rgb(cr, 0.85f, 0.88f, 0.92f);
    cairo_paint(cr);
    for (int row = 0; row < 2; row++) {
        for (int i = 0; i < n; i++) {
            figure f;
            figure_init(&f, (float)(i * cw + cw / 2), (float)(row * ch + ch - 40), 1.6f);
            if (row == 0) figure_set_pose(&f, poses[i]);
            else { figure_set_pose(&f, "stand"); figure_set_emotion(&f, emos[i]); if (i == 3) f.of.style[SLOT_TOP] = TOP_DRESS; if (i == 5) { f.of.style[SLOT_BOTTOM] = BOT_SKIRT; f.of.style[SLOT_TOP] = TOP_TSHIRT; f.of.style[SLOT_HAT] = HAT_CATEARS; } }
            for (int k = 0; k < 120; k++) figure_update(&f, 1.0f / 60, false, v2(0, 0));
            figure_draw(cr, &f);
        }
    }
    cairo_surface_write_to_png(sf, out);
    cairo_destroy(cr);
    cairo_surface_destroy(sf);
    return 0;
}
