#include "internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>

/* ---------- التحليل ---------- */

static const char *find_head_end(const char *buf, size_t len, size_t *body_at) {
    for (size_t i = 0; i + 1 < len; i++) {
        if (buf[i] != '\n') continue;
        if (buf[i + 1] == '\n') { *body_at = i + 2; return buf + i; }
        if (buf[i + 1] == '\r' && i + 2 < len && buf[i + 2] == '\n') { *body_at = i + 3; return buf + i; }
    }
    return NULL;
}

static char *trim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = tolower(c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

int yn_url_decode(char *s, int plus_is_space) {
    char *w = s;
    for (char *r = s; *r; r++) {
        if (*r == '%') {
            int a = hexval((unsigned char)r[1]), b = a < 0 ? -1 : hexval((unsigned char)r[2]);
            if (a < 0 || b < 0) return -1;
            *w++ = (char)(a * 16 + b);
            r += 2;
        } else if (*r == '+' && plus_is_space) *w++ = ' ';
        else *w++ = *r;
    }
    *w = 0;
    return 0;
}

/* يرجع ٠ إن اكتمل، و١ إن احتاج بايتات أخرى (ويضع العدد الكلي في need)، و-1 إن فسد. */
static int parse(const char *buf, size_t len, yn_request *req, yn_error *err, size_t *need) {
    size_t body_at;
    memset(req, 0, sizeof *req);
    const char *he = find_head_end(buf, len, &body_at);
    if (!he) {
        if (len > YN_MAX_HEAD) { yn_fail(err, "رؤوس الطلب أطول من الحد"); return -1; }
        *need = len + 1;
        return 1;
    }
    if (body_at > YN_MAX_HEAD) { yn_fail(err, "رؤوس الطلب أطول من الحد"); return -1; }
    char *m = malloc(len + 1);
    if (!m) { yn_fail(err, "نفدت الذاكرة"); return -1; }
    memcpy(m, buf, len);
    m[len] = 0;
    m[he - buf] = 0; /* نهاية الرؤوس */
    req->mem_ = m;

    char *line = m, *next = strchr(line, '\n');
    if (next) *next++ = 0;
    char *sp1 = strchr(line, ' '), *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
    if (!sp1 || !sp2) { yn_fail(err, "سطر الطلب فاسد"); goto bad; }
    *sp1 = *sp2 = 0;
    req->method = line;
    char *target = sp1 + 1;
    req->version = trim(sp2 + 1);
    if (strncmp(req->version, "HTTP/1.", 7)) { yn_fail(err, "إصدار HTTP غير مدعوم"); goto bad; }
    if (target[0] != '/') { yn_fail(err, "المسار يجب أن يبدأ بـ«/»"); goto bad; }
    char *q = strchr(target, '?');
    req->query = "";
    if (q) { *q = 0; req->query = q + 1; }
    if (yn_url_decode(target, 0) || strlen(target) == 0) { yn_fail(err, "ترميز المسار فاسد"); goto bad; }
    req->path = target;

    for (line = next; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *colon = strchr(line, ':');
        if (!colon) { yn_fail(err, "رأس فاسد"); goto bad; }
        if (req->nheaders == YN_MAX_HEADERS) { yn_fail(err, "الرؤوس أكثر من الحد"); goto bad; }
        *colon = 0;
        req->headers[req->nheaders].name = trim(line);
        req->headers[req->nheaders].value = trim(colon + 1);
        req->nheaders++;
    }

    const char *te = yn_header(req, "Transfer-Encoding");
    if (te && strcasecmp(te, "identity")) { yn_fail(err, "الترميز المجزأ غير مدعوم"); goto bad; }
    size_t blen = 0;
    const char *cl = yn_header(req, "Content-Length");
    if (cl) {
        char *end;
        unsigned long long v = strtoull(cl, &end, 10);
        if (end == cl || *end || cl[0] == '-') { yn_fail(err, "طول الجسم فاسد"); goto bad; }
        if (v > YN_MAX_BODY) { yn_fail(err, "جسم الطلب أطول من الحد"); goto bad; }
        blen = (size_t)v;
    }
    if (len - body_at < blen) { *need = body_at + blen; yn_request_free(req); return 1; }
    req->body = m + body_at;
    req->body_len = blen;
    m[body_at + blen] = 0;
    return 0;
bad:
    yn_request_free(req);
    return -1;
}

int yn_parse_request(const char *buf, size_t len, yn_request *req, yn_error *err) {
    size_t need;
    int rc = parse(buf, len, req, err, &need);
    if (rc == 1) { yn_fail(err, "الطلب ناقص"); return -1; }
    return rc;
}

int yn_read_request(int fd, yn_request *req, yn_error *err) {
    size_t cap = 4096, len = 0, need = 0;
    char *buf = malloc(cap);
    if (!buf) { yn_fail(err, "نفدت الذاكرة"); return -1; }
    for (;;) {
        if (len >= need) {
            int rc = parse(buf, len, req, err, &need);
            if (rc <= 0) { free(buf); return rc; }
        }
        if (len == cap) {
            cap = need > cap * 2 ? need : cap * 2;
            char *nb = realloc(buf, cap);
            if (!nb) { free(buf); yn_fail(err, "نفدت الذاكرة"); return -1; }
            buf = nb;
        }
        long n = yn_recv(fd, buf + len, cap - len, err);
        if (n < 0) { free(buf); return -1; }
        if (n == 0) { free(buf); yn_fail(err, len ? "انقطع الاتصال قبل اكتمال الطلب" : "أغلق الزائر الاتصال بلا طلب"); return -1; }
        len += (size_t)n;
    }
}

void yn_request_free(yn_request *req) {
    free(req->mem_);
    free(req->pmem_);
    req->mem_ = req->pmem_ = NULL;
}

const char *yn_header(const yn_request *req, const char *name) {
    for (int i = 0; i < req->nheaders; i++)
        if (!strcasecmp(req->headers[i].name, name)) return req->headers[i].value;
    return NULL;
}

const char *yn_param(const yn_request *req, const char *name) {
    for (int i = 0; i < req->nparams; i++)
        if (!strcmp(req->params[i].name, name)) return req->params[i].value;
    return NULL;
}

char *yn_query(const yn_request *req, const char *name) {
    size_t nl = strlen(name);
    for (const char *p = req->query; p && *p;) {
        const char *amp = strchr(p, '&'), *end = amp ? amp : p + strlen(p);
        const char *eq = memchr(p, '=', (size_t)(end - p));
        char *key = strndup(p, (size_t)((eq ? eq : end) - p));
        if (key && yn_url_decode(key, 1) == 0 && strlen(key) == nl && !memcmp(key, name, nl)) {
            free(key);
            char *v = eq ? strndup(eq + 1, (size_t)(end - eq - 1)) : strdup("");
            if (v && yn_url_decode(v, 1)) { free(v); return NULL; }
            return v;
        }
        free(key);
        p = amp ? amp + 1 : end;
    }
    return NULL;
}

/* ---------- الرد ---------- */

void yn_respond(yn_response *res, int status, const char *ctype, const char *body, size_t len) {
    free(res->body);
    res->status = status;
    snprintf(res->content_type, sizeof res->content_type, "%s", ctype ? ctype : "text/plain; charset=utf-8");
    res->body = malloc(len + 1);
    res->body_len = res->body ? len : 0;
    if (res->body) { if (len) memcpy(res->body, body, len); res->body[len] = 0; }
}

void yn_response_free(yn_response *res) {
    free(res->body);
    res->body = NULL;
    res->body_len = 0;
}

const char *yn_status_text(int s) {
    switch (s) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 500: return "Internal Server Error";
    case 501: return "Not Implemented";
    case 503: return "Service Unavailable";
    default: return "Unknown";
    }
}

