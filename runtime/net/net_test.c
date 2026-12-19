/* اختبارات شبكة ياسين. تُشغَّل بـ make test. */
#include "yasin_net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int main(void) {
    test_tcp();
    if (failures) { fprintf(stderr, "شبكة: %d اختبار فشل\n", failures); return 1; }
    puts("شبكة: نجحت كل الاختبارات");
    return 0;
}
