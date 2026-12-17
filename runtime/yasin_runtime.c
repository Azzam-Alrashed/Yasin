/* بيئة تشغيل ياسين: يُضمّنها المترجم في أول كل برنامج يولّده. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    const char *bytes;
    size_t len;
} ys_text;

static __attribute__((noinline)) void ys_put_number(FILE *out, int64_t value) {
    /* نبدأ من السالب لأن أصغر عدد لا مقابل موجبًا له. */
    char digits[20];
    int count = 0;
    int64_t rest = value < 0 ? value : -value;
    do {
        digits[count++] = (char)-(rest % 10);
        rest /= 10;
    } while (rest);
    if (value < 0) fputc('-', out);
    while (count) {
        fputc(0xD9, out); /* الأرقام ٠–٩ */
        fputc(0xA0 + digits[--count], out);
    }
}

static _Noreturn __attribute__((cold, noinline)) void ys_stop(int line, const char *message) {
    fflush(stdout);
    fputs("\nخطأ تشغيل في السطر ", stderr);
    ys_put_number(stderr, line);
    fprintf(stderr, ": %s\n", message);
    exit(1);
}

static inline int64_t ys_add(int64_t a, int64_t b, int line) {
    int64_t r;
    if (__builtin_add_overflow(a, b, &r)) ys_stop(line, "ناتج الجمع أكبر من سعة العدد");
    return r;
}

static inline int64_t ys_subtract(int64_t a, int64_t b, int line) {
    int64_t r;
    if (__builtin_sub_overflow(a, b, &r)) ys_stop(line, "ناتج الطرح خارج سعة العدد");
    return r;
}

static inline int64_t ys_multiply(int64_t a, int64_t b, int line) {
    int64_t r;
    if (__builtin_mul_overflow(a, b, &r)) ys_stop(line, "ناتج الضرب خارج سعة العدد");
    return r;
}

static __attribute__((noinline)) void ys_write_text(ys_text text) { fwrite(text.bytes, 1, text.len, stdout); }
static inline void ys_write_number(int64_t value) { ys_put_number(stdout, value); }
static __attribute__((noinline)) void ys_end_line(void) { fputc('\n', stdout); }

static int ys_finish(void) {
    if (fflush(stdout) == 0 && !ferror(stdout)) return 0;
    fputs("خطأ تشغيل: تعذّرت الكتابة\n", stderr);
    return 1;
}
