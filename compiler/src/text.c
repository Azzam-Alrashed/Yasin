/* قراءة UTF-8 وعرض الرسائل. */
#include "yasin.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

Source source;
jmp_buf *yasin_trap;
FILE *yasin_errors;

#define ERRORS (yasin_errors ? yasin_errors : stderr)

void yasin_give_up(void) {
    if (yasin_trap) longjmp(*yasin_trap, 1);
    exit(1);
}

void *allocate(size_t size) {
    /* عمر المترجم قصير، فتُترك الذاكرة لنظام التشغيل عند انتهائه. */
    void *p = calloc(1, size ? size : 1);
    if (!p) fatal("نفدت الذاكرة");
    return p;
}

int decode_utf8(const char *text, size_t len, uint32_t *cp) {
    const unsigned char *s = (const unsigned char *)text;
    if (len == 0) return 0;
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    int n;
    uint32_t c, least;
    if ((s[0] & 0xE0) == 0xC0) { n = 2; c = s[0] & 0x1F; least = 0x80; }
    else if ((s[0] & 0xF0) == 0xE0) { n = 3; c = s[0] & 0x0F; least = 0x800; }
    else if ((s[0] & 0xF8) == 0xF0) { n = 4; c = s[0] & 0x07; least = 0x10000; }
    else return 0;
    if (len < (size_t)n) return 0;
    for (int i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0;
        c = c << 6 | (s[i] & 0x3F);
    }
    if (c < least || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) return 0;
    *cp = c;
    return n;
}

int encode_utf8(uint32_t cp, char out[4]) {
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | cp >> 12);
        out[1] = (char)(0x80 | (cp >> 6 & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | cp >> 18);
    out[1] = (char)(0x80 | (cp >> 12 & 0x3F));
    out[2] = (char)(0x80 | (cp >> 6 & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

static void report(Span at, const char *label, const char *fmt, va_list args) {
    const Source *file = at.file ? at.file : &source;
    size_t start = at.start;
    while (start > 0 && file->text[start - 1] != '\n') start--;
    if (start == 0 && file->len >= 3 && at.start >= 3 && memcmp(file->text, "\xEF\xBB\xBF", 3) == 0) start = 3;
    size_t end = at.start;
    while (end < file->len && file->text[end] != '\n') end++;
    int column = 1;
    for (size_t i = start; i < at.start;) {
        uint32_t cp;
        int n = decode_utf8(file->text + i, file->len - i, &cp);
        i += n ? (size_t)n : 1;
        column++;
    }
    FILE *err = ERRORS;
    fflush(stdout);
    fprintf(err, "%s:%d:%d: %s: ", file->path, at.line, column, label);
    vfprintf(err, fmt, args);
    fputs("\n    ", err);
    /* لا تُعرض محارف الاتجاه ولا محارف التحكم كما هي، فقد تخدع القارئ. */
    for (size_t i = start; i < end;) {
        uint32_t cp;
        int n = decode_utf8(file->text + i, file->len - i, &cp);
        if (n == 0) { fputc('?', err); i++; continue; }
        if (cp < 0x20 || cp == 0x7F) fputc(' ', err);
        else if ((cp >= 0x80 && cp < 0xA0) || (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069))
            fprintf(err, "<U+%04X>", (unsigned)cp);
        else fwrite(file->text + i, 1, (size_t)n, err);
        i += (size_t)n;
    }
    fputc('\n', err);
}

void fail(Span at, ErrorKind kind, const char *fmt, ...) {
    static const char *const labels[] = {"خطأ (قبيح)", "خطأ (ملبس)", "خطأ (محال)"};
    va_list args;
    va_start(args, fmt);
    report(at, labels[kind], fmt, args);
    va_end(args);
    yasin_give_up();
}

void warn(Span at, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    report(at, "تنبيه", fmt, args);
    va_end(args);
}

void fatal(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    fputs("ياسين: ", ERRORS);
    vfprintf(ERRORS, fmt, args);
    fputc('\n', ERRORS);
    va_end(args);
    yasin_give_up();
}
