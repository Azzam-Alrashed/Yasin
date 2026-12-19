/* اختبارات شبكة ياسين. تُشغَّل بـ make test. */
#include "yasin_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; fprintf(stderr, "✗ %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_tcp(void) {
    yn_error err = {""};
    int ls = yn_listen("127.0.0.1", 0, &err);
    CHECK(ls >= 0);
    int port = yn_local_port(ls, &err);
    CHECK(port > 0);
    int c = yn_connect("127.0.0.1", port, &err);
    CHECK(c >= 0);
    int s = yn_accept(ls, &err);
    CHECK(s >= 0);
    CHECK(yn_send_all(c, "سلام", strlen("سلام"), &err) == 0);
    char buf[32] = {0};
    long n = yn_recv(s, buf, sizeof buf - 1, &err);
    CHECK(n == (long)strlen("سلام") && strcmp(buf, "سلام") == 0);
    yn_close(c);
    CHECK(yn_recv(s, buf, sizeof buf, &err) == 0); /* انتهى الاتصال */
    yn_close(s);

    /* المنفذ المستعمل خطأ قيمة، لا توقف. */
    yn_error e2 = {""};
    CHECK(yn_listen("127.0.0.1", port, &e2) < 0 && strstr(e2.reason, "مستعمل"));
    yn_close(ls);
    yn_error e3 = {""};
    CHECK(yn_listen(NULL, 70000, &e3) < 0 && strstr(e3.reason, "خارج المدى"));
    yn_error e4 = {""};
    CHECK(yn_connect("127.0.0.1", port, &e4) < 0 && e4.reason[0]);
}

/* يرسل طلبًا خامًا إلى منفذ ويرجع الرد كله. */
static char *roundtrip(int port, const char *raw) {
    yn_error err;
    int c = yn_connect("127.0.0.1", port, &err);
    if (c < 0) return NULL;
    yn_send_all(c, raw, strlen(raw), &err);
    size_t cap = 1 << 16, len = 0;
    char *buf = malloc(cap);
    long n;
    while ((n = yn_recv(c, buf + len, cap - len - 1, &err)) > 0) len += (size_t)n;
    buf[len] = 0;
    yn_close(c);
    return buf;
}

static void hello(const yn_request *req, yn_response *res, void *ctx) {
    (void)req; (void)ctx;
    yn_respond(res, 200, "text/html; charset=utf-8", "<h1>أهلًا</h1>", strlen("<h1>أهلًا</h1>"));
}

static void article(const yn_request *req, yn_response *res, void *ctx) {
    (void)ctx;
    char buf[256], *q = yn_query(req, "لون");
    int n = snprintf(buf, sizeof buf, "مقال %s بلون %s", yn_param(req, "رقم"), q ? q : "-");
    free(q);
    yn_respond(res, 200, NULL, buf, (size_t)n);
}

static void echo(const yn_request *req, yn_response *res, void *ctx) {
    (void)ctx;
    yn_respond(res, 201, NULL, req->body, req->body_len);
}

static void test_http_parse(void) {
    yn_request req;
    yn_error err = {""};
    const char *raw = "POST /%D9%85%D9%82%D8%A7%D9%84?a=1&b=%D8%B3+%D8%B5 HTTP/1.1\r\n"
                      "Host: x\r\ncontent-length: 5\r\nX-Y:  z  \r\n\r\nhello";
    CHECK(yn_parse_request(raw, strlen(raw), &req, &err) == 0);
    CHECK(!strcmp(req.method, "POST") && !strcmp(req.path, "/مقال"));
    CHECK(!strcmp(yn_header(&req, "Content-Length"), "5") && !strcmp(yn_header(&req, "x-y"), "z"));
    CHECK(req.body_len == 5 && !memcmp(req.body, "hello", 5));
    char *b = yn_query(&req, "b");
    CHECK(b && !strcmp(b, "س ص"));
    free(b);
    CHECK(yn_query(&req, "c") == NULL);
    yn_request_free(&req);

    const char *bad[] = {"GET\r\n\r\n", "GET foo HTTP/1.1\r\n\r\n", "GET / FTP/1\r\n\r\n",
                         "GET /%zz HTTP/1.1\r\n\r\n", "GET / HTTP/1.1\r\nNoColon\r\n\r\n",
                         "POST / HTTP/1.1\r\nContent-Length: 9\r\n\r\nabc", "GET / HTTP/1.1\r\n"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        yn_error e = {""};
        CHECK(yn_parse_request(bad[i], strlen(bad[i]), &req, &e) < 0 && e.reason[0]);
    }
}

