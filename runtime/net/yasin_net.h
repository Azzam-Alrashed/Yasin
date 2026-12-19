/* شبكة ياسين: TCP وHTTP والقوالب والتزامن، بلغة C وفق POSIX.
 * كل عمل قد يفشل لسبب متوقع يرجع -1 (أو NULL) ويملأ yn_error بسبب مكتوب،
 * فالخطأ قيمة تُفحص كما في التصميم ٦-٢، لا توقف للبرنامج. */
#ifndef YASIN_NET_H
#define YASIN_NET_H

#include <stddef.h>

typedef struct {
    char reason[256]; /* سبب الخطأ بلغة بسيطة، فارغ إن لم يقع */
} yn_error;

/* ---- الخطوة ٨: TCP ---- */

/* يفتح منفذًا ويستمع عليه. المنفذ ٠ يطلب من النظام منفذًا حرًّا. */
int yn_listen(const char *host, int port, yn_error *err);
/* المنفذ الذي يستمع عليه الواصف فعلًا. */
int yn_local_port(int fd, yn_error *err);
/* ينتظر زائرًا ويرجع واصف اتصاله. */
int yn_accept(int listen_fd, yn_error *err);
/* يتصل بخادم، للاختبارات والعملاء. */
int yn_connect(const char *host, int port, yn_error *err);
/* يرسل كل البايتات أو يفشل. */
int yn_send_all(int fd, const void *buf, size_t len, yn_error *err);
/* يقرأ حتى len بايت؛ يرجع العدد، و٠ عند انتهاء الاتصال. */
long yn_recv(int fd, void *buf, size_t len, yn_error *err);
void yn_close(int fd);
/* العدد بالأرقام العربية ٠–٩، للرسائل. */
const char *yn_digits(long n, char out[32]);

/* ---- الخطوة ٩: HTTP ---- */

#define YN_MAX_HEADERS 64
#define YN_MAX_PARAMS 16
#define YN_MAX_HEAD (64 * 1024)      /* أقصى طول للسطر الأول والرؤوس */
#define YN_MAX_BODY (8 * 1024 * 1024) /* أقصى طول للجسم */

typedef struct { const char *name, *value; } yn_pair;

typedef struct {
    const char *method;  /* GET، POST، … */
    const char *path;    /* بعد فك الترميز، بلا الاستعلام */
    const char *query;   /* ما بعد «?» كما هو، أو "" */
    const char *version; /* HTTP/1.1 */
    yn_pair headers[YN_MAX_HEADERS];
    int nheaders;
    yn_pair params[YN_MAX_PARAMS]; /* من مقاطع المسار مثل /مقال/:رقم */
    int nparams;
    const char *body;
    size_t body_len;
    char *mem_, *pmem_; /* يملكهما الطلب */
} yn_request;

typedef struct {
    int status;
    char content_type[96];
    char *body;
    size_t body_len;
} yn_response;

/* يحلل طلبًا كاملًا في الذاكرة. يرجع ٠، أو -1 مع السبب. */
int yn_parse_request(const char *buf, size_t len, yn_request *req, yn_error *err);
/* يقرأ طلبًا من اتصال ويحلله. */
int yn_read_request(int fd, yn_request *req, yn_error *err);
void yn_request_free(yn_request *req);
/* قيمة رأس بلا اعتبار لحالة الحروف، أو NULL. */
const char *yn_header(const yn_request *req, const char *name);
/* قيمة معامل في المسار، أو NULL. */
const char *yn_param(const yn_request *req, const char *name);
/* قيمة معامل في الاستعلام بعد فك الترميز، يملكها المستدعي (free)، أو NULL. */
char *yn_query(const yn_request *req, const char *name);
/* يفك ترميز %XX و+ في مكانه، ويرجع -1 إن كان الترميز فاسدًا. */
int yn_url_decode(char *s, int plus_is_space);

/* يضع الرد؛ ينسخ الجسم. */
void yn_respond(yn_response *res, int status, const char *content_type, const char *body, size_t len);
void yn_response_free(yn_response *res);
const char *yn_status_text(int status);
int yn_send_response(int fd, const yn_response *res, yn_error *err);

typedef void (*yn_handler)(const yn_request *req, yn_response *res, void *ctx);
typedef struct yn_router yn_router;

yn_router *yn_router_new(void);
void yn_router_free(yn_router *r);
/* يضيف طريقًا. المسار يقبل مقاطع «:اسم» ومقطعًا أخيرًا «*». */
int yn_route(yn_router *r, const char *method, const char *path, yn_handler h, void *ctx, yn_error *err);
/* يختار الطريق ويستدعيه؛ ٤٠٤ إن لم يوجد المسار، و٤٠٥ إن وُجد بطريقة أخرى. */
void yn_dispatch(const yn_router *r, yn_request *req, yn_response *res);
/* يخدم اتصالًا واحدًا: يقرأ طلبًا ويوجهه ويرد ويغلق. */
int yn_serve_connection(const yn_router *r, int fd, yn_error *err);

/* يخدم ملفات المجلد dir تحت البادئة prefix (مثل "/ملفات" أو "/")،
 * بنوع MIME حسب الامتداد. المجلد يُخدم منه index.html. يرفض «..» بـ٤٠٣،
 * والملف المفقود ٤٠٤. */
int yn_route_static(yn_router *r, const char *prefix, const char *dir, yn_error *err);
/* نوع MIME لاسم ملف حسب امتداده. */
const char *yn_mime_type(const char *path);

/* ---- الخطوة ١٠: القوالب ---- */

/* يملأ قالب HTML بالقيم. «{{اسم}}» تُدرج قيمته مهرَّبة (& < > " ')،
 * و«{{{اسم}}}» تُدرج كما هي. الاسم المجهول والوسم غير المغلق خطأ.
 * يرجع نصًّا يملكه المستدعي (free)، أو NULL مع السبب. */
char *yn_render(const char *tpl, const yn_pair *values, int n, yn_error *err);
/* نسخة مهرَّبة لـHTML، يملكها المستدعي. */
char *yn_html_escape(const char *s);

/* ---- الخطوة ١١: التزامن ---- */

/* خادم يخدم عدة زوار في وقت واحد بعدد ثابت من الخيوط. كل خيط يستقبل
 * زائرًا ويخدمه، فالزائر البطيء لا يوقف غيره. وللقراءة والكتابة مهلة. */
typedef struct yn_server yn_server;

#define YN_DEFAULT_WORKERS 8
#define YN_TIMEOUT_SECONDS 10

/* يبدأ الخدمة في الخلفية ويرجع فورًا. الموجِّه لا يتغير بعد البدء،
 * والمعالِج يُستدعى من خيوط مختلفة في وقت واحد. workers ≤ ٠ يعني الافتراضي. */
yn_server *yn_server_start(const char *host, int port, const yn_router *r, int workers, yn_error *err);
/* مثله على منفذ فُتح من قبل بـyn_listen؛ يملك الخادم الواصف بعدها. */
yn_server *yn_server_start_fd(int fd, const yn_router *r, int workers, yn_error *err);
int yn_server_port(const yn_server *s);
/* يوقف الاستقبال، وينتظر الزوار الحاليين، ويحرر الخادم. */
void yn_server_stop(yn_server *s);
/* يبدأ ولا يرجع إلا عند الخطأ: أبسط طريقة لتشغيل موقع. */
int yn_serve(const char *host, int port, const yn_router *r, int workers, yn_error *err);
int yn_serve_fd(int fd, const yn_router *r, int workers, yn_error *err);

#endif
