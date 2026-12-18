/* offline unit tests for json, colors, host parsing and the command language */
#include "../src/common.h"
#include "../src/json.h"
#include "../src/http.h"
#include "../src/cmd.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static cmd *got[64];
static int ngot;
static void sink(cmd *c, void *u) { (void)u; if (ngot < 64) got[ngot++] = c; else cmd_free(c); }
static void reset(void) { for (int i = 0; i < ngot; i++) cmd_free(got[i]); ngot = 0; }

int main(void)
{
    /* json */
    jnode *j = json_parse("{\"message\":{\"content\":\"a\\n\\u00e4\\\"b\"},\"done\":false,\"n\":[1,2.5]}");
    CHECK(j);
    CHECK(strcmp(json_str(json_path(j, "message", "content", NULL), ""), "a\n\xC3\xA4\"b") == 0);
    CHECK(!json_bool(json_get(j, "done"), true));
    json_free(j);
    CHECK(json_parse("{\"a\":") == NULL);
    strbuf sb; sb_init(&sb); sb_json_escape(&sb, "x\"\n\\"); CHECK(strcmp(sb.data, "x\\\"\\n\\\\") == 0); sb_free(&sb);

    /* colors */
    color c;
    CHECK(color_parse("#ff0000", &c) && c.r > 0.99f && c.g < 0.01f);
    CHECK(color_parse("Red", &c));
    CHECK(color_parse("00ff00", &c) && c.g > 0.99f);   /* missing '#' tolerated */
    CHECK(!color_parse("notacolor", &c));

    /* host:port */
    char host[64]; int port;
    CHECK(http_parse_hostport("192.168.1.5:8080", 11434, host, sizeof host, &port) && !strcmp(host, "192.168.1.5") && port == 8080);
    CHECK(http_parse_hostport("myhost", 11434, host, sizeof host, &port) && port == 11434);
    CHECK(http_parse_hostport("[::1]:99", 11434, host, sizeof host, &port) && !strcmp(host, "::1") && port == 99);
    CHECK(!http_parse_hostport("", 11434, host, sizeof host, &port));

    /* commands */
    cmdparser cp;
    cmdparser_init(&cp, sink, NULL);
    cmdparser_line(&cp, "- **SAY**: \"Hallo Welt\"");
    cmdparser_line(&cp, "walk 45% run");
    cmdparser_line(&cp, "anim Wave 2");
    cmdparser_line(&cp, "WEAR top hoodie red white");
    cmdparser_line(&cp, "blah blah");
    CHECK(ngot == 4 && cp.unknown == 1);
    CHECK(got[0]->type == C_SAY && !strcmp(got[0]->text, "Hallo Welt"));
    CHECK(got[1]->type == C_WALK && !strcmp(got[1]->arg[0], "45") && got[1]->flag == 1);
    CHECK(got[2]->type == C_ANIM && got[2]->flag == 2);
    CHECK(got[3]->type == C_WEAR && !strcmp(got[3]->text, "red|white"));
    reset();

    cmdparser_init(&cp, sink, NULL);
    cmdparser_line(&cp, "PROP lamp at=33 scale=1.5");
    cmdparser_line(&cp, "rect -5 0 10 80 fill=#444");
    cmdparser_line(&cp, "circle 0 90 20 fill=yellow stroke=black sw=2");
    cmdparser_line(&cp, "anchor top 0 110");
    cmdparser_line(&cp, "END");
    cmdparser_line(&cp, "SAY fertig");
    CHECK(ngot == 2 && got[0]->type == C_PROP && got[0]->pr && got[0]->pr->nops == 2);
    CHECK(got[0]->pr->anchor_set[ANCHOR_TOP] && got[0]->num[0] == 33.0f && got[0]->num[1] == 1.5f);
    reset();

    /* a prop block that is not closed by END ends at the next real command */
    cmdparser_init(&cp, sink, NULL);
    cmdparser_line(&cp, "PROP ball");
    cmdparser_line(&cp, "circle 0 10 10 fill=red");
    cmdparser_line(&cp, "WALK left");
    CHECK(ngot == 2 && got[0]->type == C_PROP && got[1]->type == C_WALK);
    reset();

    if (!fails) printf("all parser tests passed\n");
    return fails ? 1 : 0;
}
