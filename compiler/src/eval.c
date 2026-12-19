/* تشغيل شجرة الإسناد مباشرة بلا مترجم C، لما لا مترجم C فيه كالآيباد.
 * يكتب ما يكتبه البرنامج المولَّد من codegen.c حرفًا بحرف. */
#include "yasin.h"

#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>

#define ERRORS (yasin_errors ? yasin_errors : stderr)
#include <string.h>

#include "../../runtime/net/yasin_net.h"

typedef struct Value {
    int64_t number;
    const char *text;
    size_t len;
    struct Value *items; /* عناصر القائمة أو حقول السجل */
    size_t count;
    bool failed; /* خطأ، وسببه في text */
} Value;

static Value *new_values(size_t n) {
    Value *items = malloc(sizeof(Value) * (n ? n : 1));
    if (!items) fatal("نفدت الذاكرة");
    return items;
}

static Value *values; /* قيمة كل اسم، برقمه */
static int capacity;
static int depth;
static uintptr_t stack_base; /* موضع المكدس عند بدء التشغيل */

/* يُوقَف الاستدعاء العميق بعدد مرّاته أو بما أخذه من المكدس، أيهما أسبق:
 * حجم الإطار يختلف بين المترجمات، فالعدد وحده قد يملأ المكدس على لينكس. */
enum { MAX_DEPTH = 10000, MAX_STACK = 4 << 20 };

static Value *slot(const Symbol *s) {
    if (s->id >= capacity) {
        int old = capacity;
        while (capacity <= s->id) capacity = capacity ? capacity * 2 : 64;
        values = realloc(values, sizeof *values * (size_t)capacity);
        if (!values) fatal("نفدت الذاكرة");
        memset(values + old, 0, sizeof *values * (size_t)(capacity - old));
    }
    return &values[s->id];
}

static void put_number(FILE *out, int64_t value) {
    char digits[20];
    int count = 0;
    int64_t rest = value < 0 ? value : -value;
    do {
        digits[count++] = (char)-(rest % 10);
        rest /= 10;
    } while (rest);
    if (value < 0) fputc('-', out);
    while (count) {
        fputc(0xD9, out);
        fputc(0xA0 + digits[--count], out);
    }
}

static FILE *output;

static _Noreturn void stop(int line, const char *message) {
    fflush(output);
    fputs("\nخطأ تشغيل في السطر ", ERRORS);
    put_number(ERRORS, line);
    fprintf(ERRORS, ": %s\n", message);
    yasin_give_up();
}

static int64_t arithmetic(ExprKind kind, int64_t a, int64_t b, int line) {
    int64_t r;
    switch (kind) {
    case E_ADD: if (__builtin_add_overflow(a, b, &r)) stop(line, "ناتج الجمع أكبر من سعة العدد"); return r;
    case E_SUBTRACT: if (__builtin_sub_overflow(a, b, &r)) stop(line, "ناتج الطرح خارج سعة العدد"); return r;
    case E_MULTIPLY: if (__builtin_mul_overflow(a, b, &r)) stop(line, "ناتج الضرب خارج سعة العدد"); return r;
    default: /* E_REMAINDER: الباقي لا يكون سالبًا */
        if (b == 0) stop(line, "قسمة على صفر");
        if (b == -1) return 0;
        r = a % b;
        return r < 0 ? (b < 0 ? r - b : r + b) : r;
    }
}

static Value eval(const Expr *e);
static Value open_server(int64_t port);

/* ---- الملفات: كما في بيئة التشغيل حرفًا بحرف ---- */

static Value file_message(const char *format, Value path) {
    size_t n = strlen(format) + path.len + 1;
    char *bytes = malloc(n);
    if (!bytes) fatal("نفدت الذاكرة");
    snprintf(bytes, n, format, (int)path.len, path.text);
    return (Value){.text = bytes, .len = strlen(bytes)};
}

static char *path_of(Value path) {
    if (memchr(path.text, 0, path.len)) return NULL;
    char *name = malloc(path.len + 1);
    if (!name) fatal("نفدت الذاكرة");
    memcpy(name, path.text, path.len);
    name[path.len] = 0;
    return name;
}

