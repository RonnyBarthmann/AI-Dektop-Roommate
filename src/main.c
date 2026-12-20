/* main.c - AI Desktop Roommate: a virtual desktop pet controlled by an Ollama language model */
#include "common.h"
#include "world.h"
#include "ui.h"
#include "llm.h"
#include "platform.h"
#include "http.h"
#include <signal.h>
#include <locale.h>

#define VERSION "0.1.0"

typedef struct {
    char   server[160];
    char   model[160];
    bool   list_models;
    bool   offline;
    float  scale;
    char   lang[8];
    float  temperature;
    int    num_ctx;
    int    dump;
    bool   override_redirect;
    bool   opaque;
    char   screen[40];          /* "" = primary monitor, "all", "N", or a monitor name */
    /* headless / testing */
    char   headless_png[512];
    char   script[512];
    float  seconds;
    float  snap_every;
    char   event[256];
    int    hw, hh;
    bool   mouse_set;
    float  mouse_x, mouse_y;
} options;

static volatile sig_atomic_t g_quit = 0;
static void on_signal(int s) { (void)s; g_quit = 1; }

static void usage(const char *prog)
{
    printf("AI Desktop Roommate %s - a desktop pet driven by an Ollama language model\n\n"
           "Usage: %s [options]\n\n"
           "  --server <IP>:<Port>   Ollama server (default 127.0.0.1:11434)\n"
           "  --model <name|list>    model name, or 'list' to print the available models and exit\n"
           "  --lang <de|en>         language the pet speaks (default de)\n"
           "  --scale <f>            figure size factor (default 1.4 = about 240 px tall)\n"
           "  --temp <f>             sampling temperature (default 0.8)\n"
           "  --ctx <n>              context window tokens (default: whatever the server/model is configured with)\n"
           "  --offline              do not talk to a model, only idle behaviour\n"
           "  --chat, --log          print the conversation to stdout (\"Ich: ...\" / \"Pet: ...\")\n"
           "  --dump                 print prompts and model output to stderr\n"
           "  --screen <N|name|all|list>   which monitor to live on: number or name as shown by --screen list\n"
           "                         (default: the primary monitor), 'all' = span all monitors, 'list' = print monitors and exit\n"
           "  --screen-wall          same as --screen all (one wide scene across all monitors)\n"
           "  --override             X11: use an override-redirect window (no window manager involvement)\n"
           "  --opaque               do not request a transparent window (debugging)\n"
           "  -v                     verbose logging\n"
           "  -h, --help             this help\n\n"
           "Testing without a display:\n"
           "  --headless <out.png>   render offscreen and write a PNG when done\n"
           "  --script <file>        commands (see docs/PROTOCOL.md) executed in headless mode\n"
           "  --seconds <s>          simulated duration (default 5)\n"
           "  --snap-every <s>       also write numbered PNGs every <s> seconds\n"
           "  --size <W>x<H>         offscreen screen size (default 1280x720)\n"
           "  --mouse <x%%>,<y%%>     simulated mouse pointer position\n"
           "  --event <text>         headless + model: inject an event, e.g. 'user says: \"Hi\"'\n\n"
           "Interaction: stroke the head with the mouse, click to poke, drag to pick her up,\n"
           "double-click or right-click for the chat field / menu.\n", VERSION, prog);
}

static bool parse_args(int argc, char **argv, options *o)
{
    memset(o, 0, sizeof *o);
    str_copy(o->server, sizeof o->server, "127.0.0.1:11434");
    str_copy(o->lang, sizeof o->lang, "de");
    o->scale = 1.4f;
    o->temperature = 0.8f;
    o->num_ctx = 0;                       /* 0 = use the server / model setting */
    o->seconds = 5;
    o->hw = 1280;
    o->hh = 720;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v = (i + 1 < argc) ? argv[i + 1] : NULL;
        char eqbuf[256];
        if (strncmp(a, "--", 2) == 0 && strchr(a, '=')) {          /* --key=value */
            str_copy(eqbuf, sizeof eqbuf, a);
            char *eq = strchr(eqbuf, '=');
            *eq = 0;
            a = eqbuf;
            v = eq + 1;
            i--;                                                  /* compensated by the i++ below */
        }
#define NEEDV do { if (!v) { fprintf(stderr, "missing value for %s\n", a); return false; } i++; } while (0)
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(argv[0]); exit(0); }
        else if (!strcmp(a, "--server")) { NEEDV; str_copy(o->server, sizeof o->server, v); }
        else if (!strcmp(a, "--model")) { NEEDV; if (!strcmp(v, "list")) o->list_models = true; else str_copy(o->model, sizeof o->model, v); }
        else if (!strcmp(a, "--lang")) { NEEDV; str_copy(o->lang, sizeof o->lang, v); }
        else if (!strcmp(a, "--scale")) { NEEDV; o->scale = clampf((float)atof(v), 0.4f, 4.0f); }
        else if (!strcmp(a, "--temp")) { NEEDV; o->temperature = clampf((float)atof(v), 0.0f, 2.0f); }
        else if (!strcmp(a, "--ctx")) { NEEDV; o->num_ctx = atoi(v) <= 0 ? 0 : clampi(atoi(v), 1024, 1048576); }
        else if (!strcmp(a, "--offline")) o->offline = true;
        else if (!strcmp(a, "--dump")) o->dump = 1;
        else if (!strcmp(a, "--chat") || !strcmp(a, "--log")) g_chat_log = 1;
        else if (!strcmp(a, "--screen")) { NEEDV; str_copy(o->screen, sizeof o->screen, v); }
        else if (!strcmp(a, "--screen-wall") || !strcmp(a, "--wall")) str_copy(o->screen, sizeof o->screen, "all");
        else if (!strcmp(a, "--override")) o->override_redirect = true;
        else if (!strcmp(a, "--opaque")) o->opaque = true;
        else if (!strcmp(a, "-v")) g_verbose = 1;
        else if (!strcmp(a, "--headless")) { NEEDV; str_copy(o->headless_png, sizeof o->headless_png, v); }
        else if (!strcmp(a, "--script")) { NEEDV; str_copy(o->script, sizeof o->script, v); }
        else if (!strcmp(a, "--seconds")) { NEEDV; o->seconds = (float)atof(v); }
        else if (!strcmp(a, "--snap-every")) { NEEDV; o->snap_every = (float)atof(v); }
        else if (!strcmp(a, "--size")) { NEEDV; if (sscanf(v, "%dx%d", &o->hw, &o->hh) != 2) return false; }
        else if (!strcmp(a, "--event")) { NEEDV; str_copy(o->event, sizeof o->event, v); }
        else if (!strcmp(a, "--mouse")) { NEEDV; if (sscanf(v, "%f,%f", &o->mouse_x, &o->mouse_y) != 2) return false; o->mouse_set = true; }
        else { fprintf(stderr, "unknown option '%s' (try --help)\n", a); return false; }
