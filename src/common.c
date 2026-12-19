/* common.c */
#include "common.h"
#include <ctype.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

int g_verbose = 0;
int g_chat_log = 0;

void log_msg(const char *level, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "[%s] ", level);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

double now_sec(void)
{
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

void sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
#endif
}

void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "out of memory\n"); exit(1); }
    return p;
}
void *xcalloc(size_t n, size_t sz)
{
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) { fprintf(stderr, "out of memory\n"); exit(1); }
    return p;
}
void *xrealloc(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p) { fprintf(stderr, "out of memory\n"); exit(1); }
    return p;
}
char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = xmalloc(n);
    memcpy(d, s, n);
    return d;
}

size_t str_copy(char *dst, size_t cap, const char *src)
{
    size_t n = strlen(src);
    if (cap == 0) return n;
    size_t c = n < cap - 1 ? n : cap - 1;
    memcpy(dst, src, c);
    dst[c] = 0;
    return n;
}

char *str_trim(char *s)
{
    while (*s && isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = 0;
    return s;
}

bool str_ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return *a == *b;
}

bool str_istarts(const char *s, const char *prefix)
{
    for (; *prefix; s++, prefix++)
        if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
    return true;
}

void str_lower(char *s)
{
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

int utf8_next(const char *s, int i)
{
    if (!s[i]) return i;
    i++;
    while (s[i] && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
    return i;
}

int utf8_prev(const char *s, int i)
{
    if (i <= 0) return 0;
    i--;
    while (i > 0 && ((unsigned char)s[i] & 0xC0) == 0x80) i--;
    return i;
}

/* ---- colors ---- */

color color_mix(color a, color b, float t)
{
    return rgba(lerpf(a.r, b.r, t), lerpf(a.g, b.g, t), lerpf(a.b, b.b, t), lerpf(a.a, b.a, t));
}

color color_shade(color c, float amount)
{
    if (amount < 0) return rgba(c.r * (1 + amount), c.g * (1 + amount), c.b * (1 + amount), c.a);
    return rgba(lerpf(c.r, 1, amount), lerpf(c.g, 1, amount), lerpf(c.b, 1, amount), c.a);
}

static const struct { const char *name; unsigned rgb; } k_names[] = {
    { "black", 0x000000 }, { "white", 0xffffff }, { "red", 0xe03030 }, { "green", 0x3aa04a },
    { "blue", 0x3060d0 }, { "yellow", 0xf0d030 }, { "orange", 0xf09030 }, { "purple", 0x8040b0 },
    { "pink", 0xf080b0 }, { "brown", 0x8a5a2b }, { "gray", 0x808080 }, { "grey", 0x808080 },
    { "cyan", 0x30c0d0 }, { "magenta", 0xd030a0 }, { "beige", 0xe8d8b0 }, { "gold", 0xd8b030 },
    { "silver", 0xc0c0c8 }, { "navy", 0x203070 }, { "teal", 0x208080 }, { "lime", 0x90d030 },
    { "maroon", 0x802030 }, { "olive", 0x808030 }, { "turquoise", 0x30d0c0 }, { "violet", 0x9060d0 },
    { "lavender", 0xc0a8e8 }, { "mint", 0xa0e8c0 }, { "peach", 0xf8c0a0 }, { "cream", 0xf8f0d8 },
    { "tan", 0xc8a070 }, { "darkbrown", 0x4a2c14 }, { "lightbrown", 0xb08050 }, { "darkgray", 0x404040 },
    { "lightgray", 0xc8c8c8 }, { "darkgreen", 0x1f6030 }, { "lightblue", 0x90c0f0 }, { "darkblue", 0x182060 },
    { "skin", 0xf2c8a0 }, { "wood", 0x9a6a3a }, { "transparent", 0x000000 },
};

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool color_parse(const char *s, color *out)
{
    if (!s || !*s) return false;
    if (*s == '#') {
        s++;
        size_t n = strlen(s);
        int v[8];
        if (n != 3 && n != 4 && n != 6 && n != 8) return false;
        for (size_t i = 0; i < n; i++) { v[i] = hexv(s[i]); if (v[i] < 0) return false; }
        float r, g, b, a = 1.0f;
        if (n <= 4) {
            r = (float)(v[0] * 17) / 255.0f; g = (float)(v[1] * 17) / 255.0f; b = (float)(v[2] * 17) / 255.0f;
            if (n == 4) a = (float)(v[3] * 17) / 255.0f;
        } else {
            r = (float)(v[0] * 16 + v[1]) / 255.0f; g = (float)(v[2] * 16 + v[3]) / 255.0f;
            b = (float)(v[4] * 16 + v[5]) / 255.0f;
            if (n == 8) a = (float)(v[6] * 16 + v[7]) / 255.0f;
        }
        *out = rgba(r, g, b, a);
        return true;
    }
    char buf[32];
    size_t i = 0;
    for (; s[i] && i < sizeof buf - 1; i++) buf[i] = (char)tolower((unsigned char)s[i]);
    buf[i] = 0;
    for (size_t k = 0; k < sizeof k_names / sizeof k_names[0]; k++) {
        if (strcmp(buf, k_names[k].name) == 0) {
            unsigned c = k_names[k].rgb;
            *out = rgba((float)((c >> 16) & 255) / 255.0f, (float)((c >> 8) & 255) / 255.0f,
                        (float)(c & 255) / 255.0f, strcmp(buf, "transparent") == 0 ? 0.0f : 1.0f);
            return true;
        }
    }
    /* bare hex without '#', e.g. "ff8800" - small models forget the hash */
    if (strlen(buf) == 6 || strlen(buf) == 3) {
        char tmp[40];
        snprintf(tmp, sizeof tmp, "#%s", buf);
        return color_parse(tmp, out);
    }
    return false;
}

/* ---- random ---- */
static uint32_t g_rng = 0x2545F491u;
void frand_seed(uint32_t s) { g_rng = s ? s : 1u; }
float frand(void)
{
    uint32_t x = g_rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    g_rng = x;
    return (float)(x & 0xFFFFFF) / (float)0x1000000;
}
