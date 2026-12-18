/* http.c - minimal HTTP/1.1 client */
#include "http.h"
#include "common.h"
#include "json.h"
#include <ctype.h>
#include <errno.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define SOCK_INVALID INVALID_SOCKET
#define sock_close closesocket
static void net_init(void) { static int done; if (!done) { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); done = 1; } }
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
typedef int sock_t;
#define SOCK_INVALID (-1)
#define sock_close close
static void net_init(void) { signal(SIGPIPE, SIG_IGN); }
#endif

void http_result_free(http_result *res)
{
    free(res->body);
    res->body = NULL;
    res->len = 0;
}

bool http_parse_hostport(const char *s, int default_port, char *host, size_t host_cap, int *port)
{
    *port = default_port;
    while (*s == ' ') s++;
    if (strncmp(s, "http://", 7) == 0) s += 7;
    char tmp[256];
    str_copy(tmp, sizeof tmp, s);
    char *slash = strchr(tmp, '/');
    if (slash) *slash = 0;
    if (!tmp[0]) return false;
    if (tmp[0] == '[') {                      /* [v6]:port */
        char *end = strchr(tmp, ']');
        if (!end) return false;
        *end = 0;
        str_copy(host, host_cap, tmp + 1);
        if (end[1] == ':') *port = atoi(end + 2);
    } else {
        char *colon = strrchr(tmp, ':');
        if (colon && strchr(tmp, ':') == colon) { *colon = 0; *port = atoi(colon + 1); }
        str_copy(host, host_cap, tmp);
    }
    return host[0] != 0 && *port > 0 && *port < 65536;
}

/* ---- connection ---- */

static sock_t connect_to(const char *host, int port, int timeout_s, char *err, size_t errcap)
{
    struct addrinfo hints, *res = NULL, *ai;
    char portstr[16];
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    snprintf(portstr, sizeof portstr, "%d", port);
    int rc = getaddrinfo(host, portstr, &hints, &res);
    if (rc != 0) { snprintf(err, errcap, "cannot resolve '%s': %s", host, gai_strerror(rc)); return SOCK_INVALID; }
    sock_t s = SOCK_INVALID;
    for (ai = res; ai; ai = ai->ai_next) {
        s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == SOCK_INVALID) continue;
#ifdef _WIN32
        u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
#else
        fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
        int c = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
        bool ok = (c == 0);
        if (!ok) {
            fd_set wf;
            struct timeval tv = { timeout_s, 0 };
            FD_ZERO(&wf);
            FD_SET(s, &wf);
            if (select((int)s + 1, NULL, &wf, NULL, &tv) > 0) {
                int soerr = 0;
                socklen_t sl = sizeof soerr;
                getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&soerr, &sl);
                ok = (soerr == 0);
            }
        }
        if (ok) break;
        sock_close(s);
        s = SOCK_INVALID;
    }
    freeaddrinfo(res);
    if (s == SOCK_INVALID) {
        snprintf(err, errcap, "cannot connect to %s:%d", host, port);
        return SOCK_INVALID;
    }
#ifdef _WIN32
    u_long nb = 0; ioctlsocket(s, FIONBIO, &nb);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) & ~O_NONBLOCK);
#endif
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    return s;
}

static bool send_all(sock_t s, const char *data, size_t n)
{
    while (n > 0) {
        int w = (int)send(s, data, (int)n, 0);
        if (w <= 0) return false;
        data += w;
        n -= (size_t)w;
    }
    return true;
}

/* waits until readable; returns 1 readable, 0 timeout, -1 cancelled/error */
static int wait_readable(sock_t s, int timeout_s, volatile int *cancel)
{
    int waited_ms = 0;
    while (waited_ms < timeout_s * 1000) {
        if (cancel && *cancel) return -1;
        fd_set rf;
        struct timeval tv = { 0, 250000 };
        FD_ZERO(&rf);
        FD_SET(s, &rf);
        int r = select((int)s + 1, &rf, NULL, NULL, &tv);
        if (r > 0) return 1;
        if (r < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            return -1;
        }
        waited_ms += 250;
    }
    return 0;
}

/* ---- body decoding ---- */

typedef struct {
    http_line_cb cb;
    void        *user;
    strbuf       line;      /* partial line for streaming */
    strbuf       whole;     /* complete body when not streaming */
    bool         aborted;
} sink;

static void sink_feed(sink *sk, const char *d, size_t n)
{
    if (sk->aborted) return;
    if (!sk->cb) { sb_putn(&sk->whole, d, n); return; }
    for (size_t i = 0; i < n; i++) {
        if (d[i] == '\n') {
            if (sk->line.len && sk->line.data[sk->line.len - 1] == '\r') sk->line.len--;
            if (sk->line.len) {
                sk->line.data[sk->line.len] = 0;
                if (!sk->cb(sk->line.data, sk->user)) { sk->aborted = true; return; }
            }
            sb_clear(&sk->line);
        } else {
            sb_putc(&sk->line, d[i]);
        }
    }
}

static void sink_finish(sink *sk)
{
    if (sk->cb && !sk->aborted && sk->line.len) {
        sk->line.data[sk->line.len] = 0;
        sk->cb(sk->line.data, sk->user);
    }
}

typedef enum { CH_SIZE, CH_DATA, CH_CRLF, CH_DONE } chunk_state;

