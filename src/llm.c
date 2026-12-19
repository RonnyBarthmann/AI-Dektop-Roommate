/* llm.c - talks to Ollama (/api/chat, streaming) and feeds the reply line by line into the command parser */
#include "llm.h"
#include "http.h"
#include "cmd.h"
#include <pthread.h>

#define MAX_HISTORY 40             /* messages kept besides the system prompt (large contexts are fine) */
#define EVENT_CAP   3000

typedef struct { char *role; char *content; } msg;

struct llm {
    llm_config cfg;
    world     *w;
    pthread_t  th;
    pthread_mutex_t mtx;
    volatile int quit;
    volatile int cancel;
    bool       started;

    /* inbox */
    strbuf     events;
    char      *state_desc;
    bool       urgent;
    double     last_event_t;
    double     last_request_t;
    bool       has_events;

    /* status */
    llm_state  state;
    char       err[200];
    int        done_count;
    double     retry_at;
    int        fail_count;

    /* conversation */
    char      *system;
    msg        hist[MAX_HISTORY];
    int        nhist;

    /* current response */
    strbuf     reply;            /* raw reply text for history */
    strbuf     partial;          /* partial line */
    cmdparser  parser;
    bool       in_think;
    bool       first_emit;
};

/* ---------- list models ---------- */

int llm_list_models(const char *host, int port, char *first_name, size_t first_cap)
{
    http_result r;
    if (first_name && first_cap) first_name[0] = 0;
    if (!http_request(host, port, "GET", "/api/tags", NULL, NULL, NULL, NULL, 10, &r)) {
        LOGE("cannot list models at %s:%d: %s (HTTP %d)", host, port, r.err[0] ? r.err : "request failed", r.status);
        http_result_free(&r);
        return -1;
    }
    jnode *root = json_parse(r.body);
    http_result_free(&r);
    if (!root) { LOGE("invalid answer from server"); return -1; }
    const jnode *models = json_get(root, "models");
    int n = 0;
    for (const jnode *m = models ? models->child : NULL; m; m = m->next) {
        const char *name = json_str(json_get(m, "name"), json_str(json_get(m, "model"), NULL));
        if (!name) continue;
        printf("%s\n", name);
        if (n == 0 && first_name) str_copy(first_name, first_cap, name);
        n++;
    }
    json_free(root);
    return n;
}

/* ---------- history ---------- */

static void hist_push(llm *l, const char *role, const char *content)
{
    if (l->nhist == MAX_HISTORY) {
        free(l->hist[0].role);
        free(l->hist[0].content);
        memmove(&l->hist[0], &l->hist[1], (size_t)(MAX_HISTORY - 1) * sizeof(msg));
        l->nhist--;
    }
    l->hist[l->nhist].role = xstrdup(role);
    l->hist[l->nhist].content = xstrdup(content);
    l->nhist++;
    /* the history must start with a user message */
    while (l->nhist > 0 && strcmp(l->hist[0].role, "user") != 0) {
        free(l->hist[0].role);
        free(l->hist[0].content);
        memmove(&l->hist[0], &l->hist[1], (size_t)(l->nhist - 1) * sizeof(msg));
        l->nhist--;
    }
}

/* ---------- reply processing ---------- */

static void on_cmd(cmd *c, void *user)
{
    llm *l = user;
    if (l->first_emit) {                  /* a new answer starts: forget what was still queued from the old one */
        world_drop_pending(l->w);
        l->first_emit = false;
    }
    world_push(l->w, c);
}

/* removes <think>..</think> sections from a line; returns pointer to the text that should be parsed (or NULL) */
static void process_line(llm *l, char *line)
{
    char out[1024];
    size_t on = 0;
    char *p = line;
    while (*p) {
        if (l->in_think) {
            char *e = strstr(p, "</think>");
            if (!e) break;                       /* rest of the line is inside <think> */
            p = e + 8;
            l->in_think = false;
        } else {
            char *s = strstr(p, "<think>");
            size_t n = s ? (size_t)(s - p) : strlen(p);
            if (on + n >= sizeof out) n = sizeof out - 1 - on;
            memcpy(out + on, p, n);
            on += n;
            if (!s) break;
            p = s + 7;
            l->in_think = true;
        }
    }
    out[on] = 0;
    if (!str_trim(out)[0]) return;
    if (l->cfg.dump) fprintf(stderr, "  < %s\n", out);
    cmdparser_line(&l->parser, str_trim(out));
}

