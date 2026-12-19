#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

struct yn_server {
    int fd, port, wake[2], n;
    const yn_router *router;
    pthread_t *threads;
};

static int set_blocking(int fd, int blocking) {
    int fl = fcntl(fd, F_GETFL);
    if (fl < 0) return -1;
    return fcntl(fd, F_SETFL, blocking ? fl & ~O_NONBLOCK : fl | O_NONBLOCK);
}

static void *worker(void *arg) {
    yn_server *s = arg;
    struct pollfd p[2] = {{s->fd, POLLIN, 0}, {s->wake[0], POLLIN, 0}};
    for (;;) {
        if (poll(p, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (p[1].revents) break; /* طُلب الإيقاف */
        /* المنفذ غير حاجب: إن سبقنا خيط آخر إلى الزائر رجعنا ننتظر. */
        int c = accept(s->fd, NULL, NULL);
        if (c < 0) continue;
        set_blocking(c, 1); /* macOS يورث عدم الحجب */
        struct timeval tv = {YN_TIMEOUT_SECONDS, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#ifdef SO_NOSIGPIPE
        int one = 1;
        setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
        yn_error err;
        yn_serve_connection(s->router, c, &err);
    }
    return NULL;
}

yn_server *yn_server_start(const char *host, int port, const yn_router *r, int workers, yn_error *err) {
    int fd = yn_listen(host, port, err);
    return fd < 0 ? NULL : yn_server_start_fd(fd, r, workers, err);
}

yn_server *yn_server_start_fd(int fd, const yn_router *r, int workers, yn_error *err) {
    if (workers <= 0) workers = YN_DEFAULT_WORKERS;
    yn_server *s = calloc(1, sizeof *s);
    if (!s) { yn_close(fd); yn_fail(err, "نفدت الذاكرة"); return NULL; }
    s->router = r;
    s->wake[0] = s->wake[1] = -1;
    s->fd = fd;
    if ((s->port = yn_local_port(s->fd, err)) < 0) goto fail;
    if (set_blocking(s->fd, 0) || pipe(s->wake)) { yn_fail(err, "تعذّر تجهيز الخادم"); goto fail; }
    s->threads = calloc((size_t)workers, sizeof *s->threads);
    if (!s->threads) { yn_fail(err, "نفدت الذاكرة"); goto fail; }
    for (; s->n < workers; s->n++)
        if (pthread_create(&s->threads[s->n], NULL, worker, s)) {
            yn_fail(err, "تعذّر إنشاء خيط");
            yn_server_stop(s);
            return NULL;
        }
    return s;
fail:
    yn_close(s->fd);
    yn_close(s->wake[0]);
    yn_close(s->wake[1]);
    free(s->threads);
    free(s);
    return NULL;
}

int yn_server_port(const yn_server *s) { return s->port; }

void yn_server_stop(yn_server *s) {
    if (!s) return;
    /* لا يُقرأ هذا البايت أبدًا، فيبقى الأنبوب جاهزًا لكل الخيوط. */
    ssize_t w = write(s->wake[1], "x", 1);
    (void)w;
    for (int i = 0; i < s->n; i++) pthread_join(s->threads[i], NULL);
    yn_close(s->fd);
    yn_close(s->wake[0]);
    yn_close(s->wake[1]);
    free(s->threads);
    free(s);
}

int yn_serve(const char *host, int port, const yn_router *r, int workers, yn_error *err) {
    int fd = yn_listen(host, port, err);
    return fd < 0 ? -1 : yn_serve_fd(fd, r, workers, err);
}

int yn_serve_fd(int fd, const yn_router *r, int workers, yn_error *err) {
    yn_server *s = yn_server_start_fd(fd, r, workers, err);
    if (!s) return -1;
    for (int i = 0; i < s->n; i++) pthread_join(s->threads[i], NULL);
    yn_fail(err, "توقف الخادم");
    return -1;
}
