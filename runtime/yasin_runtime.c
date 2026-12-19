/* بيئة تشغيل ياسين: يُضمّنها المترجم في أول كل برنامج يولّده. */
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

/* الباقي لا يكون سالبًا: ٠ ≤ الباقي < |المقسوم عليه|. */
static inline int64_t ys_remainder(int64_t a, int64_t b, int line) {
    if (b == 0) ys_stop(line, "قسمة على صفر");
    if (b == -1) return 0;
    int64_t r = a % b;
    return r < 0 ? (b < 0 ? r - b : r + b) : r;
}

typedef union ys_item ys_item;
typedef struct {
    ys_item *items;
    size_t len;
} ys_list;
union ys_item {
    int64_t number;
    ys_text text;
    ys_list list;
    ys_item *record;
};

/* قيمة قد تكون خطأً: إن كان failed ففي reason سببه، وإلا ففي value القيمة. */
typedef struct {
    bool failed;
    ys_text reason;
    ys_item value;
} ys_result;

/* القوائم والسجلات لا تُحرَّر بعد، حتى يأتي نظام الملكية. */
static ys_item *ys_items(size_t n) {
    ys_item *items = malloc(sizeof(ys_item) * (n ? n : 1));
    if (!items) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
    return items;
}

static ys_list ys_list_of(size_t n, const ys_item *given) {
    ys_item *items = ys_items(n);
    memcpy(items, given, sizeof(ys_item) * n);
    return (ys_list){items, n};
}

static ys_item *ys_record_of(size_t n, const ys_item *given) { return ys_list_of(n, given).items; }

static ys_item ys_first(ys_list list, int line) {
    if (!list.len) ys_stop(line, "القائمة خالية، فلا أول لها");
    return list.items[0];
}

static ys_list ys_rest(ys_list list, int line) {
    if (!list.len) ys_stop(line, "القائمة خالية، فلا باقي لها");
    return (ys_list){list.items + 1, list.len - 1};
}

static ys_list ys_append(ys_list list, ys_item item) {
    ys_item *items = ys_items(list.len + 1);
    memcpy(items, list.items, sizeof(ys_item) * list.len);
    items[list.len] = item;
    return (ys_list){items, list.len + 1};
}

/* النصوص الموصولة لا تُحرَّر بعد، حتى يأتي نظام الملكية. */
static ys_text ys_join(ys_text a, ys_text b) {
    char *bytes = malloc(a.len + b.len + 1);
    if (!bytes) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
    memcpy(bytes, a.bytes, a.len);
    memcpy(bytes + a.len, b.bytes, b.len);
    return (ys_text){bytes, a.len + b.len};
}

static ys_text ys_number_text(int64_t value) {
    char *bytes = malloc(41), *p = bytes + 41;
    if (!bytes) { fputs("خطأ تشغيل: نفدت الذاكرة\n", stderr); exit(1); }
    int64_t rest = value < 0 ? value : -value;
    do {
        *--p = (char)(0xA0 - rest % 10);
        *--p = (char)0xD9;
        rest /= 10;
    } while (rest);
    if (value < 0) *--p = '-';
    return (ys_text){p, (size_t)(bytes + 41 - p)};
}

/* عدد الحروف بلا الحركات. */
static int64_t ys_letter_count(ys_text t) {
    int64_t count = 0;
    for (size_t i = 0; i < t.len; i++) {
        unsigned char c = (unsigned char)t.bytes[i];
        if ((c & 0xC0) == 0x80) continue;
        if (c == 0xD9 && i + 1 < t.len) {
            unsigned char d = (unsigned char)t.bytes[i + 1];
            if ((d >= 0x8B && d <= 0x92) || d == 0xB0) continue; /* U+064B–0652 و U+0670 */
        }
        count++;
    }
    return count;
}

static inline bool ys_same_text(ys_text a, ys_text b) { return a.len == b.len && memcmp(a.bytes, b.bytes, a.len) == 0; }

/* الاستدعاء الذاتي بلا نهاية يملأ المكدس، فنوقفه برسالة بدل انهيار صامت. */
static void ys_overflow(int number) {
    (void)number;
    static const char message[] = "\nخطأ تشغيل: الاستدعاء أعمق مما تسعه الذاكرة، فلعل تعريفًا يستدعي نفسه بلا نهاية\n";
    fflush(stdout);
    if (write(2, message, sizeof message - 1)) {}
    _exit(1);
}

static void ys_guard_stack(void) {
    static char alternate[1 << 16];
    stack_t stack = {.ss_sp = alternate, .ss_size = sizeof alternate};
    struct sigaction action = {.sa_handler = ys_overflow, .sa_flags = SA_ONSTACK};
    sigemptyset(&action.sa_mask);
    sigaltstack(&stack, NULL);
    sigaction(SIGSEGV, &action, NULL);
    sigaction(SIGBUS, &action, NULL);
}

static __attribute__((noinline)) void ys_write_text(ys_text text) { fwrite(text.bytes, 1, text.len, stdout); }
static inline void ys_write_number(int64_t value) { ys_put_number(stdout, value); }
static __attribute__((noinline)) void ys_end_line(void) { fputc('\n', stdout); }

static int ys_finish(void) {
    if (fflush(stdout) == 0 && !ferror(stdout)) return 0;
    fputs("خطأ تشغيل: تعذّرت الكتابة\n", stderr);
    return 1;
}
