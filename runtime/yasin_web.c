/* صفحات ياسين: يُضمّنها المترجم بعد بيئة التشغيل وشبكة runtime/net،
 * في البرامج التي تفتح خادمًا أو تعرّف صفحة فقط. */
#include <pthread.h>

static yn_router *ys_router;
static _Thread_local yn_response *ys_response; /* رد الزائر الذي يخدمه هذا الخيط */

typedef void (*ys_page_body)(void);
typedef struct { ys_page_body body; } ys_page_entry;

static void ys_on_page(const yn_request *request, yn_response *response, void *entry) {
    (void)request;
    ys_response = response;
    yn_respond(response, 200, "text/html; charset=utf-8", "", 0);
    ((ys_page_entry *)entry)->body();
    ys_response = NULL;
}

/* «إذا طُلبت الصفحةُ «/» فـ…»: يسجَّل قبل أوامر البرنامج. */
static void ys_page(const char *path, ys_page_entry *entry) {
    yn_error error;
    if (!ys_router && !(ys_router = yn_router_new())) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
    if (yn_route(ys_router, "GET", path, ys_on_page, entry, &error)) {
        fprintf(stderr, "خطأ تشغيل: %s\n", error.reason);
        exit(1);
    }
}

/* «أرسلْ س بالحالةِ ن»: يُلحق النص بالرد، والحالة لآخر «أرسلْ» ذكرها. */
static void ys_send(ys_text text, int64_t status) {
    yn_response *r = ys_response;
    char *body = realloc(r->body, r->body_len + text.len + 1);
    if (!body) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
    memcpy(body + r->body_len, text.bytes, text.len);
    r->body = body;
    r->body_len += text.len;
    body[r->body_len] = 0;
    if (status) r->status = (int)status;
}

/* «ليكنِ الخادمُ مفتوحًا على المنفذِ ن»: خادم أو خطأ (التصميم ٦-٢). */
static ys_result ys_open_server(int64_t port) {
    ys_result r = {0};
    yn_error error = {""};
    /* يُفحص المدى هنا لأن العدد في ياسين أوسع من int. */
    char digits[32];
    int fd = port < 0 || port > 65535
        ? (snprintf(error.reason, sizeof error.reason, "المنفذ %s خارج المدى ٠–٦٥٥٣٥", yn_digits((long)port, digits)), -1)
        : yn_listen(NULL, (int)port, &error);
    if (fd < 0) {
        size_t n = strlen(error.reason);
        char *bytes = malloc(n + 1);
        if (!bytes) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
        memcpy(bytes, error.reason, n + 1);
        r.failed = true;
        r.reason = (ys_text){bytes, n};
    } else r.value.number = fd;
    return r;
}

/* «استقبلِ الزوارَ على الخادمِ»: لا يرجع، وفشله خطأ تشغيل. */
static void ys_serve(int64_t fd, int line) {
    yn_error error = {""};
    if (!ys_router && !(ys_router = yn_router_new())) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
    ys_end_sentence();
    fflush(stdout);
    fputs("يستقبل الخادم الزوار على المنفذ ", stderr);
    ys_put_number(stderr, yn_local_port((int)fd, &error));
    fputc('\n', stderr);
    yn_serve_fd((int)fd, ys_router, 0, &error);
    ys_stop(line, error.reason);
}
