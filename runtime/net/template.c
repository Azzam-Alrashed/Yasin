#include "internal.h"

#include <stdlib.h>
#include <string.h>

typedef struct { char *s; size_t len, cap; int oom; } buf;

static void put(buf *b, const char *s, size_t n) {
    if (b->oom) return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->len + n + 1) cap *= 2;
        char *ns = realloc(b->s, cap);
        if (!ns) { b->oom = 1; return; }
        b->s = ns;
        b->cap = cap;
    }
    memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = 0;
}

static void put_escaped(buf *b, const char *s) {
    for (; *s; s++) {
        switch (*s) {
        case '&': put(b, "&amp;", 5); break;
        case '<': put(b, "&lt;", 4); break;
        case '>': put(b, "&gt;", 4); break;
        case '"': put(b, "&quot;", 6); break;
        case '\'': put(b, "&#39;", 5); break;
        default: put(b, s, 1);
        }
    }
}

char *yn_html_escape(const char *s) {
    buf b = {0};
    put(&b, "", 0);
    put_escaped(&b, s);
    if (b.oom) { free(b.s); return NULL; }
    return b.s;
}

static int line_of(const char *tpl, const char *at) {
    int line = 1;
    for (; tpl < at; tpl++) line += *tpl == '\n';
    return line;
}

char *yn_render(const char *tpl, const yn_pair *values, int n, yn_error *err) {
    buf b = {0};
    put(&b, "", 0);
    const char *p = tpl;
    for (;;) {
        const char *open = strstr(p, "{{");
        if (!open) { put(&b, p, strlen(p)); break; }
        put(&b, p, (size_t)(open - p));
        int raw = open[2] == '{';
        const char *name = open + 2 + raw, *close = strstr(name, raw ? "}}}" : "}}");
        if (!close) {
            yn_fail(err, "القالب: وسم غير مغلق في السطر %d", line_of(tpl, open));
            goto fail;
        }
        const char *ns = name, *ne = close;
        while (ns < ne && *ns == ' ') ns++;
        while (ne > ns && ne[-1] == ' ') ne--;
        size_t nl = (size_t)(ne - ns);
        const char *val = NULL;
        for (int i = 0; i < n; i++)
            if (strlen(values[i].name) == nl && !memcmp(values[i].name, ns, nl)) { val = values[i].value; break; }
        if (!val) {
            yn_fail(err, "القالب: لا قيمة لـ«%.*s» في السطر %d", (int)nl, ns, line_of(tpl, open));
            goto fail;
        }
        if (raw) put(&b, val, strlen(val));
        else put_escaped(&b, val);
        p = close + 2 + raw;
    }
    if (!b.oom) return b.s;
    yn_fail(err, "نفدت الذاكرة");
fail:
    free(b.s);
    return NULL;
}