#undef NEEDV
    }
    return true;
}

/* ================= app state ================= */

typedef struct {
    options  opt;
    world    w;
    ui_state ui;
    llm     *llm;
    plat    *pl;
    bool     running;

    /* pointer interaction */
    bool     pressing;
    int      press_btn;
    vec2     press_pos;
    body_part press_part;
    bool     dragging;
    vec2     drag_off;
    double   last_click_t;
    body_part last_click_part;
    bool     poke_pending;
    double   poke_at;
    body_part poke_part;
    /* petting */
    body_part pet_part;
    int      pet_dir, pet_strokes;
    float    pet_seg;
    vec2     pet_last;
    double   pet_last_t;
    bool     pet_reported;
    bool     petting;
    /* mouse near */
    double   near_since, near_reported;
    /* idle */
    double   idle_deadline;
    int      seen_done;
    double   offline_next;
    double   local_emo_until;
    int      cmds_at_pet;
    bool     server_known_bad;
    double   last_activity;
    /* prop interaction */
    char     press_prop[32];          /* prop under the pressed button (empty: none) */
    bool     prop_dragging;
    vec2     prop_off;                /* prop position minus pointer at grab time */
    float    prop_start_x;
    char     hover_prop[32];
} app;

static const char *part_name(body_part p)
{
    switch (p) {
    case PART_HEAD: return "head";
    case PART_BODY: return "body";
    case PART_ARM: return "arm";
    case PART_LEG: return "leg";
    default: return "nothing";
    }
}

static void post_event(app *a, const char *text, bool urgent)
{
    if (strncmp(text, "idle", 4) != 0 && strncmp(text, "random event", 12) != 0) a->last_activity = now_sec();
    if (!a->llm) return;
    strbuf sd;
    sb_init(&sd);
    world_describe(&a->w, &sd);
    llm_post(a->llm, text, urgent, sd.data);
    sb_free(&sd);
}

static void sink_push(cmd *c, void *user) { world_push((world *)user, c); }

/* run DSL lines locally (used by offline behaviour and scripts) */
static void run_local(world *w, const char *text)
{
    cmdparser cp;
    cmdparser_init(&cp, sink_push, w);
    char buf[1024];
    const char *p = text;
    while (*p) {
        size_t n = strcspn(p, "\n");
        if (n >= sizeof buf) n = sizeof buf - 1;
        memcpy(buf, p, n);
        buf[n] = 0;
        char *t = str_trim(buf);
        if (*t && *t != '#') cmdparser_line(&cp, t);
        p += n;
        if (*p == '\n') p++;
    }
    cmdparser_flush(&cp);
}

/* simple life without a language model */
static void offline_tick(app *a, double t)
{
    if (t < a->offline_next || world_busy(&a->w)) return;
    a->offline_next = t + 7.0 + (double)frand() * 12.0;
    char line[64];
    float r = frand();
    if (r < 0.40f) { snprintf(line, sizeof line, "WALK %d", 8 + (int)(frand() * 84)); }
    else if (r < 0.55f) snprintf(line, sizeof line, "ANIM stretch");
    else if (r < 0.65f) snprintf(line, sizeof line, "ANIM yawn");
    else if (r < 0.75f) snprintf(line, sizeof line, "POSE sit_floor");
    else if (r < 0.82f) snprintf(line, sizeof line, "POSE stand\nEMOTE happy");
    else if (r < 0.88f) snprintf(line, sizeof line, "ANIM dance");
    else if (r < 0.93f) snprintf(line, sizeof line, "FACE %s", frand() < 0.5f ? "left" : "right");
    else snprintf(line, sizeof line, "POSE stand\nEMOTE neutral");
    run_local(&a->w, line);
}

/* ================= interaction ================= */