static void feed_text(llm *l, const char *text)
{
    sb_puts(&l->reply, text);
    for (const char *p = text; *p; p++) {
        if (*p == '\n') {
            if (l->partial.len) process_line(l, l->partial.data);
            sb_clear(&l->partial);
        } else {
            sb_putc(&l->partial, *p);
        }
    }
}

static bool on_stream_line(const char *line, void *user)
{
    llm *l = user;
    jnode *j = json_parse(line);
    if (!j) return true;
    const jnode *err = json_get(j, "error");
    if (err) {
        snprintf(l->err, sizeof l->err, "%s", json_str(err, "unknown error"));
        json_free(j);
        return false;
    }
    const char *content = json_str(json_path(j, "message", "content", NULL), NULL);
    if (content && *content) feed_text(l, content);
    bool done = json_bool(json_get(j, "done"), false);
    json_free(j);
    (void)done;
    return !l->quit;
}

/* ---------- request ---------- */

static bool do_request(llm *l, const char *user_msg)
{
    strbuf body;
    sb_init(&body);
    sb_puts(&body, "{\"model\":\"");
    sb_json_escape(&body, l->cfg.model);
    sb_puts(&body, "\",\"stream\":true,\"keep_alive\":\"30m\",\"messages\":[{\"role\":\"system\",\"content\":\"");
    sb_json_escape(&body, l->system);
    sb_putc(&body, '"');
    sb_putc(&body, '}');
    for (int i = 0; i < l->nhist; i++) {
        sb_puts(&body, ",{\"role\":\"");
        sb_json_escape(&body, l->hist[i].role);
        sb_puts(&body, "\",\"content\":\"");
        sb_json_escape(&body, l->hist[i].content);
        sb_puts(&body, "\"}");
    }
    sb_puts(&body, ",{\"role\":\"user\",\"content\":\"");
    sb_json_escape(&body, user_msg);
    /* temperature written with integers: printf("%f") would emit a decimal comma in e.g. German locales
     * and produce invalid JSON */
    int t100 = (int)(clampf(l->cfg.temperature, 0.0f, 2.0f) * 100.0f + 0.5f);
    sb_printf(&body, "\"}],\"options\":{\"temperature\":%d.%02d,\"num_predict\":%d", t100 / 100, t100 % 100, l->cfg.num_predict);
    if (l->cfg.num_ctx > 0) sb_printf(&body, ",\"num_ctx\":%d", l->cfg.num_ctx);   /* otherwise: the server's own setting */
    sb_puts(&body, "}}");

    sb_clear(&l->reply);
    sb_clear(&l->partial);
    l->in_think = false;
    l->first_emit = true;
    l->err[0] = 0;
    cmdparser_init(&l->parser, on_cmd, l);

    http_result r;
    bool ok = http_request(l->cfg.host, l->cfg.port, "POST", "/api/chat", body.data, on_stream_line, l, &l->cancel, l->cfg.timeout_s, &r);
    sb_free(&body);
    if (l->partial.len) { process_line(l, l->partial.data); sb_clear(&l->partial); }
    cmdparser_flush(&l->parser);
    if (!ok && !l->err[0]) {
        if (r.err[0]) snprintf(l->err, sizeof l->err, "%s", r.err);
        else snprintf(l->err, sizeof l->err, "HTTP %d", r.status);
    }
    if (ok && l->cfg.dump && l->parser.unknown) fprintf(stderr, "  (%d lines not understood)\n", l->parser.unknown);
    http_result_free(&r);
    if (l->err[0]) return false;

    if (l->reply.len > 0) {
        hist_push(l, "user", user_msg);
        hist_push(l, "assistant", l->reply.data);
    }
    return true;
}

