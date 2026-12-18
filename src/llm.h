/* llm.h - Ollama client running in its own thread */
#ifndef LLM_H
#define LLM_H

#include "common.h"
#include "json.h"
#include "world.h"

typedef struct {
    char  host[128];
    int   port;
    char  model[160];
    char  lang[8];
    float temperature;
    int   num_ctx;
    int   num_predict;
    int   timeout_s;          /* read timeout waiting for tokens */
    int   screen_w;
    int   figure_h;
    int   dump;               /* print prompts and replies to stderr */
} llm_config;

typedef enum { LLM_IDLE, LLM_BUSY, LLM_ERROR } llm_state;

typedef struct llm llm;

llm       *llm_create(const llm_config *cfg, world *w);
void       llm_destroy(llm *l);
/* queue an event line for the model. urgent events (user text) skip the debounce delay.
 * state_desc: fresh snapshot of the world (copied) - the thread never touches the world directly. */
void       llm_post(llm *l, const char *event, bool urgent, const char *state_desc);
llm_state  llm_get_state(llm *l);
const char *llm_last_error(llm *l);          /* valid while state == LLM_ERROR */
int        llm_requests_done(llm *l);
/* list models on the server (prints to stdout). returns number of models or -1 on error */
int        llm_list_models(const char *host, int port, char *first_name, size_t first_cap);
void       llm_build_system_prompt(strbuf *sb, const char *lang, int screen_w, int figure_h_px);

#endif