static prop *prop_at(app *a, float x, float y)
{
    for (int i = a->w.props.count - 1; i >= 0; i--)
        if (prop_hit(a->w.props.items[i], x, y)) return a->w.props.items[i];
    return NULL;
}

static void finish_petting(app *a, bool force_report)
{
    if (a->pet_strokes >= 3 && !a->pet_reported && (force_report || true)) {
        char ev[96];
        snprintf(ev, sizeof ev, "petted %s (%d strokes)", part_name(a->pet_part), a->pet_strokes);
        post_event(a, ev, false);
        a->pet_reported = true;
        a->cmds_at_pet = a->w.cmds_run;
        a->local_emo_until = now_sec() + 5.0;
    }
    a->petting = false;
    a->pet_strokes = 0;
    a->pet_seg = 0;
    a->pet_dir = 0;
    a->pet_reported = false;
}

static void update_hover(app *a, int x, int y)
{
    world *w = &a->w;
    /* hover: tooltip with name and info for props (the figure has priority) */
    {
        body_part hp = figure_hit(&w->fig, (float)x, (float)y);
        prop *hv = hp == PART_NONE ? prop_at(a, (float)x, (float)y) : NULL;
        if (hv && !a->ui.menu_open) {
            if (strcmp(a->hover_prop, hv->name) != 0 || !a->ui.tip_on) {
                char info[120];
                world_prop_info(w, hv, a->opt.lang, info, sizeof info);
                ui_show_tip(&a->ui, x, y, hv->name, info, 0);
                str_copy(a->hover_prop, sizeof a->hover_prop, hv->name);
            } else {
                a->ui.tip_x = x; a->ui.tip_y = y;
            }
        } else if (a->hover_prop[0]) {
            a->hover_prop[0] = 0;
            if (a->ui.tip_until == 0) ui_hide_tip(&a->ui);
        }
    }
}

static void on_move(app *a, int x, int y)
{
    world *w = &a->w;
    double t = now_sec();
    w->mouse = v2((float)x, (float)y);
    w->mouse_valid = true;
    if (a->dragging) {
        w->fig.anchor = v2((float)x + a->drag_off.x, (float)y + a->drag_off.y);
        return;
    }
    if (a->prop_dragging) {
        prop *dp = propset_find(&w->props, a->press_prop);
        if (dp) {
            dp->pos = v2(clampf((float)x + a->prop_off.x, (float)w->work.x, (float)(w->work.x + w->work.w)),
                         clampf((float)y + a->prop_off.y, 0.0f, w->base_ground));
            ui_hide_tip(&a->ui);
        }
        return;
    }
    if (a->pressing || a->press_prop[0]) return;
    update_hover(a, x, y);
    body_part part = figure_hit(&w->fig, (float)x, (float)y);
    if (part == PART_HEAD || part == PART_BODY) {
        if (part != a->pet_part) { finish_petting(a, false); a->pet_part = part; a->pet_last = v2((float)x, (float)y); }
        float dx = (float)x - a->pet_last.x;
        a->pet_last = v2((float)x, (float)y);
        if (dx != 0) {
            int s = dx > 0 ? 1 : -1;
            if (a->pet_dir == 0 || s == a->pet_dir) { a->pet_seg += dx; a->pet_dir = s; }
            else {
                if (fabsf(a->pet_seg) >= 10.0f * w->fig.scale / 1.4f) { a->pet_strokes++; a->pet_last_t = t; }
                a->pet_seg = dx;
                a->pet_dir = s;
            }
        }
        if (a->pet_strokes >= 2 && !a->petting) {
            a->petting = true;
            if (w->fig.emo != EMO_SLEEPY) figure_set_emotion(&w->fig, a->pet_strokes >= 5 ? "blush" : "happy");
        }
        if (a->petting && a->pet_strokes >= 5 && w->fig.emo == EMO_HAPPY) figure_set_emotion(&w->fig, "blush");
    } else if (a->pet_part != PART_NONE) {
        finish_petting(a, false);
        a->pet_part = PART_NONE;
    }
}

static void handle_chat_submit(app *a, char *text)
{
    char ev[CHAT_MAX + 32];
    if (g_chat_log) { printf("Ich: %s\n", text); fflush(stdout); }
    snprintf(ev, sizeof ev, "user says: \"%s\"", text);
    post_event(a, ev, true);
    if (!a->llm) {                                    /* no brain connected: at least react */
        run_local(&a->w, "EMOTE surprised\nSAY Ich bin gerade offline - mein Gehirn ist nicht verbunden.");
    }
    a->idle_deadline = now_sec() + 90;
    free(text);
}

static void handle_menu(app *a, int action)
{
    LOGD("menu action %d (prop '%s')", action, a->ui.menu_prop);
    switch (action) {
    case MENU_CHAT: ui_open_chat(&a->ui, true); plat_focus(a->pl, true); break;
    case MENU_WAKE:
        figure_poke(&a->w.fig, PART_BODY);
        post_event(a, "the user nudges you awake / asks what you are doing", true);
        break;
    case MENU_QUIT: a->running = false; break;
    case MENU_PROP_INFO: {
        prop *p = propset_find(&a->w.props, a->ui.menu_prop);
        if (p) {
            char info[120];
            world_prop_info(&a->w, p, a->opt.lang, info, sizeof info);
            ui_show_tip(&a->ui, (int)p->pos.x, (int)(p->pos.y - (p->maxy * p->scale)), p->name, info, 9.0);
        }
        break;
    }
    case MENU_PROP_REMOVE:
        if (world_remove_prop(&a->w, a->ui.menu_prop)) {
            char e[96];
            snprintf(e, sizeof e, "the user removed your prop %s", a->ui.menu_prop);
            post_event(a, e, false);
        }
        break;
    }
}

