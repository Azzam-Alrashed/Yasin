#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define YN_MAX_FILE (64 * 1024 * 1024)

typedef struct {
    size_t prefix_len;
    char dir[]; /* بلا «/» في آخره */
} static_ctx;

const char *yn_mime_type(const char *path) {
    static const struct { const char *ext, *type; } types[] = {
        {"html", "text/html; charset=utf-8"}, {"htm", "text/html; charset=utf-8"},
        {"css", "text/css; charset=utf-8"}, {"js", "text/javascript; charset=utf-8"},
        {"mjs", "text/javascript; charset=utf-8"}, {"json", "application/json"},
        {"txt", "text/plain; charset=utf-8"}, {"md", "text/markdown; charset=utf-8"},
        {"xml", "application/xml"}, {"svg", "image/svg+xml"}, {"png", "image/png"},
        {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"},
        {"webp", "image/webp"}, {"ico", "image/x-icon"}, {"avif", "image/avif"},
        {"woff", "font/woff"}, {"woff2", "font/woff2"}, {"ttf", "font/ttf"}, {"otf", "font/otf"},
        {"pdf", "application/pdf"}, {"wasm", "application/wasm"}, {"zip", "application/zip"},
        {"mp3", "audio/mpeg"}, {"mp4", "video/mp4"}, {"webm", "video/webm"},
        {"يس", "text/plain; charset=utf-8"},
    };
    const char *slash = strrchr(path, '/'), *dot = strrchr(slash ? slash : path, '.');
    if (dot && dot[1])
        for (size_t i = 0; i < sizeof types / sizeof *types; i++)
            if (!strcasecmp(dot + 1, types[i].ext)) return types[i].type;
    return "application/octet-stream";
}

static void say(yn_response *res, int status, const char *msg) {
    yn_respond(res, status, NULL, msg, strlen(msg));
}

/* يرجع ٠ إن كان المسار آمنًا: لا «..» ولا «.» مقطعًا، ولا «\». */
static int unsafe(const char *rel) {
    for (const char *p = rel; *p;) {
        while (*p == '/') p++;
        const char *e = strchr(p, '/');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if ((n == 2 && !memcmp(p, "..", 2)) || memchr(p, '\\', n)) return 1;
        p += n;
    }
    return 0;
}

/* يقرأ ملفًّا عاديًّا كله. -1: غير موجود أو ليس ملفًّا، -2: مجلد، -3: كبير أو تعذّر. */
static int slurp(const char *path, char **out, size_t *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return errno == EACCES ? -3 : -1;
    struct stat st;
    if (fstat(fd, &st)) { close(fd); return -3; }
    if (S_ISDIR(st.st_mode)) { close(fd); return -2; }
    if (!S_ISREG(st.st_mode)) { close(fd); return -1; }
    if (st.st_size > YN_MAX_FILE) { close(fd); return -3; }
    size_t n = (size_t)st.st_size, got = 0;
    char *buf = malloc(n + 1);
    if (!buf) { close(fd); return -3; }
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += (size_t)r;
    }
    close(fd);
    *out = buf;
    *len = got;
    return 0;
}

static void serve_static(const yn_request *req, yn_response *res, void *vctx) {
    const static_ctx *c = vctx;
    const char *rel = req->path + c->prefix_len;
    if (strlen(req->path) < c->prefix_len) rel = "";
    if (unsafe(rel)) { say(res, 403, "المسار ممنوع\n"); return; }
    while (*rel == '/') rel++;
    size_t need = strlen(c->dir) + strlen(rel) + sizeof "/index.html" + 1;
    char *path = malloc(need), *body = NULL;
    if (!path) { say(res, 500, "نفدت الذاكرة\n"); return; }
    snprintf(path, need, "%s/%s", c->dir, rel);
    size_t len = 0;
    int rc = slurp(path, &body, &len);
    if (rc == -2) {
        size_t pl = strlen(path);
        snprintf(path + pl, need - pl, "%sindex.html", pl && path[pl - 1] == '/' ? "" : "/");
        rc = slurp(path, &body, &len);
        if (rc == -2) rc = -1;
    }
    if (rc == -1) say(res, 404, "الصفحة غير موجودة\n");
    else if (rc == -3) say(res, 403, "تعذّرت قراءة الملف\n");
    else {
        yn_respond(res, 200, yn_mime_type(path), body, len);
        free(body);
    }
    free(path);
}

int yn_route_static(yn_router *r, const char *prefix, const char *dir, yn_error *err) {
    struct stat st;
    if (stat(dir, &st) || !S_ISDIR(st.st_mode)) { yn_fail(err, "المجلد «%s» غير موجود", dir); return -1; }
    if (!prefix || prefix[0] != '/') { yn_fail(err, "البادئة «%s» يجب أن تبدأ بـ«/»", prefix ? prefix : ""); return -1; }
    size_t pl = strlen(prefix), dl = strlen(dir);
    while (pl > 1 && prefix[pl - 1] == '/') pl--;
    while (dl > 1 && dir[dl - 1] == '/') dl--;
    static_ctx *c = malloc(sizeof *c + dl + 1);
    char *pattern = malloc(pl + 3);
    if (!c || !pattern) { free(c); free(pattern); yn_fail(err, "نفدت الذاكرة"); return -1; }
    memcpy(c->dir, dir, dl);
    c->dir[dl] = 0;
    c->prefix_len = pl == 1 ? 0 : pl;
    snprintf(pattern, pl + 3, "%.*s%s", (int)(pl == 1 ? 0 : pl), prefix, "/*");
    int rc = yn_route_owned(r, "GET", pattern, serve_static, c, err);
    if (rc) free(c);
    free(pattern);
    return rc;
}