static Value read_file(Value path) {
    const char *problem = NULL;
    char *name = path_of(path), *bytes = NULL;
    size_t len = 0, capacity = 4096, got;
    struct stat info;
    FILE *f = name ? fopen(name, "rb") : NULL;
    if (!f) problem = name && errno == EACCES ? "لا إذن بقراءة الملف «%.*s»" : name && errno != ENOENT ? "تعذّر فتح الملف «%.*s»" : "الملف «%.*s» غير موجود";
    else if (fstat(fileno(f), &info) == 0 && S_ISDIR(info.st_mode)) problem = "«%.*s» مجلد لا ملف";
    else {
        bytes = malloc(capacity);
        while (bytes && (got = fread(bytes + len, 1, capacity - len, f)) > 0)
            if ((len += got) == capacity) bytes = realloc(bytes, capacity *= 2);
        if (!bytes) fatal("نفدت الذاكرة");
        if (ferror(f)) problem = "تعذّرت قراءة الملف «%.*s»";
        else
            for (size_t i = 0; i < len && !problem;) {
                uint32_t cp;
                int n = decode_utf8(bytes + i, len - i, &cp);
                if (!n) problem = "الملف «%.*s» ليس نصًّا بترميز UTF-8";
                i += (size_t)(n ? n : 1);
            }
    }
    if (f) fclose(f);
    free(name);
    if (problem) {
        Value v = file_message(problem, path);
        v.failed = true;
        return v;
    }
    return (Value){.text = bytes, .len = len};
}

static void write_file(Value path, Value text, bool append, int line) {
    char *name = path_of(path);
    FILE *f = name ? fopen(name, append ? "ab" : "wb") : NULL;
    const char *problem = NULL;
    if (!f) problem = !name ? "تعذّرت الكتابة في الملف «%.*s»: اسمه لا يصلح"
                    : errno == ENOENT ? "تعذّرت الكتابة في الملف «%.*s»: المجلد غير موجود"
                    : errno == EACCES ? "تعذّرت الكتابة في الملف «%.*s»: لا إذن بالكتابة فيه"
                    : errno == EISDIR ? "تعذّرت الكتابة في الملف «%.*s»: هذا مجلد لا ملف"
                    : "تعذّرت الكتابة في الملف «%.*s»";
    else {
        bool ok = fwrite(text.text, 1, text.len, f) == text.len;
        if (fclose(f) != 0 || !ok) problem = "تعذّرت الكتابة في الملف «%.*s»";
    }
    free(name);
    if (problem) stop(line, file_message(problem, path).text);
}

/* يستدعي تعريفًا: يضع المعطيات في أسمائها، ثم يعيد ما كان فيها بعده. */
static Value call(const Definition *d, const Expr *a, const Expr *b) {
    Value given[2] = {0}, saved[2];
    if (a) given[0] = eval(a);
    if (b) given[1] = eval(b);
    char here;
    uintptr_t now = (uintptr_t)&here;
    if (++depth > MAX_DEPTH || (stack_base > now ? stack_base - now : now - stack_base) > MAX_STACK) {
        fflush(output);
        fputs("\nخطأ تشغيل: الاستدعاء أعمق مما تسعه الذاكرة، فلعل تعريفًا يستدعي نفسه بلا نهاية\n", ERRORS);
        yasin_give_up();
    }
    for (int i = 0; i < d->param_count; i++) {
        saved[i] = *slot(d->params[i]);
        *slot(d->params[i]) = given[i];
    }
    Value result = {0};
    for (const Branch *br = d->branches; br; br = br->next) {
        if (d->kind == D_ADJECTIVE) { result.number = eval(br->condition).number; break; }
        if (!br->condition || eval(br->condition).number) { result = eval(br->value); break; }
    }
    for (int i = 0; i < d->param_count; i++) *slot(d->params[i]) = saved[i];
    depth--;
    return result;
}