int yn_send_response(int fd, const yn_response *res, yn_error *err) {
    char head[512];
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                     res->status, yn_status_text(res->status), res->content_type, res->body_len);
    if (yn_send_all(fd, head, (size_t)n, err)) return -1;
    return yn_send_all(fd, res->body, res->body_len, err);
}

/* ---------- التوجيه ---------- */

typedef struct {
    char *method, *path;
    yn_handler h;
    void *ctx;
    int owns_ctx; /* يُحرَّر السياق مع الموجِّه */
} route;

struct yn_router {
    route *routes;
    int n, cap;
};

yn_router *yn_router_new(void) { return calloc(1, sizeof(yn_router)); }

void yn_router_free(yn_router *r) {
    if (!r) return;
    for (int i = 0; i < r->n; i++) {
        free(r->routes[i].method);
        free(r->routes[i].path);
        if (r->routes[i].owns_ctx) free(r->routes[i].ctx);
    }
    free(r->routes);
    free(r);
}

int yn_route(yn_router *r, const char *method, const char *path, yn_handler h, void *ctx, yn_error *err) {
    if (!path || path[0] != '/') { yn_fail(err, "المسار «%s» يجب أن يبدأ بـ«/»", path ? path : ""); return -1; }
    for (int i = 0; i < r->n; i++)
        if (!strcmp(r->routes[i].method, method) && !strcmp(r->routes[i].path, path)) {
            yn_fail(err, "الطريق %s %s معرَّف من قبل", method, path);
            return -1;
        }
    if (r->n == r->cap) {
        int cap = r->cap ? r->cap * 2 : 8;
        route *nr = realloc(r->routes, (size_t)cap * sizeof *nr);
        if (!nr) { yn_fail(err, "نفدت الذاكرة"); return -1; }
        r->routes = nr;
        r->cap = cap;
    }
    r->routes[r->n++] = (route){strdup(method), strdup(path), h, ctx, 0};
    return 0;
}

