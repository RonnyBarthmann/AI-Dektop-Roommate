/* json.c */
#include "json.h"
#include "common.h"
#include <ctype.h>
#include <stdarg.h>

/* ---------- strbuf ---------- */

void sb_init(strbuf *sb) { sb->data = NULL; sb->len = sb->cap = 0; }
void sb_free(strbuf *sb) { free(sb->data); sb_init(sb); }
void sb_clear(strbuf *sb) { sb->len = 0; if (sb->data) sb->data[0] = 0; }

static void sb_reserve(strbuf *sb, size_t extra)
{
    if (sb->len + extra + 1 <= sb->cap) return;
    size_t nc = sb->cap ? sb->cap : 256;
    while (nc < sb->len + extra + 1) nc *= 2;
    sb->data = xrealloc(sb->data, nc);
    sb->cap = nc;
}
void sb_putc(strbuf *sb, char c)
{
    sb_reserve(sb, 1);
    sb->data[sb->len++] = c;
    sb->data[sb->len] = 0;
}
void sb_putn(strbuf *sb, const char *s, size_t n)
{
    sb_reserve(sb, n);
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = 0;
}
void sb_puts(strbuf *sb, const char *s) { sb_putn(sb, s, strlen(s)); }
void sb_printf(strbuf *sb, const char *fmt, ...)
{
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        sb_reserve(sb, (size_t)n);
        vsnprintf(sb->data + sb->len, (size_t)n + 1, fmt, ap2);
        sb->len += (size_t)n;
    }
    va_end(ap2);
}

void sb_json_escape(strbuf *sb, const char *s)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"':  sb_puts(sb, "\\\""); break;
        case '\\': sb_puts(sb, "\\\\"); break;
        case '\n': sb_puts(sb, "\\n"); break;
        case '\r': sb_puts(sb, "\\r"); break;
        case '\t': sb_puts(sb, "\\t"); break;
        default:
            if (c < 0x20) sb_printf(sb, "\\u%04x", c);
            else sb_putc(sb, (char)c);
        }
    }
}

/* ---------- parser ---------- */

typedef struct { const char *p; int depth; } jparser;

static void skip_ws(jparser *ps) { while (*ps->p && isspace((unsigned char)*ps->p)) ps->p++; }

static jnode *node_new(jtype t)
{
    jnode *n = xcalloc(1, sizeof *n);
    n->type = t;
    return n;
}

void json_free(jnode *n)
{
    while (n) {
        jnode *next = n->next;
        json_free(n->child);
        free(n->key);
        free(n->str);
        free(n);
        n = next;
    }
}