static void test_http_server(void) {
    yn_error err = {""};
    yn_router *r = yn_router_new();
    CHECK(yn_route(r, "GET", "/", hello, NULL, &err) == 0);
    CHECK(yn_route(r, "GET", "/مقال/:رقم", article, NULL, &err) == 0);
    CHECK(yn_route(r, "POST", "/صدى", echo, NULL, &err) == 0);
    CHECK(yn_route(r, "GET", "/", hello, NULL, &err) < 0 && strstr(err.reason, "من قبل"));
    CHECK(yn_route(r, "GET", "بلا-شرطة", hello, NULL, &err) < 0);

    int ls = yn_listen("127.0.0.1", 0, &err), port = yn_local_port(ls, &err);
    struct { const char *req, *want; } cases[] = {
        {"GET / HTTP/1.1\r\nHost: x\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: 19\r\nConnection: close\r\n\r\n<h1>أهلًا</h1>"},
        {"GET /%D9%85%D9%82%D8%A7%D9%84/7?%D9%84%D9%88%D9%86=red HTTP/1.1\r\n\r\n", "\r\n\r\nمقال 7 بلون red"},
        {"POST /صدى HTTP/1.1\r\nContent-Length: 3\r\n\r\nabc", "HTTP/1.1 201 Created"},
        {"POST /صدى HTTP/1.1\r\nContent-Length: 3\r\n\r\nabc", "\r\n\r\nabc"},
        {"GET /لا-شيء HTTP/1.1\r\n\r\n", "HTTP/1.1 404 Not Found"},
        {"DELETE / HTTP/1.1\r\n\r\n", "HTTP/1.1 405 Method Not Allowed"},
        {"HEAD / HTTP/1.1\r\n\r\n", "Content-Length: 19\r\nConnection: close\r\n\r\n"},
        {"nonsense\r\n\r\n", "HTTP/1.1 400 Bad Request"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        /* الخادم والعميل في خيط واحد: نرسل أولًا، فالنواة تحفظ الطلب حتى يُقبل. */
        int c = yn_connect("127.0.0.1", port, &err);
        yn_send_all(c, cases[i].req, strlen(cases[i].req), &err);
        int s = yn_accept(ls, &err);
        yn_serve_connection(r, s, &err);
        char buf[4096];
        size_t len = 0;
        long n;
        while ((n = yn_recv(c, buf + len, sizeof buf - len - 1, &err)) > 0) len += (size_t)n;
        buf[len] = 0;
        yn_close(c);
        if (!strstr(buf, cases[i].want)) { failures++; fprintf(stderr, "✗ http %zu:\n%s\n", i, buf); }
        if (i == 6 && strstr(buf, "<h1>")) { failures++; fprintf(stderr, "✗ HEAD أرسل جسمًا\n"); }
    }
    yn_close(ls);
    yn_router_free(r);
}

static void test_template(void) {
    yn_error err = {""};
    yn_pair v[] = {{"العنوان", "مرحبا <بك> & \"أهلًا\""}, {"الجسم", "<p>نص</p>"}, {"عدد", "3"}};
    char *out = yn_render("<h1>{{العنوان}}</h1>{{{الجسم}}}<i>{{ عدد }}</i>{{عدد}}", v, 3, &err);
    CHECK(out && !strcmp(out, "<h1>مرحبا &lt;بك&gt; &amp; &quot;أهلًا&quot;</h1><p>نص</p><i>3</i>3"));
    free(out);
    out = yn_render("بلا وسوم", NULL, 0, &err);
    CHECK(out && !strcmp(out, "بلا وسوم"));
    free(out);
    out = yn_render("", NULL, 0, &err);
    CHECK(out && !strcmp(out, ""));
    free(out);
    yn_error e1 = {""}, e2 = {""};
    CHECK(!yn_render("سطر\n{{مجهول}}", v, 3, &e1) && strstr(e1.reason, "«مجهول»") && strstr(e1.reason, "السطر 2"));
    CHECK(!yn_render("{{العنوان", v, 3, &e2) && strstr(e2.reason, "غير مغلق"));
    char *e = yn_html_escape("a'b");
    CHECK(!strcmp(e, "a&#39;b"));
    free(e);
}

/* معالج لا يرد حتى يجتمع عنده ٤ زوار في وقت واحد، أو تمضي ثانيتان. */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int in_flight, max_in_flight;

static void gather(const yn_request *req, yn_response *res, void *ctx) {
    (void)req; (void)ctx;
    pthread_mutex_lock(&mu);
    if (++in_flight > max_in_flight) max_in_flight = in_flight;
    pthread_cond_broadcast(&cv);
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 2;
    while (max_in_flight < 4 && pthread_cond_timedwait(&cv, &mu, &until) == 0) {}
    in_flight--;
    pthread_mutex_unlock(&mu);
    yn_respond(res, 200, NULL, "تم", strlen("تم"));
}

static int server_port;
static void *client(void *arg) {
    char *out = roundtrip(server_port, "GET /اجتمع HTTP/1.1\r\n\r\n");
    *(int *)arg = out && strstr(out, "200 OK") && strstr(out, "\r\n\r\nتم");
    free(out);
    return NULL;
}

static void test_concurrency(void) {
    yn_error err = {""};
    yn_router *r = yn_router_new();
    yn_route(r, "GET", "/", hello, NULL, &err);
    yn_route(r, "GET", "/اجتمع", gather, NULL, &err);
    yn_server *s = yn_server_start("127.0.0.1", 0, r, 4, &err);
    CHECK(s != NULL);
    if (!s) return;
    server_port = yn_server_port(s);

    /* زائر ساكن لا يرسل شيئًا لا يمنع غيره. */
    int idle = yn_connect("127.0.0.1", server_port, &err);
    char *out = roundtrip(server_port, "GET / HTTP/1.1\r\n\r\n");
    CHECK(out && strstr(out, "<h1>أهلًا</h1>"));
    free(out);
    yn_close(idle);

    /* أربعة زوار يُخدمون معًا. */
    pthread_t t[4];
    int ok[4] = {0};
    for (int i = 0; i < 4; i++) pthread_create(&t[i], NULL, client, &ok[i]);
    for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
    for (int i = 0; i < 4; i++) CHECK(ok[i]);
    CHECK(max_in_flight == 4);

    /* حمل أكبر من عدد الخيوط: ٣٢ زائرًا متتابعين في ٨ خيوط عميل. */
    for (int round = 0; round < 4; round++) {
        pthread_t u[8];
        int ok8[8];
        for (int i = 0; i < 8; i++) pthread_create(&u[i], NULL, client, &ok8[i]);
        for (int i = 0; i < 8; i++) { pthread_join(u[i], NULL); CHECK(ok8[i]); }
    }

    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    yn_server_stop(s);
    clock_gettime(CLOCK_MONOTONIC, &b);
    CHECK(b.tv_sec - a.tv_sec < 2); /* الإيقاف سريع */
    yn_error e2 = {""};
    CHECK(yn_connect("127.0.0.1", server_port, &e2) < 0); /* أُغلق المنفذ */
    yn_router_free(r);
}

/* يخدم طلبًا خامًا واحدًا بموجِّه في الخيط نفسه، ويرجع الرد. */
static char *ask(yn_router *r, const char *raw) {
    yn_error err;
    int ls = yn_listen("127.0.0.1", 0, &err), port = yn_local_port(ls, &err);
    int c = yn_connect("127.0.0.1", port, &err);
    yn_send_all(c, raw, strlen(raw), &err);
    yn_serve_connection(r, yn_accept(ls, &err), &err);
    size_t cap = 1 << 16, len = 0;
    char *buf = malloc(cap);
    long n;
    while ((n = yn_recv(c, buf + len, cap - len - 1, &err)) > 0) len += (size_t)n;
    buf[len] = 0;
    yn_close(c);
    yn_close(ls);
    return buf;
}

static void put_file(const char *dir, const char *name, const char *text) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    fputs(text, f);
    fclose(f);
}