static void on_event(app *a, const pev *ev)
{
    world *w = &a->w;
    double t = now_sec();
    char *submit = NULL;
    int menu_action = MENU_NONE;

    LOGD("event %d btn=%d at %d,%d menu=%d", ev->type, ev->button, ev->x, ev->y, a->ui.menu_open);
    if (ev->type == PEV_QUIT) { a->running = false; return; }
    if (ui_event(&a->ui, a->pl, ev, &submit, &menu_action)) {
        if (submit) handle_chat_submit(a, submit);
        if (menu_action != MENU_NONE) handle_menu(a, menu_action);
        return;
    }
    if (submit) handle_chat_submit(a, submit);
    if (menu_action != MENU_NONE) { handle_menu(a, menu_action); return; }

    switch (ev->type) {
    case PEV_MOVE: on_move(a, ev->x, ev->y); break;
    case PEV_LEAVE:
        if (a->petting || a->pet_strokes) finish_petting(a, true);
        a->pet_part = PART_NONE;
        break;
    case PEV_DOWN: {
        on_move(a, ev->x, ev->y);
        body_part part = figure_hit(&w->fig, (float)ev->x, (float)ev->y);
        if (ev->button == 3 && (part != PART_NONE)) {
            int mx = clampi(ev->x + 6, 4, w->sw - 200), my = clampi(ev->y - 40, 4, w->sh - 3 * 30 - 8 - 4);
            ui_open_menu(&a->ui, mx, my, NULL);
            break;
        }
        if (ev->button == 3 && part == PART_NONE) {
            prop *rp = prop_at(a, (float)ev->x, (float)ev->y);
            if (rp) {
                int mx = clampi(ev->x + 6, 4, w->sw - 200), my = clampi(ev->y - 20, 4, w->sh - 2 * 30 - 8 - 4);
                ui_open_menu(&a->ui, mx, my, rp->name);
                break;
            }
        }
        if (ev->button == 1) {
            if (part != PART_NONE) {
                a->pressing = true;
                a->press_btn = 1;
                a->press_pos = v2((float)ev->x, (float)ev->y);
                a->press_part = part;
                a->dragging = false;
                finish_petting(a, true);
            } else {
                prop *p = prop_at(a, (float)ev->x, (float)ev->y);
                if (p) {                               /* a click or the start of a drag - decided on release / movement */
                    str_copy(a->press_prop, sizeof a->press_prop, p->name);
                    a->press_pos = v2((float)ev->x, (float)ev->y);
                    a->prop_dragging = false;
                    a->prop_off = v2sub(p->pos, v2((float)ev->x, (float)ev->y));
                    a->prop_start_x = p->pos.x;
                    ui_hide_tip(&a->ui);
                }
            }
        }
        break;
    }
    case PEV_UP:
        if (ev->button == 1 && a->press_prop[0]) {
            prop *p = propset_find(&w->props, a->press_prop);
            if (p) {
                char e[160];
                if (a->prop_dragging) {
                    p->dragged = false;
                    p->vy = 0;
                    p->wobble = 0.8f;
                    snprintf(e, sizeof e, "the user moved your prop %s from x=%d%% to x=%d%%", p->name,
                             (int)world_x_to_pct(w, a->prop_start_x), (int)world_x_to_pct(w, p->pos.x));
                } else {
                    p->wobble = 1.0f;
                    snprintf(e, sizeof e, "clicked prop %s", p->name);
                }
                post_event(a, e, false);
            }
            a->press_prop[0] = 0;
            a->prop_dragging = false;
        }
        if (ev->button == 1 && a->pressing) {
            a->pressing = false;
            if (a->dragging) {
                a->dragging = false;
                figure_release(&w->fig);
                w->fig.pelvis_pos_valid = true;
                w->fig.x = w->fig.pelvis_pos.x;
                figure_set_pose(&w->fig, "stand");
                char e[96];
                snprintf(e, sizeof e, "put down at x=%d%% (she was picked up and carried around)", (int)world_x_to_pct(w, w->fig.x));
                post_event(a, e, false);
            } else {
                body_part part = a->press_part;
                if (t - a->last_click_t < 0.38 && part == a->last_click_part) {        /* double click -> chat */
                    a->poke_pending = false;
                    ui_open_chat(&a->ui, true);
                    plat_focus(a->pl, true);
                    a->last_click_t = 0;
                } else {
                    a->last_click_t = t;
                    a->last_click_part = part;
                    figure_poke(&w->fig, part);
                    a->poke_pending = true;
                    a->poke_at = t + 0.40;
                    a->poke_part = part;
                }
            }
        }
        break;
    default: break;
    }

    /* start dragging a prop once the pointer moved far enough */
    if (a->press_prop[0] && !a->prop_dragging && ev->type == PEV_MOVE) {
        if (v2len(v2sub(v2((float)ev->x, (float)ev->y), a->press_pos)) > 6.0f) {
            prop *dp = propset_find(&w->props, a->press_prop);
            if (dp && !dp->held && !dp->covering) { a->prop_dragging = true; dp->dragged = true; }
            else a->press_prop[0] = 0;
        }
    }
    if (a->prop_dragging && ev->type == PEV_MOVE) on_move(a, ev->x, ev->y);

    /* start dragging once the pointer moved far enough while pressed */
    if (a->pressing && !a->dragging && ev->type == PEV_MOVE) {
        float d = v2len(v2sub(v2((float)ev->x, (float)ev->y), a->press_pos));
        if (d > 7.0f) {
            a->dragging = true;
            a->poke_pending = false;
            if (w->sitting_on) { w->sitting_on = NULL; w->using_mode[0] = 0; }
            w->fig.walking = false;
            w->fig.mode = FM_CARRIED;
            a->drag_off = v2sub(w->fig.pelvis_pos, v2((float)ev->x, (float)ev->y));
            /* hang from the point that was grabbed: raise the pelvis so the head is near the hand */
            if (a->press_part == PART_HEAD) a->drag_off.y += 60.0f * w->fig.scale;
            figure_set_pose(&w->fig, "dangle");
            post_event(a, "picked up by the user (carried around with the mouse)", false);
        }
    }
}