static void put_utf8(strbuf *sb, unsigned cp)
{
    if (cp < 0x80) sb_putc(sb, (char)cp);
    else if (cp < 0x800) { sb_putc(sb, (char)(0xC0 | (cp >> 6))); sb_putc(sb, (char)(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
        sb_putc(sb, (char)(0xE0 | (cp >> 12)));
        sb_putc(sb, (char)(0x80 | ((cp >> 6) & 0x3F)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3F)));
    } else {
        sb_putc(sb, (char)(0xF0 | (cp >> 18)));
        sb_putc(sb, (char)(0x80 | ((cp >> 12) & 0x3F)));
        sb_putc(sb, (char)(0x80 | ((cp >> 6) & 0x3F)));
        sb_putc(sb, (char)(0x80 | (cp & 0x3F)));
    }
}

static int hex4(const char *p, unsigned *out)
{
    unsigned v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

/* parses a string starting at the opening quote; returns malloc'd UTF-8 or NULL */
static char *parse_string(jparser *ps)
{
    if (*ps->p != '"') return NULL;
    ps->p++;
    strbuf sb;
    sb_init(&sb);
    while (*ps->p && *ps->p != '"') {
        char c = *ps->p++;
        if (c != '\\') { sb_putc(&sb, c); continue; }
        char e = *ps->p++;
        switch (e) {
        case 'n': sb_putc(&sb, '\n'); break;
        case 't': sb_putc(&sb, '\t'); break;
        case 'r': sb_putc(&sb, '\r'); break;
        case 'b': sb_putc(&sb, '\b'); break;
        case 'f': sb_putc(&sb, '\f'); break;
        case '/': sb_putc(&sb, '/'); break;
        case '\\': sb_putc(&sb, '\\'); break;
        case '"': sb_putc(&sb, '"'); break;
        case 'u': {
            unsigned cp;
            if (!hex4(ps->p, &cp)) { sb_free(&sb); return NULL; }
            ps->p += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && ps->p[0] == '\\' && ps->p[1] == 'u') {
                unsigned lo;
                if (hex4(ps->p + 2, &lo) && lo >= 0xDC00 && lo < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    ps->p += 6;
                }
            }
            put_utf8(&sb, cp);
            break;
        }
        default: sb_free(&sb); return NULL;
        }
    }
    if (*ps->p != '"') { sb_free(&sb); return NULL; }
    ps->p++;
    if (!sb.data) return xstrdup("");
    return sb.data;
}

static jnode *parse_value(jparser *ps);

static jnode *parse_container(jparser *ps, char open, char close, jtype t)
{
    if (++ps->depth > 64) return NULL;
    ps->p++; /* open */
    jnode *n = node_new(t);
    jnode **tail = &n->child;
    skip_ws(ps);
    if (*ps->p == close) { ps->p++; ps->depth--; return n; }
    for (;;) {
        skip_ws(ps);
        char *key = NULL;
        if (open == '{') {
            key = parse_string(ps);
            if (!key) goto fail;
            skip_ws(ps);
            if (*ps->p != ':') { free(key); goto fail; }
            ps->p++;
        }
        jnode *v = parse_value(ps);
        if (!v) { free(key); goto fail; }
        v->key = key;
        *tail = v;
        tail = &v->next;
        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == close) { ps->p++; break; }
        goto fail;
    }
    ps->depth--;
    return n;
fail:
    json_free(n);
    return NULL;
}

static jnode *parse_value(jparser *ps)
{
    skip_ws(ps);
    char c = *ps->p;
    if (c == '{') return parse_container(ps, '{', '}', J_OBJ);
    if (c == '[') return parse_container(ps, '[', ']', J_ARR);
    if (c == '"') {
        char *s = parse_string(ps);
        if (!s) return NULL;
        jnode *n = node_new(J_STR);
        n->str = s;
        return n;
    }
    if (strncmp(ps->p, "true", 4) == 0)  { ps->p += 4; jnode *n = node_new(J_BOOL); n->num = 1; return n; }
    if (strncmp(ps->p, "false", 5) == 0) { ps->p += 5; return node_new(J_BOOL); }
    if (strncmp(ps->p, "null", 4) == 0)  { ps->p += 4; return node_new(J_NULL); }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end;
        double d = strtod(ps->p, &end);
        if (end == ps->p) return NULL;
        ps->p = end;
        jnode *n = node_new(J_NUM);
        n->num = d;
        return n;
    }
    return NULL;
}

jnode *json_parse(const char *text)
{
    jparser ps = { text, 0 };
    jnode *n = parse_value(&ps);
    if (!n) return NULL;
    skip_ws(&ps);
    if (*ps.p) { json_free(n); return NULL; }
    return n;
}

const jnode *json_get(const jnode *obj, const char *key)
{
    if (!obj || obj->type != J_OBJ) return NULL;
    for (const jnode *c = obj->child; c; c = c->next)
        if (c->key && strcmp(c->key, key) == 0) return c;
    return NULL;
}

const jnode *json_path(const jnode *obj, ...)
{
    va_list ap;
    va_start(ap, obj);
    const char *k;
    while (obj && (k = va_arg(ap, const char *)) != NULL) obj = json_get(obj, k);
    va_end(ap);
    return obj;
}

const char *json_str(const jnode *n, const char *fallback) { return (n && n->type == J_STR) ? n->str : fallback; }
double json_num(const jnode *n, double fallback) { return (n && (n->type == J_NUM || n->type == J_BOOL)) ? n->num : fallback; }
bool json_bool(const jnode *n, bool fallback) { return (n && (n->type == J_BOOL || n->type == J_NUM)) ? n->num != 0 : fallback; }