static void run_block(const Stmt *s);
static Value returned; /* ما أرجعه الإجراء بـ«أرجِعْ» */

/* يستدعي إجراءً: يحفظ أسماءه ليعود إليها إن استدعى نفسه. */
static Value perform(const Procedure *p, const Expr *a, const Expr *b) {
    Value given[2] = {0};
    if (a) given[0] = eval(a);
    if (b) given[1] = eval(b);
    if (++depth > MAX_DEPTH) {
        fflush(output);
        fputs("\nخطأ تشغيل: الاستدعاء أعمق مما تسعه الذاكرة، فلعل إجراءً يستدعي نفسه بلا نهاية\n", ERRORS);
        yasin_give_up();
    }
    Value *saved = new_values((size_t)p->local_count);
    for (int i = 0; i < p->local_count; i++) saved[i] = *slot(p->locals[i]);
    for (int i = 0; i < p->param_count; i++) *slot(p->params[i]) = given[i];
    returned = (Value){0};
    run_block(p->body);
    Value result = returned;
    for (int i = 0; i < p->local_count; i++) *slot(p->locals[i]) = saved[i];
    free(saved);
    depth--;
    return result;
}

static Value eval(const Expr *e) {
    Value v = {0};
    switch (e->kind) {
    case E_NUMBER: v.number = e->number; break;
    case E_TEXT: v.text = e->text; v.len = e->text_len; break;
    case E_NAME: v = *slot(e->name); break;
    case E_MULTIPLY: case E_ADD: case E_SUBTRACT: case E_REMAINDER: {
        int64_t a = eval(e->left).number;
        v.number = arithmetic(e->kind, a, eval(e->right).number, e->span.line);
        break;
    }
    case E_JOIN: {
        Value a = eval(e->left), b = eval(e->right);
        char digits[41];
        if (type_of(e->right->type) == TYPE_NUMBER) {
            FILE *f = fmemopen(digits, sizeof digits, "w");
            put_number(f, b.number);
            b.len = (size_t)ftell(f);
            fclose(f);
            b.text = digits;
        }
        char *joined = malloc(a.len + b.len + 1);
        if (!joined) fatal("نفدت الذاكرة");
        memcpy(joined, a.text, a.len);
        memcpy(joined + a.len, b.text, b.len);
        v.text = joined;
        v.len = a.len + b.len;
        break;
    }
    case E_LIST: case E_RECORD:
        v.items = new_values((size_t)e->item_count);
        v.count = (size_t)e->item_count;
        for (int i = 0; i < e->item_count; i++) v.items[i] = eval(e->items[i]);
        break;
    case E_FIRST: case E_REST: {
        Value list = eval(e->left);
        if (!list.count) stop(e->span.line, e->kind == E_FIRST ? "القائمة خالية، فلا أول لها" : "القائمة خالية، فلا باقي لها");
        if (e->kind == E_FIRST) v = list.items[0];
        else { v.items = list.items + 1; v.count = list.count - 1; }
        break;
    }
    case E_EMPTY: v.number = (eval(e->left).count == 0) != (e->number != 0); break;
    case E_COUNT: v.number = (int64_t)eval(e->left).count; break;
    case E_APPEND: {
        Value list = eval(e->left), item = eval(e->right);
        v.items = new_values(list.count + 1);
        if (list.count) memcpy(v.items, list.items, sizeof(Value) * list.count);
        v.items[list.count] = item;
        v.count = list.count + 1;
        break;
    }
    case E_FIELD: v = eval(e->left).items[e->field]; break;
    case E_LETTERS: {
        Value t = eval(e->left);
        for (size_t i = 0; i < t.len; i++) {
            unsigned char c = (unsigned char)t.text[i];
            if ((c & 0xC0) == 0x80) continue;
            if (c == 0xD9 && i + 1 < t.len) {
                unsigned char d = (unsigned char)t.text[i + 1];
                if ((d >= 0x8B && d <= 0x92) || d == 0xB0) continue;
            }
            v.number++;
        }
        break;
    }
    case E_NEGATE: v.number = arithmetic(E_SUBTRACT, 0, eval(e->left).number, e->span.line); break;
    case E_CALL: case E_IS: v = call(e->definition, e->left, e->right); break;
    case E_IS_NOT: v.number = !call(e->definition, e->left, NULL).number; break;
    case E_ERROR: v = eval(e->left); v.failed = true; break;
    case E_IS_ERROR: {
        Value x = eval(e->left);
        if (e->name) *slot(e->name) = x;
        v.number = x.failed;
        break;
    }
    case E_READ_FILE: v = read_file(eval(e->left)); break;
    case E_OPEN_SERVER: v = open_server(eval(e->left).number); break;
    case E_PERFORM: v = perform(e->procedure, e->left, e->right); break;
    case E_REASON: {
        Value x = eval(e->left);
        v.text = x.text;
        v.len = x.len;
        break;
    }
    case E_EQUAL: case E_NOT_EQUAL: {
        Value a = eval(e->left), b = eval(e->right);
        bool same = type_of(e->left->type) == TYPE_TEXT
            ? a.len == b.len && memcmp(a.text, b.text, a.len) == 0
            : a.number == b.number;
        v.number = e->kind == E_EQUAL ? same : !same;
        break;
    }
    default: {
        int64_t a = eval(e->left).number, b = eval(e->right).number;
        switch (e->kind) {
        case E_GREATER: v.number = a > b; break;
        case E_LESS: v.number = a < b; break;
        case E_AT_LEAST: v.number = a >= b; break;
        default: v.number = a <= b; break; /* E_AT_MOST */
        }
    }
    }
    return v;
}

