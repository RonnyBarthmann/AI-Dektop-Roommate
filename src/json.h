/* json.h - tiny JSON parser (enough for Ollama responses) and string escaper */
#ifndef JSON_H
#define JSON_H

#include <stddef.h>
#include <stdbool.h>

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } jtype;

typedef struct jnode {
    jtype type;
    char *key;            /* set for object members */
    char *str;            /* J_STR */
    double num;           /* J_NUM / J_BOOL (0/1) */
    struct jnode *child;  /* first child (J_ARR / J_OBJ) */
    struct jnode *next;   /* next sibling */
} jnode;

/* parse a complete JSON text; returns NULL on error. Free with json_free(). */
jnode *json_parse(const char *text);
void   json_free(jnode *n);

/* object member lookup (NULL if missing or n is not an object) */
const jnode *json_get(const jnode *obj, const char *key);
/* path lookup: json_path(n, "message", "content", NULL) */
const jnode *json_path(const jnode *obj, ...);
const char  *json_str(const jnode *n, const char *fallback);
double       json_num(const jnode *n, double fallback);
bool         json_bool(const jnode *n, bool fallback);

/* append the JSON-escaped form of s (without quotes) to a growable buffer */
typedef struct { char *data; size_t len, cap; } strbuf;
void sb_init(strbuf *sb);
void sb_free(strbuf *sb);
void sb_putc(strbuf *sb, char c);
void sb_puts(strbuf *sb, const char *s);
void sb_putn(strbuf *sb, const char *s, size_t n);
void sb_printf(strbuf *sb, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void sb_json_escape(strbuf *sb, const char *s);   /* escapes, adds no quotes */
void sb_clear(strbuf *sb);

#endif
