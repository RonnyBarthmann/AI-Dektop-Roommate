/* cmd.h - the line-based command language the LLM speaks (see docs/PROTOCOL.md) */
#ifndef CMD_H
#define CMD_H

#include "common.h"
#include "props.h"

typedef enum {
    C_SAY, C_THINK, C_EMOTE, C_POSE, C_ANIM, C_WALK, C_FACE, C_LOOK, C_WAIT, C_JUMP,
    C_WEAR, C_COLOR, C_PROP, C_PLACE, C_REMOVE, C_USE, C_DROP, C_GETUP, C_WAKE, C_MOVE
} cmd_type;

typedef struct cmd {
    cmd_type    type;
    char       *text;          /* SAY / THINK text */
    char        arg[3][40];    /* word arguments */
    float       num[2];        /* numeric arguments */
    int         flag;          /* WALK: run; ANIM: loops */
    prop       *pr;            /* C_PROP: ownership moves to the world on execution */
    struct cmd *next;
} cmd;

typedef void (*cmd_sink)(cmd *c, void *user);

typedef struct {
    cmd_sink sink;
    void    *user;
    prop    *cur;              /* prop being defined */
    float    cur_x, cur_scale;
    bool     cur_has_x;
    int      count;            /* commands emitted */
    int      unknown;          /* lines that were not understood */
} cmdparser;

void cmdparser_init(cmdparser *cp, cmd_sink sink, void *user);
/* feed one line of model output (no newline) */
void cmdparser_line(cmdparser *cp, const char *line);
/* end of response: closes an unfinished PROP block */
void cmdparser_flush(cmdparser *cp);
void cmd_free(cmd *c);

#endif