/* كُتب شيء في السطر ولم يُختم بعد. وما يكتبه الإجراء يُختم بنقطة الجملة التي استدعته. */
static bool line_open;

/* ---- الصفحات: التشغيل المباشر يخدم زائرًا بعد زائر، فالمفسّر بحالة واحدة ---- */

static yn_response *response;

static Value open_server(int64_t port) {
    yn_error error = {""};
    /* يُفحص المدى هنا لأن العدد في ياسين أوسع من int. */
    char digits[32];
    int fd = port < 0 || port > 65535
        ? (snprintf(error.reason, sizeof error.reason, "المنفذ %s خارج المدى ٠–٦٥٥٣٥", yn_digits((long)port, digits)), -1)
        : yn_listen(NULL, (int)port, &error);
    if (fd >= 0) return (Value){.number = fd};
    char *reason = strdup(error.reason);
    if (!reason) fatal("نفدت الذاكرة");
    return (Value){.failed = true, .text = reason, .len = strlen(reason)};
}

static void send_text(const Stmt *s) {
    Value v = eval(s->value);
    char digits[64];
    if (type_of(s->value->type) != TYPE_TEXT) {
        FILE *f = fmemopen(digits, sizeof digits, "w");
        put_number(f, v.number);
        v.len = (size_t)ftell(f);
        fclose(f);
        v.text = digits;
    }
    char *body = realloc(response->body, response->body_len + v.len + 1);
    if (!body) fatal("نفدت الذاكرة");
    memcpy(body + response->body_len, v.text, v.len);
    response->body = body;
    response->body_len += v.len;
    body[response->body_len] = 0;
    if (s->limit) response->status = (int)s->limit->number;
}

static void on_page(const yn_request *request, yn_response *res, void *page) {
    (void)request;
    char base;
    stack_base = (uintptr_t)&base; /* خيط الخادم غير خيط البرنامج */
    depth = 0;
    response = res;
    yn_respond(res, 200, "text/html; charset=utf-8", "", 0);
    run_block(((const Procedure *)page)->body);
    fflush(output);
    response = NULL;
}

static const Program *running;