static void expect(yn_router *r, const char *raw, const char *want) {
    char *out = ask(r, raw);
    if (!strstr(out, want)) { failures++; fprintf(stderr, "✗ %s\n  منتظر: %s\n  وصل:\n%s\n", raw, want, out); }
    free(out);
}

static void test_static(void) {
    char root[] = "/tmp/yasin-net-XXXXXX", dir[600], sub[700];
    CHECK(mkdtemp(root) != NULL);
    snprintf(dir, sizeof dir, "%s/موقع", root);
    snprintf(sub, sizeof sub, "%s/صور", dir);
    mkdir(dir, 0755);
    mkdir(sub, 0755);
    put_file(dir, "index.html", "<p>الرئيسية</p>");
    put_file(dir, "نمط.css", "body{}");
    put_file(dir, "صور/شعار.PNG", "PNGDATA");
    put_file(dir, "بلا-امتداد", "x");
    put_file(root, "سر.txt", "سر");

    yn_error err = {""};
    yn_router *r = yn_router_new();
    CHECK(yn_route_static(r, "/ملفات/", dir, &err) == 0);
    CHECK(yn_route_static(r, "/أ", "/لا/يوجد", &err) < 0 && strstr(err.reason, "غير موجود"));

    expect(r, "GET /ملفات/ HTTP/1.1\r\n\r\n", "text/html; charset=utf-8\r\nContent-Length: 23\r\nConnection: close\r\n\r\n<p>الرئيسية</p>");
    expect(r, "GET /ملفات HTTP/1.1\r\n\r\n", "<p>الرئيسية</p>");
    expect(r, "GET /ملفات/%D9%86%D9%85%D8%B7.css HTTP/1.1\r\n\r\n", "Content-Type: text/css; charset=utf-8");
    expect(r, "GET /ملفات/صور/شعار.PNG HTTP/1.1\r\n\r\n", "Content-Type: image/png\r\nContent-Length: 7\r\n");
    expect(r, "GET /ملفات/بلا-امتداد HTTP/1.1\r\n\r\n", "application/octet-stream");
    expect(r, "GET /ملفات/صور HTTP/1.1\r\n\r\n", "404 Not Found"); /* مجلد بلا index.html */
    expect(r, "GET /ملفات/مفقود.html HTTP/1.1\r\n\r\n", "404 Not Found");
    expect(r, "GET /ملفات/../سر.txt HTTP/1.1\r\n\r\n", "403 Forbidden");
    expect(r, "GET /ملفات/%2e%2e/سر.txt HTTP/1.1\r\n\r\n", "403 Forbidden");
    expect(r, "GET /ملفات/صور/%2E%2E/%2E%2E/سر.txt HTTP/1.1\r\n\r\n", "403 Forbidden");
    expect(r, "GET /ملفات/..%5c..%5cسر.txt HTTP/1.1\r\n\r\n", "403 Forbidden");
    expect(r, "GET /ملفاتX/نمط.css HTTP/1.1\r\n\r\n", "404 Not Found");
    expect(r, "POST /ملفات/نمط.css HTTP/1.1\r\n\r\n", "405 Method Not Allowed");
    expect(r, "HEAD /ملفات/نمط.css HTTP/1.1\r\n\r\n", "Content-Length: 6\r\n");
    yn_router_free(r);

    /* البادئة «/» تخدم الموقع كله. */
    yn_router *top = yn_router_new();
    CHECK(yn_route_static(top, "/", dir, &err) == 0);
    expect(top, "GET / HTTP/1.1\r\n\r\n", "<p>الرئيسية</p>");
    expect(top, "GET /صور/شعار.PNG HTTP/1.1\r\n\r\n", "PNGDATA");
    expect(top, "GET /../سر.txt HTTP/1.1\r\n\r\n", "403 Forbidden");
    yn_router_free(top);

    CHECK(!strcmp(yn_mime_type("a/b.JS"), "text/javascript; charset=utf-8"));
    CHECK(!strcmp(yn_mime_type("مجلد.فيه/نقطة"), "application/octet-stream"));

    char cmd[700];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
    CHECK(system(cmd) == 0);
}

int main(void) {
    test_static();
    test_concurrency();
    test_template();
    test_tcp();
    test_http_parse();
    test_http_server();
    if (failures) { fprintf(stderr, "شبكة: %d اختبار فشل\n", failures); return 1; }
    puts("شبكة: نجحت كل الاختبارات");
    return 0;
}
