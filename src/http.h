/* http.h - minimal HTTP/1.1 client (plain HTTP only) with streaming line callback */
#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>
#include <stdbool.h>

typedef struct {
    int    status;        /* HTTP status, 0 if no response */
    char  *body;          /* malloc'd body (only when no line callback is used) */
    size_t len;
    char   err[200];      /* non-empty on transport error */
} http_result;

/* called once per complete line of the response body (without the newline).
 * return false to abort the transfer. */
typedef bool (*http_line_cb)(const char *line, void *user);

/* Performs one request. If on_line != NULL the body is streamed line by line,
 * otherwise it is collected into res->body. `cancel` (optional) is polled; when it becomes
 * non-zero the request is aborted. Returns true if a response with status 2xx was received. */
bool http_request(const char *host, int port, const char *method, const char *path,
                  const char *json_body, http_line_cb on_line, void *user,
                  volatile int *cancel, int read_timeout_s, http_result *res);

void http_result_free(http_result *res);

/* splits "host:port" or "[v6]:port" or "host" (default port applied) */
bool http_parse_hostport(const char *s, int default_port, char *host, size_t host_cap, int *port);

#endif