static void serve(int64_t fd, int line) {
    yn_error error = {""};
    yn_router *router = yn_router_new();
    if (!router) fatal("نفدت الذاكرة");
    for (const Procedure *p = running->pages; p; p = p->next) {
        char *path = strndup(p->page, p->page_len);
        if (!path || yn_route(router, "GET", path, on_page, (void *)p, &error)) stop(line, error.reason);
        free(path);
    }
    if (line_open) fputc('\n', output);
    line_open = false;
    fflush(output);
    fputs("يستقبل الخادم الزوار على المنفذ ", ERRORS);
    put_number(ERRORS, yn_local_port((int)fd, &error));
    fputc('\n', ERRORS);
    yn_serve_fd((int)fd, router, 1, &error);
    stop(line, error.reason);
}

/* ما يُكتب في جملة واحدة يأتي في سطر واحد. */
static void run_block(const Stmt *s) {

    for (; s; s = s->next) {
        switch (s->kind) {
        case S_WRITE: case S_APPEND_FILE: {
            Value v = eval(s->value);
            if (s->file) {
                if (type_of(s->value->type) != TYPE_TEXT) {
                    char *digits = NULL;
                    size_t len = 0;
                    FILE *f = open_memstream(&digits, &len);
                    put_number(f, v.number);
                    fclose(f);
                    v = (Value){.text = digits, .len = len};
                }
                write_file(eval(s->file), v, s->kind == S_APPEND_FILE, s->span.line);
                break;
            }
            if (type_of(s->value->type) == TYPE_TEXT) fwrite(v.text, 1, v.len, output);
            else put_number(output, v.number);
            line_open = true;
            break;
        }
        case S_LET: *slot(s->name) = eval(s->value); break;
        case S_INCREASE: case S_DECREASE: {
            Value *n = slot(s->name);
            n->number = arithmetic(s->kind == S_INCREASE ? E_ADD : E_SUBTRACT, n->number, eval(s->value).number, s->span.line);
            break;
        }
        case S_IF:
            for (const Branch *b = s->branches; b; b = b->next)
                if (!b->condition || eval(b->condition).number) { run_block(b->body); break; }
            break;
        case S_FOR: {
            if (!s->limit) {
                Value list = eval(s->value);
                for (size_t i = 0; i < list.count; i++) {
                    *slot(s->name) = list.items[i];
                    run_block(s->body);
                }
                break;
            }
            int64_t first = eval(s->value).number, last = eval(s->limit).number;
            for (int64_t i = first; i <= last; i++) {
                *slot(s->name) = (Value){.number = i};
                run_block(s->body);
                if (i == last) break;
            }
            break;
        }
        case S_WHILE:
            while (eval(s->value).number) run_block(s->body);
            break;
        case S_CALL: perform(s->procedure, s->value, s->limit); break;
        case S_RETURN: returned = eval(s->value); break;
        case S_SEND: send_text(s); break;
        case S_SERVE: serve(eval(s->value).number, s->span.line); break;
        }
        if (s->ends_sentence) {
            if (line_open) fputc('\n', output);
            line_open = false;
        }
    }
}

int evaluate(FILE *out, const Program *program) {
    char base;
    output = out;
    running = program;
    depth = 0;
    line_open = false;
    stack_base = (uintptr_t)&base;
    if (values) memset(values, 0, sizeof *values * (size_t)capacity);
    run_block(program->commands);
    if (fflush(out) == 0 && !ferror(out)) return 0;
    fputs("خطأ تشغيل: تعذّرت الكتابة\n", ERRORS);
    return 1;
}

int yasin_run_source(const char *text, size_t len, FILE *out, FILE *err) {
    jmp_buf trap;
    jmp_buf *outer = yasin_trap;
    FILE *outer_errors = yasin_errors;
    char *copy = malloc(len + 1);
    if (!copy) return 1;
    memcpy(copy, text, len);
    copy[len] = '\0';
    source = (Source){"", copy, len, 0};
    load_text();
    yasin_errors = err;
    yasin_trap = &trap;
    int code = 1;
    if (setjmp(trap) == 0) code = evaluate(out, parse(lex()));
    fflush(out);
    yasin_trap = outer;
    yasin_errors = outer_errors;
    /* لا يُحرَّر النص: الشجرة تشير إليه، وهي لا تُحرَّر بعد. */
    return code;
}
