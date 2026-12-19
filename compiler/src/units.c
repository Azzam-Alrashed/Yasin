/* الملفات المستعملة: «يستعملُ هذا الملفُّ «قوائم.يس».» (التصميم ٤-٨). */
#include "yasin.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_UNITS = 256, MAX_USES = 64 };

typedef struct {
    char *real;     /* المسار الحقيقي، ليُقرأ الملف مرة واحدة */
    Token *tokens;
    int uses[MAX_USES];
    int use_count;
    bool loading;   /* لم يُفرغ منه بعد: من استعمله الآن فالاستعمال دائري */
} Unit;

static Unit units[MAX_UNITS];
static int unit_count;
static int order[MAX_UNITS]; /* المستعمَل قبل من يستعمله */
static int ordered;

bool units_loaded;
int main_unit;

bool unit_sees(int from, int to) {
    if (from == to) return true;
    if (!units_loaded) return false;
    for (int i = 0; i < units[from].use_count; i++)
        if (units[from].uses[i] == to) return true;
    return false;
}

void load_text(void) {
    units_loaded = false;
    main_unit = 0;
    source.unit = 0;
}

static bool ends_with(const char *path, const char *suffix) {
    size_t n = strlen(path), k = strlen(suffix);
    return n > k && strcmp(path + n - k, suffix) == 0;
}

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t capacity = 4096, got;
    char *text = malloc(capacity);
    *len = 0;
    while (text && (got = fread(text + *len, 1, capacity - *len, f)) > 0) {
        *len += got;
        if (*len == capacity) text = realloc(text, capacity *= 2);
    }
    if (!text) fatal("نفدت الذاكرة");
    if (ferror(f)) fatal("تعذّرت قراءة «%s»: %s", path, strerror(errno));
    fclose(f);
    return text;
}

static bool use_at(const Token *t) { return word_is(t, 0, "يَسْتَعْمِل"); }

/* «يستعملُ هذا الملفُّ «قوائم.يس».» */
static bool use_sentence_at(const Token *t) {
    if (!use_at(t)) return false;
    if (!word_is(t + 1, 0, "هَذَا") || !word_is(t + 2, 0, "المَلَفّ") || t[3].kind != T_STRING || t[4].kind != T_PERIOD)
        fail(t->span, QABIH, "جملة الاستعمال: يستعملُ هذا الملفُّ «اسم الملف.يس».");
    check_ending(t + 2, RAF, DEFINITE, false);
    return true;
}

/* المسار من مجلد الملف الذي يستعمله، لا من مجلد التشغيل. */
static char *beside(const char *user, const char *name, size_t len) {
    const char *slash = strrchr(user, '/');
    size_t dir = name[0] == '/' || !slash ? 0 : (size_t)(slash - user) + 1;
    char *path = allocate(dir + len + 1);
    memcpy(path, user, dir);
    memcpy(path + dir, name, len);
    return path;
}

/* from: اسم الملف في جملة الاستعمال، وبه تُسمّى الرسائل كما كتبه المستعمل. */
static int load(const char *path, const Token *from) {
    char *shown = from ? allocate(from->string_len + 1) : NULL;
    if (from) memcpy(shown, from->string, from->string_len);
    if (!ends_with(path, ".يس")) {
        if (from) fail(from->span, QABIH, "«%s» لا ينتهي بالامتداد .يس، والمستعمَل ملف ياسين", shown);
        fatal("الملف «%s» لا ينتهي بالامتداد .يس", path);
    }
    char real[PATH_MAX];
    if (!realpath(path, real)) {
        if (from) fail(from->span, MUHAL, "الملف «%s» غير موجود", shown);
        fatal("تعذّر فتح «%s»: %s", path, strerror(errno));
    }
    for (int i = 0; i < unit_count; i++) {
        if (strcmp(units[i].real, real)) continue;
        if (units[i].loading)
            fail(from->span, MUHAL, "استعمال دائري: «%s» يستعمل هذا الملف، فلا يستعمله هذا الملف. "
                 "انقل التعريفات التي يحتاجها كلاهما إلى ملف ثالث يستعملانه", shown);
        return i;
    }
    if (unit_count == MAX_UNITS) fail(from->span, MUHAL, "الملفات المستعملة أكثر مما يُدعم");
    size_t len;
    char *text = read_file(path, &len);
    if (!text) {
        if (from) fail(from->span, MUHAL, "تعذّر فتح الملف «%s»", shown);
        fatal("تعذّر فتح «%s»: %s", path, strerror(errno));
    }
    int index = unit_count++;
    Unit *u = &units[index];
    u->real = allocate(strlen(real) + 1);
    strcpy(u->real, real);
    u->loading = true;
    source = (Source){path, text, len, index};
    u->tokens = lex();
    /* جمل الاستعمال في أول الملف، ثم لا تأتي بعد غيرها. */
    const Token *t = u->tokens;
    for (; use_sentence_at(t); t += 5) {
        const Token *name = t + 3;
        int used = load(beside(path, name->string, name->string_len), name);
        for (int i = 0; i < u->use_count; i++)
            if (u->uses[i] == used) fail(name->span, QABIH, "%.*s ذُكر مرتين، فاحذف إحداهما", WORD(name));
        if (u->use_count == MAX_USES) fail(name->span, MUHAL, "الملفات المستعملة هنا أكثر مما يُدعم");
        u->uses[u->use_count++] = used;
    }
    for (bool start = true; t->kind != T_END; start = t->kind == T_PERIOD, t++)
        if (start && use_at(t))
            fail(t->span, QABIH, "جملة الاستعمال في أول الملف، قبل كل جملة أخرى، فانقلها إليه");
    if (t > u->tokens && t[-1].kind != T_PERIOD) fail(t->span, QABIH, "لم تُختم الجملة الأخيرة بنقطة");
    u->loading = false;
    order[ordered++] = index;
    return index;
}

Token *load_program(const char *path) {
    unit_count = ordered = 0;
    units_loaded = true;
    main_unit = load(path, NULL);
    size_t total = 1;
    for (int i = 0; i < unit_count; i++)
        for (const Token *t = units[i].tokens; t->kind != T_END; t++) total++;
    Token *all = allocate(sizeof(Token) * total), *out = all;
    for (int i = 0; i < ordered; i++) {
        const Token *t = units[order[i]].tokens;
        for (; t->kind != T_END; t++) *out++ = *t;
        if (order[i] == main_unit) *out = *t; /* نهاية الملف المشغَّل نهاية الكل */
    }
    return all;
}