/* ---- initiative: the program keeps nudging the model to live ---- */

static const char *k_ideas[] = {
    "build a window (frame, curtains, a view of sky and a tree), put a bench or chair in front of it, sit there and look out",
    "build a bed with a pillow, put on headphones (WEAR accessory headphones), sit on the bed and listen to music from a walkman, nod to the beat",
    "build a table and a chair and a book, then sit down at the table and read",
    "build a flower bed (or a pot with a plant), walk over and look at it, maybe water it with a watering can",
    "build an easel with a half finished painting and paint for a while (stand next to it, USE easel look, ANIM nod)",
    "build a radio, switch it on and dance to the music",
    "build a ball or a toy, hold it, throw it (DROP), jump around",
    "build a fish tank (water, fish, plants, a little castle) and watch the fish",
    "build a bookshelf, take a book from it and read it in a comfy spot",
    "build a campfire or a lamp, sit next to it and think about your day",
    "have a tea break: build a small table with a cup, sit down and enjoy it",
    "build a TV, sit in front of it on a sofa and watch a show (react to it with emotions)",
    "build a guitar, hold it, and play a song",
    "change your clothes (pyjamas, scarf, a hat, glasses ...) and show them off with a little spin",
    "take a nap: build or use a bed, lie down, pull the blanket over you, sleep (WAKE 120)",
    "rearrange your home: move a prop with PLACE, REMOVE something old, add something new in its spot",
    "do some stretching and gymnastics, then reward yourself with something cozy",
    "build a cat basket with a sleeping cat in it (draw the cat!) and watch it",
    "build a clock or a calendar on the wall and check what time it is, comment on it",
    "build a tiny garden: several different flowers, a mushroom, a snail - and visit each one",
};

static const char *k_events[] = {
    "a little flower sprouts from the floor at a random place - define it as a prop, react, walk over and look at it",
    "a butterfly flutters in and lands on a spot nearby - draw it as a small prop and watch it",
    "it starts to rain outside: build a window if you have none, and watch the rain (or draw rain streaks)",
    "a parcel arrives at the door - build the box, walk over, pick it up and open it: what is inside? (define the content as a new prop)",
    "the neighbour starts playing music through the wall - dance, or listen",
    "a ball rolls in from the right edge of the screen - draw it, run after it and play",
    "a delicious smell of cookies drifts in - build a plate of cookies and eat one",
    "it gets dark and cosy: build a lamp, switch it on, get comfy",
    "you find an old book under the bed/table: build it, hold it, and read it",
    "a rainbow appears in the window (or on the wall): draw it and admire it",
    "a mushroom suddenly grows in the corner - draw it, look at it closely, get curious",
    "you feel a bit bored and silly: do a funny dance or some jumps and giggle",
};

static void make_idle_event(app *a, char *out, size_t cap, int secs)
{
    world *w = &a->w;
    char names[160] = "";
    int unused = 0;
    for (int i = 0; i < w->props.count; i++) {
        if (w->props.items[i]->uses == 0 && !w->props.items[i]->held) {
            if (strlen(names) + strlen(w->props.items[i]->name) + 3 < sizeof names) {
                if (names[0]) strcat(names, ", ");
                strcat(names, w->props.items[i]->name);
            }
            unused++;
        }
    }
    float r = frand();
    if (w->props.count == 0) {
        snprintf(out, cap, "idle %ds. Your desktop is still completely empty! Build your first piece of furniture or something nice "
                           "to look at (PROP ...), then walk over and use it. IDEA: %s", secs, k_ideas[(int)(frand() * (float)(sizeof k_ideas / sizeof k_ideas[0]))]);
    } else if (unused > 0 && r < 0.75f) {
        snprintf(out, cap, "idle %ds. You have objects you never used yet: %s. Use one of them now (walk there, sit on it / look at it / "
                           "hold it), and do something with it for a while.", secs, names);
    } else if (r < 0.55f) {
        snprintf(out, cap, "random event: %s", k_events[(int)(frand() * (float)(sizeof k_events / sizeof k_events[0]))]);
    } else {
        snprintf(out, cap, "idle %ds. Nothing happened for a while - time to do something on your own! IDEA: %s%s", secs,
                 k_ideas[(int)(frand() * (float)(sizeof k_ideas / sizeof k_ideas[0]))],
                 w->props.count > 9 ? " (you have many props - tidy up with REMOVE first)" : "");
    }
}