int yn_route_owned(yn_router *r, const char *method, const char *path, yn_handler h, void *ctx, yn_error *err) {
    if (yn_route(r, method, path, h, ctx, err)) return -1;
    r->routes[r->n - 1].owns_ctx = 1;
    return 0;
}

/* يقسم المسار في مكانه إلى مقاطع غير فارغة. */
static int split(char *s, char **segs, int max) {
    int n = 0;
    char *save;
    for (char *t = strtok_r(s, "/", &save); t; t = strtok_r(NULL, "/", &save)) {
        if (n == max) return -1;
        segs[n++] = t;
    }
    return n;
}

/* يطابق المسار بالنمط، ويملأ المعاملات في نسخة يملكها الطلب. */
static int match(const char *pattern, yn_request *req) {
    enum { MAX = 64 };
    char *ps[MAX], *qs[MAX];
    free(req->pmem_);
    req->nparams = 0;
    size_t pl = strlen(pattern), ql = strlen(req->path);
    char *mem = req->pmem_ = malloc(pl + ql + 2);
    if (!mem) return 0;
    int np = split(memcpy(mem, pattern, pl + 1), ps, MAX);
    int nq = split(memcpy(mem + pl + 1, req->path, ql + 1), qs, MAX);
    if (np < 0 || nq < 0) return 0;
    int star = np > 0 && !strcmp(ps[np - 1], "*");
    if (star ? nq < np - 1 : nq != np) return 0;
    for (int i = 0; i < np - star; i++) {
        if (ps[i][0] == ':') {
            if (req->nparams == YN_MAX_PARAMS) return 0;
            req->params[req->nparams++] = (yn_pair){ps[i] + 1, qs[i]};
        } else if (strcmp(ps[i], qs[i])) {
            req->nparams = 0;
            return 0;
        }
    }
    return 1;
}

void yn_dispatch(const yn_router *r, yn_request *req, yn_response *res) {
    int path_seen = 0;
    for (int i = 0; i < r->n; i++) {
        if (!match(r->routes[i].path, req)) continue;
        int same = !strcmp(r->routes[i].method, req->method) ||
                   (!strcmp(req->method, "HEAD") && !strcmp(r->routes[i].method, "GET"));
        if (!same) { path_seen = 1; continue; }
        res->status = 200;
        r->routes[i].h(req, res, r->routes[i].ctx);
        if (!res->content_type[0]) strcpy(res->content_type, "text/plain; charset=utf-8");
        return;
    }
    req->nparams = 0;
    if (path_seen) yn_respond(res, 405, NULL, "الطريقة غير مسموحة\n", strlen("الطريقة غير مسموحة\n"));
    else yn_respond(res, 404, NULL, "الصفحة غير موجودة\n", strlen("الصفحة غير موجودة\n"));
}

int yn_serve_connection(const yn_router *r, int fd, yn_error *err) {
    yn_request req;
    yn_response res = {0};
    int rc = 0;
    if (yn_read_request(fd, &req, err)) {
        char msg[300];
        int n = snprintf(msg, sizeof msg, "طلب فاسد: %s\n", err->reason);
        yn_respond(&res, strstr(err->reason, "أطول") ? 413 : 400, NULL, msg, (size_t)n);
        yn_error ignore;
        yn_send_response(fd, &res, &ignore);
        rc = -1;
    } else {
        yn_dispatch(r, &req, &res);
        /* رد HEAD رؤوس GET نفسها بلا جسم. */
        if (!strcmp(req.method, "HEAD")) {
            char h[512];
            int n = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                             res.status, yn_status_text(res.status), res.content_type, res.body_len);
            rc = yn_send_all(fd, h, (size_t)n, err);
        } else rc = yn_send_response(fd, &res, err);
        yn_request_free(&req);
    }
    yn_response_free(&res);
    shutdown(fd, SHUT_WR);
    yn_close(fd);
    return rc;
}
