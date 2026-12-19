#include "internal.h"

#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

void yn_fail(yn_error *err, const char *fmt, ...) {
    if (!err) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err->reason, sizeof err->reason, fmt, ap);
    va_end(ap);
}

/* العدد بالأرقام العربية، كما تكتبه ياسين. */
const char *yn_digits(long n, char out[32]) {
    char tmp[24];
    int len = snprintf(tmp, sizeof tmp, "%ld", n), o = 0;
    for (int i = 0; i < len; i++) {
        if (tmp[i] == '-') { out[o++] = '-'; continue; }
        out[o++] = (char)0xD9;
        out[o++] = (char)(0xA0 + tmp[i] - '0');
    }
    out[o] = 0;
    return out;
}

static const char *why(int e) {
    switch (e) {
    case EADDRINUSE: return "المنفذ مستعمل";
    case EACCES: return "لا إذن بهذا المنفذ";
    case ECONNREFUSED: return "رفض الخادم الاتصال";
    case ECONNRESET: case EPIPE: return "انقطع الاتصال";
    case ETIMEDOUT: case EAGAIN: return "انتهت المهلة";
    default: return strerror(e);
    }
}

static int resolve(const char *host, int port, int passive, struct addrinfo **out, yn_error *err) {
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = {0};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = passive ? AI_PASSIVE : 0;
    int rc = getaddrinfo(host, ps, &hints, out);
    if (rc) { yn_fail(err, "العنوان «%s» غير معروف: %s", host ? host : "", gai_strerror(rc)); return -1; }
    return 0;
}

int yn_listen(const char *host, int port, yn_error *err) {
    /* كتابة إلى اتصال مقطوع ترجع خطأ ولا توقف البرنامج. */
    signal(SIGPIPE, SIG_IGN);
    char d[32];
    if (port < 0 || port > 65535) { yn_fail(err, "المنفذ %s خارج المدى ٠–٦٥٥٣٥", yn_digits(port, d)); return -1; }
    struct addrinfo *ai, *p;
    if (resolve(host, port, 1, &ai, err)) return -1;
    int fd = -1, e = 0;
    for (p = ai; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) { e = errno; continue; }
        int one = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        if (bind(fd, p->ai_addr, p->ai_addrlen) == 0 && listen(fd, 128) == 0) break;
        e = errno;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(ai);
    if (fd < 0) yn_fail(err, "تعذّر فتح المنفذ %s: %s", yn_digits(port, d), why(e));
    return fd;
}

int yn_local_port(int fd, yn_error *err) {
    struct sockaddr_storage ss;
    socklen_t len = sizeof ss;
    if (getsockname(fd, (struct sockaddr *)&ss, &len)) { yn_fail(err, "تعذّر معرفة المنفذ: %s", why(errno)); return -1; }
    if (ss.ss_family == AF_INET) return ntohs(((struct sockaddr_in *)&ss)->sin_port);
    if (ss.ss_family == AF_INET6) return ntohs(((struct sockaddr_in6 *)&ss)->sin6_port);
    yn_fail(err, "نوع عنوان غير معروف");
    return -1;
}

int yn_accept(int listen_fd, yn_error *err) {
    for (;;) {
        int fd = accept(listen_fd, NULL, NULL);
        if (fd >= 0) {
#ifdef SO_NOSIGPIPE
            int one = 1;
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
            return fd;
        }
        if (errno == EINTR || errno == ECONNABORTED) continue;
        yn_fail(err, "تعذّر استقبال زائر: %s", why(errno));
        return -1;
    }
}

int yn_connect(const char *host, int port, yn_error *err) {
    signal(SIGPIPE, SIG_IGN);
    struct addrinfo *ai, *p;
    if (resolve(host, port, 0, &ai, err)) return -1;
    int fd = -1, e = 0;
    for (p = ai; p; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) { e = errno; continue; }
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
        e = errno;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(ai);
    char d[32];
    if (fd < 0) yn_fail(err, "تعذّر الاتصال بـ%s:%s: %s", host, yn_digits(port, d), why(e));
    return fd;
}

int yn_send_all(int fd, const void *buf, size_t len, yn_error *err) {
    const char *p = buf;
    while (len) {
        ssize_t n = send(fd, p, len, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            yn_fail(err, "تعذّر الإرسال: %s", why(errno));
            return -1;
        }
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

long yn_recv(int fd, void *buf, size_t len, yn_error *err) {
    for (;;) {
        ssize_t n = recv(fd, buf, len, 0);
        if (n >= 0) return (long)n;
        if (errno == EINTR) continue;
        yn_fail(err, "تعذّر الاستقبال: %s", why(errno));
        return -1;
    }
}

void yn_close(int fd) {
    if (fd >= 0) close(fd);
}