static void *thread_main(void *arg)
{
    llm *l = arg;
    while (!l->quit) {
        sleep_ms(50);
        double t = now_sec();
        pthread_mutex_lock(&l->mtx);
        bool go = false;
        if (l->has_events && l->state != LLM_BUSY && t >= l->retry_at) {
            double debounce = l->urgent ? 0.05 : 0.9;
            double gap = l->urgent ? 0.3 : 2.0;
            if (t - l->last_event_t >= debounce && t - l->last_request_t >= gap) go = true;
        }
        char *msgtxt = NULL;
        if (go) {
            strbuf m;
            sb_init(&m);
            sb_puts(&m, "[world]\n  ");
            sb_puts(&m, l->state_desc ? l->state_desc : "(unknown)");
            sb_puts(&m, "\n[events]\n");
            sb_putn(&m, l->events.data ? l->events.data : "", l->events.len);
            msgtxt = m.data;
            sb_clear(&l->events);
            l->has_events = false;
            l->urgent = false;
            l->state = LLM_BUSY;
        }
        pthread_mutex_unlock(&l->mtx);
        if (!go) continue;

        if (l->cfg.dump) fprintf(stderr, "> %s\n", msgtxt);
        bool ok = do_request(l, msgtxt);
        pthread_mutex_lock(&l->mtx);
        l->last_request_t = now_sec();
        if (ok) {
            l->state = LLM_IDLE;
            l->fail_count = 0;
            l->done_count++;
        } else if (!l->quit) {
            l->state = LLM_ERROR;
            l->fail_count++;
            double backoff = l->fail_count < 3 ? 4.0 : (l->fail_count < 6 ? 15.0 : 45.0);
            l->retry_at = now_sec() + backoff;
            LOGW("ollama request failed: %s (retry in %.0fs)", l->err, backoff);
            /* keep the event text so it is retried */
            if (l->events.len + strlen(msgtxt) < EVENT_CAP) {
                /* re-queue the events portion only */
                const char *ev = strstr(msgtxt, "[events]\n");
                if (ev) { sb_puts(&l->events, ev + 9); l->has_events = true; }
            }
        }
        pthread_mutex_unlock(&l->mtx);
        free(msgtxt);
    }
    return NULL;
}

/* ---------- public ---------- */

llm *llm_create(const llm_config *cfg, world *w)
{
    llm *l = xcalloc(1, sizeof *l);
    l->cfg = *cfg;
    l->w = w;
    pthread_mutex_init(&l->mtx, NULL);
    sb_init(&l->events);
    sb_init(&l->reply);
    sb_init(&l->partial);
    strbuf sp;
    sb_init(&sp);
    llm_build_system_prompt(&sp, cfg->lang, cfg->screen_w, cfg->figure_h);
    l->system = sp.data;
    l->state = LLM_IDLE;
    if (cfg->dump) fprintf(stderr, "=== system prompt (%zu chars) ===\n%s\n=================\n", strlen(l->system), l->system);
    if (pthread_create(&l->th, NULL, thread_main, l) == 0) l->started = true;
    return l;
}

void llm_destroy(llm *l)
{
    if (!l) return;
    l->quit = 1;
    l->cancel = 1;
    if (l->started) pthread_join(l->th, NULL);
    for (int i = 0; i < l->nhist; i++) { free(l->hist[i].role); free(l->hist[i].content); }
    sb_free(&l->events);
    sb_free(&l->reply);
    sb_free(&l->partial);
    free(l->state_desc);
    free(l->system);
    pthread_mutex_destroy(&l->mtx);
    free(l);
}

void llm_post(llm *l, const char *event, bool urgent, const char *state_desc)
{
    pthread_mutex_lock(&l->mtx);
    if (l->events.len + strlen(event) + 4 < EVENT_CAP) {
        sb_puts(&l->events, "  ");
        sb_puts(&l->events, event);
        sb_putc(&l->events, '\n');
        l->has_events = true;
    }
    if (urgent) l->urgent = true;
    l->last_event_t = now_sec();
    if (state_desc) { free(l->state_desc); l->state_desc = xstrdup(state_desc); }
    pthread_mutex_unlock(&l->mtx);
}

llm_state llm_get_state(llm *l)
{
    pthread_mutex_lock(&l->mtx);
    llm_state s = l->state;
    pthread_mutex_unlock(&l->mtx);
    return s;
}

const char *llm_last_error(llm *l) { return l->err; }
int llm_requests_done(llm *l) { return l->done_count; }
