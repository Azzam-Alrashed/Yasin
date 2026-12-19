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

#endif
