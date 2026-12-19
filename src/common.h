/* common.h - shared helpers: math, colors, logging, strings, time */
#ifndef COMMON_H
#define COMMON_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct { float x, y; } vec2;
typedef struct { float r, g, b, a; } color;
typedef struct { int x, y, w, h; } irect;

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int   clampi(int v, int lo, int hi)       { return v < lo ? lo : (v > hi ? hi : v); }
static inline float lerpf(float a, float b, float t)    { return a + (b - a) * t; }
static inline vec2  v2(float x, float y)                { vec2 v = { x, y }; return v; }
static inline vec2  v2add(vec2 a, vec2 b)               { return v2(a.x + b.x, a.y + b.y); }
static inline vec2  v2sub(vec2 a, vec2 b)               { return v2(a.x - b.x, a.y - b.y); }
static inline vec2  v2mul(vec2 a, float s)              { return v2(a.x * s, a.y * s); }
static inline float v2len(vec2 a)                       { return sqrtf(a.x * a.x + a.y * a.y); }
static inline vec2  v2lerp(vec2 a, vec2 b, float t)     { return v2(lerpf(a.x, b.x, t), lerpf(a.y, b.y, t)); }
/* point at distance len from p in direction "angle", where angle 0 = straight down,
 * positive = towards +x (screen right). This is the angle convention of the skeleton. */
static inline vec2  v2dir(vec2 p, float angle, float len) {
    return v2(p.x + sinf(angle) * len, p.y + cosf(angle) * len);
}

static inline color rgba(float r, float g, float b, float a) { color c = { r, g, b, a }; return c; }
static inline color rgb(float r, float g, float b)           { return rgba(r, g, b, 1.0f); }
color color_mix(color a, color b, float t);
color color_shade(color c, float amount);  /* amount <0 darker, >0 lighter */
/* parses "#rgb", "#rrggbb", "#rrggbbaa" or a color name; returns false on failure */
bool  color_parse(const char *s, color *out);

/* logging */
extern int g_verbose;
extern int g_chat_log;      /* print the conversation ("Ich: ..." / "Pet: ...") to stdout */
void log_msg(const char *level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define LOGI(...) log_msg("info", __VA_ARGS__)
#define LOGW(...) log_msg("warn", __VA_ARGS__)
#define LOGE(...) log_msg("error", __VA_ARGS__)
#define LOGD(...) do { if (g_verbose) log_msg("debug", __VA_ARGS__); } while (0)

/* time (monotonic seconds) and sleeping */
double now_sec(void);
void   sleep_ms(int ms);

/* memory / strings */
void  *xmalloc(size_t n);
void  *xcalloc(size_t n, size_t sz);
void  *xrealloc(void *p, size_t n);
char  *xstrdup(const char *s);
size_t str_copy(char *dst, size_t cap, const char *src);
char  *str_trim(char *s);                       /* trims in place, returns s (maybe advanced) */
bool   str_ieq(const char *a, const char *b);   /* case-insensitive equality */
bool   str_istarts(const char *s, const char *prefix);
void   str_lower(char *s);
/* UTF-8: count/advance helpers used by text widgets */
int    utf8_next(const char *s, int i);         /* index of next code point */
int    utf8_prev(const char *s, int i);         /* index of previous code point */
/* pseudo random in [0,1) - deterministic xorshift, good enough for animation */
float  frand(void);
void   frand_seed(uint32_t s);

#endif