/* ================= per-frame logic ================= */

static void app_tick(app *a, double t)
{
    world *w = &a->w;

    if (a->poke_pending && t >= a->poke_at) {
        a->poke_pending = false;
        char e[64];
        snprintf(e, sizeof e, "poked %s", part_name(a->poke_part));
        post_event(a, e, false);
    }
    if ((a->petting || a->pet_strokes) && t - a->pet_last_t > 1.3) finish_petting(a, true);
    if (a->local_emo_until > 0 && t > a->local_emo_until) {
        if (w->cmds_run == a->cmds_at_pet && w->fig.emo != EMO_SLEEPY) figure_set_emotion(&w->fig, "neutral");
        a->local_emo_until = 0;
    }

    /* pointer near the figure for a while */
    if (w->mouse_valid) {
        float d = v2len(v2sub(w->mouse, w->fig.sk.head));
        if (d < 230.0f * w->fig.scale / 1.4f) {
            if (a->near_since == 0) a->near_since = t;
            if (a->llm && t - a->near_since > 4.0 && t - a->near_reported > 240.0 && !a->pressing) {
                post_event(a, "the mouse pointer rests close to you", false);
                a->near_reported = t;
            }
        } else a->near_since = 0;
    }

    /* the brain / idle behaviour */
    if (a->llm) {
        llm_state st = llm_get_state(a->llm);
        a->ui.thinking = st == LLM_BUSY;
        a->ui.offline_warn = st == LLM_ERROR;
        int done = llm_requests_done(a->llm);
        if (done != a->seen_done) {
            a->seen_done = done;
            float s = w->wake_set ? w->wake_s : 14.0f + frand() * 22.0f;
            w->wake_set = false;
            a->idle_deadline = t + (double)s;
        }
        if (st == LLM_ERROR) offline_tick(a, t);
        else if (st == LLM_IDLE && t >= a->idle_deadline && !world_busy(w) && !a->ui.chat_open) {
            char e[512];
            make_idle_event(a, e, sizeof e, (int)(t - a->last_activity));
            post_event(a, e, false);
            a->idle_deadline = t + 100000.0;
        }
    } else {
        offline_tick(a, t);
    }
}

/* ================= rendering ================= */

static irect irect_union(irect a, irect b)
{
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (irect){ x0, y0, x1 - x0, y1 - y0 };
}

/* everything that was or will be drawn this frame; used as dirty region */
static irect scene_bounds(app *a, cairo_t *cr)
{
    world *w = &a->w;
    float x0, y0, x1, y1;
    figure_bounds(&w->fig, &x0, &y0, &x1, &y1);
    irect r = { (int)x0 - 8, (int)y0 - 8, (int)(x1 - x0) + 16, (int)(y1 - y0) + 16 };
    for (int i = 0; i < w->props.count; i++) {
        float a0, b0, a1, b1;
        prop_world_bbox(w->props.items[i], &a0, &b0, &a1, &b1);
        float m = 14.0f + w->props.items[i]->scale * 10.0f;
        r = irect_union(r, (irect){ (int)a0 - (int)m, (int)b0 - (int)m, (int)(a1 - a0) + 2 * (int)m, (int)(b1 - b0) + 2 * (int)m });
    }
    /* run the UI layout with an empty clip so its rectangles are known before we clear */
    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, 0, 0);
    cairo_clip(cr);
    ui_draw(&a->ui, w, cr);
    cairo_restore(cr);
    if (a->ui.bubble_visible) r = irect_union(r, a->ui.bubble_rect);
    if (a->ui.status_rect.w) r = irect_union(r, a->ui.status_rect);
    if (a->ui.tip_rect.w) r = irect_union(r, a->ui.tip_rect);
    irect ur[4];
    int n = ui_input_rects(&a->ui, ur, 4);
    for (int i = 0; i < n; i++) r = irect_union(r, (irect){ ur[i].x - 12, ur[i].y - 12, ur[i].w + 30, ur[i].h + 30 });
    return r;
}

static void draw_scene(app *a, cairo_t *cr)
{
    world_draw(&a->w, cr);
    ui_draw(&a->ui, &a->w, cr);
}

static void update_input_region(app *a)
{
    irect rects[64];
    int n = figure_input_rects(&a->w.fig, rects, 24);
    for (int i = 0; i < a->w.props.count && n < 50; i++) {
        float x0, y0, x1, y1;
        prop_world_bbox(a->w.props.items[i], &x0, &y0, &x1, &y1);
        rects[n++] = (irect){ (int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0) };
    }
    n += ui_input_rects(&a->ui, rects + n, 64 - n);
    if (a->w.fig.mode == FM_CARRIED || a->dragging || a->prop_dragging) {          /* keep the grab even if the pointer leaves the body */
        rects[n++] = (irect){ 0, 0, a->w.sw, a->w.sh };
    }
    plat_set_input_rects(a->pl, rects, n);
}

/* ================= modes ================= */

static bool select_model(options *o, char *host, int *port)
{
    if (!http_parse_hostport(o->server, 11434, host, 128, port)) {
        fprintf(stderr, "invalid --server '%s' (expected <IP>:<Port>)\n", o->server);
        return false;
    }
    return true;
}