bool http_request(const char *host, int port, const char *method, const char *path,
                  const char *json_body, http_line_cb on_line, void *user,
                  volatile int *cancel, int read_timeout_s, http_result *res)
{
    memset(res, 0, sizeof *res);
    net_init();
    sock_t s = connect_to(host, port, 5, res->err, sizeof res->err);
    if (s == SOCK_INVALID) return false;

    strbuf req;
    sb_init(&req);
    size_t blen = json_body ? strlen(json_body) : 0;
    sb_printf(&req, "%s %s HTTP/1.1\r\nHost: %s:%d\r\nUser-Agent: ai-desktop-roommate/0.1\r\n"
                    "Accept: application/json\r\nConnection: close\r\n", method, path, host, port);
    if (json_body) sb_printf(&req, "Content-Type: application/json\r\nContent-Length: %zu\r\n", blen);
    sb_puts(&req, "\r\n");
    if (json_body) sb_putn(&req, json_body, blen);
    bool sent = send_all(s, req.data, req.len);
    sb_free(&req);
    if (!sent) { snprintf(res->err, sizeof res->err, "send failed"); sock_close(s); return false; }

    sink sk;
    memset(&sk, 0, sizeof sk);
    sk.cb = on_line;
    sk.user = user;
    sb_init(&sk.line);
    sb_init(&sk.whole);

    strbuf hdr;
    sb_init(&hdr);
    bool headers_done = false, chunked = false;
    long content_length = -1;
    long body_seen = 0;
    chunk_state cst = CH_SIZE;
    long chunk_left = 0;
    char sizebuf[32];
    int sizelen = 0;
    bool finished = false;
    char buf[4096];

    while (!finished && !sk.aborted) {
        int w = wait_readable(s, read_timeout_s, cancel);
        if (w == 0) { snprintf(res->err, sizeof res->err, "timeout waiting for server"); break; }
        if (w < 0) { if (cancel && *cancel) snprintf(res->err, sizeof res->err, "cancelled"); break; }
        int n = (int)recv(s, buf, sizeof buf, 0);
        if (n < 0) { snprintf(res->err, sizeof res->err, "recv failed"); break; }
        if (n == 0) break;                       /* connection closed */
        const char *p = buf;
        int left = n;

        if (!headers_done) {
            sb_putn(&hdr, p, (size_t)left);
            char *end = strstr(hdr.data, "\r\n\r\n");
            if (!end) { if (hdr.len > 65536) break; continue; }
            *end = 0;
            size_t body_off = (size_t)(end - hdr.data) + 4;
            /* status line */
            if (sscanf(hdr.data, "HTTP/%*d.%*d %d", &res->status) != 1) { snprintf(res->err, sizeof res->err, "bad response"); break; }
            /* headers (case-insensitive scan) */
            for (char *line = strchr(hdr.data, '\n'); line; line = strchr(line + 1, '\n')) {
                char *l = line + 1;
                if (str_istarts(l, "transfer-encoding:")) {
                    if (strstr(l, "chunked") || strstr(l, "Chunked")) {
                        char *e = strchr(l, '\r'); (void)e;
                        chunked = true;
                    }
                } else if (str_istarts(l, "content-length:")) {
                    content_length = atol(l + 15);
                }
            }
            headers_done = true;
            /* remaining bytes after headers are body bytes */
            size_t total = hdr.len;
            const char *rest = hdr.data + body_off;
            size_t restn = total > body_off ? total - body_off : 0;
            /* note: hdr.data[end] was zeroed, offsets still valid */
            memcpy(buf, rest, restn < sizeof buf ? restn : sizeof buf);
            left = (int)(restn < sizeof buf ? restn : sizeof buf);
            p = buf;
            if (restn > sizeof buf) {                /* extremely unlikely: handle rest in a second pass */
                /* feed the overflow directly below by treating it as a separate buffer */
                /* (hdr buffer content stays intact until freed) */
            }
            if (left == 0) { if (content_length == 0) finished = true; continue; }
        }

        /* decode body bytes */
        if (!chunked) {
            sink_feed(&sk, p, (size_t)left);
            body_seen += left;
            if (content_length >= 0 && body_seen >= content_length) finished = true;
        } else {
            for (int i = 0; i < left && !finished && !sk.aborted;) {
                switch (cst) {
                case CH_SIZE: {
                    char c = p[i++];
                    if (c == '\n') {
                        sizebuf[sizelen] = 0;
                        chunk_left = strtol(sizebuf, NULL, 16);
                        sizelen = 0;
                        if (chunk_left == 0) { cst = CH_DONE; finished = true; }
                        else cst = CH_DATA;
                    } else if (c != '\r' && sizelen < (int)sizeof sizebuf - 1) {
                        if (c == ';') sizelen = (int)sizeof sizebuf - 1;  /* ignore extensions */
                        else sizebuf[sizelen++] = c;
                    }
                    break;
                }
                case CH_DATA: {
                    long take = left - i < chunk_left ? left - i : chunk_left;
                    sink_feed(&sk, p + i, (size_t)take);
                    i += (int)take;
                    chunk_left -= take;
                    if (chunk_left == 0) cst = CH_CRLF;
                    break;
                }
                case CH_CRLF: {
                    char c = p[i++];
                    if (c == '\n') cst = CH_SIZE;
                    break;
                }
                case CH_DONE: finished = true; break;
                }
            }
        }
    }
    sb_free(&hdr);
    sink_finish(&sk);
    sock_close(s);
    sb_free(&sk.line);
    if (!on_line) {
        res->body = sk.whole.data ? sk.whole.data : xstrdup("");
        res->len = sk.whole.len;
    } else {
        sb_free(&sk.whole);
    }
    if (res->status == 0 && !res->err[0]) snprintf(res->err, sizeof res->err, "no response");
    return res->status >= 200 && res->status < 300;
}