static int run_headless(options *o, const char *host, int port)
{
    int W = o->hw, H = o->hh;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
    cairo_t *cr = cairo_create(sf);
    app a;
    memset(&a, 0, sizeof a);
    a.opt = *o;
    irect work = { 0, 0, W, H - 48 };
    world_init(&a.w, W, H, work, o->scale);
    ui_init(&a.ui, o->lang);
    if (o->mouse_set) { a.w.mouse_valid = true; a.w.mouse = v2(o->mouse_x / 100.0f * (float)W, o->mouse_y / 100.0f * (float)H); }
    if (o->script[0]) {
        FILE *f = fopen(o->script, "rb");
        if (!f) { fprintf(stderr, "cannot open script %s\n", o->script); return 1; }
        strbuf sb;
        sb_init(&sb);
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, f)) > 0) sb_putn(&sb, buf, n);
        fclose(f);
        run_local(&a.w, sb.data ? sb.data : "");
        sb_free(&sb);
    }
    if (!o->offline && o->model[0]) {
        llm_config lc;
        memset(&lc, 0, sizeof lc);
        str_copy(lc.host, sizeof lc.host, host);
        lc.port = port;
        str_copy(lc.model, sizeof lc.model, o->model);
        str_copy(lc.lang, sizeof lc.lang, o->lang);
        lc.temperature = o->temperature;
        lc.num_ctx = o->num_ctx;
        lc.num_predict = 1800;
        lc.timeout_s = 300;
        lc.screen_w = work.w;
        lc.figure_h = (int)(170.0f * o->scale);
        lc.dump = o->dump;
        a.llm = llm_create(&lc, &a.w);
        post_event(&a, o->event[0] ? o->event : "startup: the program was just started", true);
    }
    const float dt = 1.0f / 30.0f;
    int frames = (int)(o->seconds / dt);
    int snap = o->snap_every > 0 ? (int)(o->snap_every / dt) : 0;
    int snapn = 0;
    for (int i = 0; i <= frames; i++) {
        if (a.llm) sleep_ms(33);                       /* real time, so the model thread can answer */
        world_update(&a.w, dt);
        ui_update(&a.ui, &a.w, dt);
        bool last = i == frames;
        if (last || (snap && i > 0 && i % snap == 0)) {
            /* desktop-ish backdrop so transparency is visible */
            cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
            cairo_pattern_t *g = cairo_pattern_create_linear(0, 0, 0, H);
            cairo_pattern_add_color_stop_rgb(g, 0, 0.45, 0.62, 0.82);
            cairo_pattern_add_color_stop_rgb(g, 1, 0.80, 0.86, 0.92);
            cairo_set_source(cr, g);
            cairo_paint(cr);
            cairo_pattern_destroy(g);
            cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
            cairo_rectangle(cr, 0, H - 48, W, 48);
            cairo_set_source_rgb(cr, 0.16, 0.17, 0.2);
            cairo_fill(cr);
            draw_scene(&a, cr);
            char name[600];
            if (last) snprintf(name, sizeof name, "%s", o->headless_png);
            else {
                snprintf(name, sizeof name, "%s", o->headless_png);
                char *dot = strrchr(name, '.');
                char suffix[32];
                snprintf(suffix, sizeof suffix, "-%03d.png", ++snapn);
                if (dot) strcpy(dot, suffix); else strcat(name, suffix);
            }
            cairo_surface_write_to_png(sf, name);
            LOGI("wrote %s (t=%.1fs)", name, (double)i * dt);
        }
    }
    LOGI("headless done: %d commands executed", a.w.cmds_run);
    llm_destroy(a.llm);
    world_destroy(&a.w);
    cairo_destroy(cr);
    cairo_surface_destroy(sf);
    return 0;
}

static int run_desktop(options *o, const char *host, int port)
{
    app a;
    memset(&a, 0, sizeof a);
    a.opt = *o;
    plat_opts po;
    memset(&po, 0, sizeof po);
    po.force_override = o->override_redirect;
    po.force_opaque = o->opaque;
    str_copy(po.screen, sizeof po.screen, o->screen);
    a.pl = plat_create(&po);
    if (!a.pl) return 1;
    int W, H;
    plat_surface_size(a.pl, &W, &H);
    irect work;
    plat_workarea(a.pl, &work);
    world_init(&a.w, W, H, work, o->scale);
    ui_init(&a.ui, o->lang);
    frand_seed((uint32_t)(now_sec() * 1000.0) | 1u);

    if (!o->offline && o->model[0]) {
        llm_config lc;
        memset(&lc, 0, sizeof lc);
        str_copy(lc.host, sizeof lc.host, host);
        lc.port = port;
        str_copy(lc.model, sizeof lc.model, o->model);
        str_copy(lc.lang, sizeof lc.lang, o->lang);
        lc.temperature = o->temperature;
        lc.num_ctx = o->num_ctx;
        lc.num_predict = 1800;
        lc.timeout_s = 300;
        lc.screen_w = work.w;
        lc.figure_h = (int)(170.0f * o->scale);
        lc.dump = o->dump;
        {
            plat_monitor mons[8];
            int nm = plat_surface_monitors(a.pl, mons, 8);
            if (nm > 1) {
                lc.nmon = nm;
                for (int i = 0; i < nm; i++) {
                    lc.mon_px[i] = mons[i].w;
                    lc.mon_pct0[i] = (int)(world_x_to_pct(&a.w, (float)mons[i].x) + 0.5f);
                    lc.mon_pct1[i] = (int)(world_x_to_pct(&a.w, (float)(mons[i].x + mons[i].w)) + 0.5f);
                    if (lc.mon_pct0[i] < 0) lc.mon_pct0[i] = 0;
                    if (lc.mon_pct1[i] > 100) lc.mon_pct1[i] = 100;
                }
            }
        }
        a.llm = llm_create(&lc, &a.w);
        char ev[160];
        snprintf(ev, sizeof ev, "startup: the program was just started (screen %dx%d)", work.w, work.h);
        post_event(&a, ev, true);
        a.idle_deadline = now_sec() + 100000.0;
    } else {
        LOGI("running without a language model (idle behaviour only)");
    }

    if (o->script[0]) {                                     /* demo / test scene executed at startup */
        FILE *sf_ = fopen(o->script, "rb");
        if (sf_) {
            strbuf sb;
            sb_init(&sb);
            char buf[4096];
            size_t n;
            while ((n = fread(buf, 1, sizeof buf, sf_)) > 0) sb_putn(&sb, buf, n);
            fclose(sf_);
            run_local(&a.w, sb.data ? sb.data : "");
            sb_free(&sb);
        } else LOGW("cannot open script %s", o->script);
    }
    a.running = true;
    a.last_activity = now_sec();
    double last = now_sec();
    irect prev = { 0, 0, 0, 0 };
    cairo_surface_t *sf = plat_surface(a.pl);
    cairo_t *cr = cairo_create(sf);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    while (a.running && !g_quit) {
        double t0 = now_sec();
        bool active = a.w.fig.walking || a.w.fig.anim_active || a.dragging || a.w.bub.active || a.ui.chat_open ||
                      a.ui.menu_open || a.ui.thinking || a.w.blk != BLK_NONE || a.w.qlen > 0 || a.petting;
        double interval = active ? 0.016 : 0.033;

        /* events until the next frame is due */
        for (;;) {
            double left = (t0 + interval) - now_sec();
            pev ev;
            if (!plat_poll(a.pl, &ev, left > 0 ? (int)(left * 1000.0) : 0)) break;
            on_event(&a, &ev);
            if (!a.running) break;
        }
        double t = now_sec();
        float dt = (float)(t - last);
        last = t;

        /* global pointer: gaze + "mouse near" even when the pointer is over other windows */
        int px, py, btn;
        if (plat_pointer(a.pl, &px, &py, &btn) && !a.dragging) {
            a.w.mouse = v2((float)px, (float)py);
            a.w.mouse_valid = true;
            /* the input shape hides pointer events over transparent areas, so re-check hover by polling */
            if (!a.prop_dragging && !a.pressing && !a.press_prop[0]) update_hover(&a, px, py);
        }
        app_tick(&a, t);
        world_update(&a.w, dt);
        ui_update(&a.ui, &a.w, dt);

        irect cur = scene_bounds(&a, cr);
        irect dirty = irect_union(prev, cur);
        dirty.x = clampi(dirty.x, 0, W);
        dirty.y = clampi(dirty.y, 0, H);
        if (dirty.x + dirty.w > W) dirty.w = W - dirty.x;
        if (dirty.y + dirty.h > H) dirty.h = H - dirty.y;
        if (dirty.w > 0 && dirty.h > 0) {
            cairo_save(cr);
            cairo_rectangle(cr, dirty.x, dirty.y, dirty.w, dirty.h);
            cairo_clip(cr);
            cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
            cairo_paint(cr);
            cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
            draw_scene(&a, cr);
            cairo_restore(cr);
            plat_present(a.pl, dirty);
        }
        prev = cur;
        update_input_region(&a);
    }

    cairo_destroy(cr);
    llm_destroy(a.llm);
    world_destroy(&a.w);
    plat_destroy(a.pl);
    return 0;
}

int main(int argc, char **argv)
{
    setlocale(LC_NUMERIC, "C");          /* JSON and option parsing must never use a decimal comma */
    options o;
    if (!parse_args(argc, argv, &o)) return 2;

    char host[128] = "";
    int port = 11434;
    if (!select_model(&o, host, &port)) return 2;

    if (!strcmp(o.screen, "list")) {
        plat_monitor m[16];
        int n = plat_list_monitors(m, 16);
        if (n == 0) printf("no monitor information available (single screen assumed)\n");
        for (int i = 0; i < n; i++)
            printf("%d: %s  %dx%d+%d+%d%s\n", i + 1, m[i].name, m[i].w, m[i].h, m[i].x, m[i].y, m[i].primary ? "  (primary)" : "");
        return 0;
    }
    if (o.list_models) {
        int n = llm_list_models(host, port, NULL, 0);
        return n < 0 ? 1 : 0;
    }
    if (o.headless_png[0]) {
        frand_seed(12345);
        return run_headless(&o, host, port);
    }

    if (!o.offline && !o.model[0]) {
        char first[160];
        int n = llm_list_models(host, port, first, sizeof first);
        if (n > 0) {
            LOGI("no --model given, using '%s' (see the list above, choose with --model <name>)", first);
            str_copy(o.model, sizeof o.model, first);
        } else {
            LOGW("no model available - starting without a language model");
            o.offline = true;
        }
    }
    return run_desktop(&o, host, port);
}
