/* أمر yasin: يقرأ ملف .يس، ويبنيه أو يشغّله. */
#include "yasin.h"

#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef YASIN_VERSION
#define YASIN_VERSION "0.1.0"
#endif

extern char **environ;

static const char usage[] =
    "الاستعمال:\n"
    "  yasin شغّل  ملف.يس            ترجمة وتشغيل\n"
    "  yasin نفّذ  ملف.يس            تشغيل مباشر بلا مترجم C\n"
    "  yasin ابنِ  ملف.يس [-o ناتج]  ترجمة إلى ملف تنفيذي\n"
    "  yasin سي    ملف.يس            عرض كود C المولَّد\n"
    "  yasin شجرة  ملف.يس            عرض شجرة الإسناد\n"
    "  yasin الإصدار                 عرض رقم الإصدار\n"
    "والأسماء الإنجليزية run وeval وbuild وemit-c وtree مقبولة أيضًا.\n";

static char *join(const char *a, const char *b);

/* اسم الأمر بلا تشكيل، فـ«شغّل» و«شغل» سواء. */
static const char *command_name(const char *arg) {
    static const char *const names[][2] = {
        {"شغل", "run"}, {"نفذ", "eval"}, {"ابن", "build"}, {"سي", "emit-c"}, {"شجرة", "tree"}, {"الإصدار", "version"},
    };
    char *plain = join(arg, ""), *out = plain;
    for (const char *p = arg; *p;) {
        unsigned char a = (unsigned char)p[0], b = (unsigned char)p[1];
        if (a == 0xD9 && b >= 0x8B && b <= 0x92) { p += 2; continue; } /* الحركات */
        *out++ = *p++;
    }
    *out = '\0';
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcmp(plain, names[i][0])) return names[i][1];
    return arg;
}

static void read_source(const char *path) {
    size_t n = strlen(path), ext = strlen(".يس");
    if (n <= ext || strcmp(path + n - ext, ".يس") != 0) fatal("الملف «%s» لا ينتهي بالامتداد .يس", path);
    FILE *f = fopen(path, "rb");
    if (!f) fatal("تعذّر فتح «%s»: %s", path, strerror(errno));
    size_t capacity = 4096, len = 0, got;
    char *text = malloc(capacity);
    while (text && (got = fread(text + len, 1, capacity - len, f)) > 0) {
        len += got;
        if (len == capacity) text = realloc(text, capacity *= 2);
    }
    if (!text) fatal("نفدت الذاكرة");
    if (ferror(f)) fatal("تعذّرت قراءة «%s»: %s", path, strerror(errno));
    fclose(f);
    source = (Source){path, text, len};
}

static volatile sig_atomic_t child, interrupted;

static void on_signal(int number) {
    interrupted = number;
    if (child > 0) kill((pid_t)child, number);
}

static const int handled[] = {SIGINT, SIGTERM, SIGHUP};

/* يشغّل أمرًا بلا صدفة، ويعيد رمز خروجه. الإشارات تُمرَّر إليه ليُحذف المؤقت بعده. */
static int run(char *const argv[]) {
    sigset_t set, old;
    posix_spawnattr_t attributes;
    pid_t pid;
    int status;
    sigemptyset(&set);
    for (size_t i = 0; i < sizeof handled / sizeof *handled; i++) sigaddset(&set, handled[i]);
    sigprocmask(SIG_BLOCK, &set, &old);
    if (interrupted) { sigprocmask(SIG_SETMASK, &old, NULL); return 1; }
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setsigdefault(&attributes, &set);
    posix_spawnattr_setsigmask(&attributes, &old);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
    int error = posix_spawnp(&pid, argv[0], NULL, &attributes, argv, environ);
    posix_spawnattr_destroy(&attributes);
    if (!error) child = pid;
    sigprocmask(SIG_SETMASK, &old, NULL);
    if (error) {
        fprintf(stderr, "ياسين: تعذّر تشغيل «%s»: %s\n", argv[0], strerror(error));
        return 127;
    }
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) { child = 0; return 1; }
    child = 0;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

static char *join(const char *a, const char *b) {
    char *out = allocate(strlen(a) + strlen(b) + 1);
    strcpy(out, a);
    strcat(out, b);
    return out;
}

static int build(const Program *program, const char *output, bool execute) {
    const char *base = getenv("TMPDIR");
    if (!base || !*base) base = "/tmp";
    char *dir = join(*base == '/' ? "" : "./", join(base, "/yasin-XXXXXX"));
    for (size_t i = 0; i < sizeof handled / sizeof *handled; i++) {
        struct sigaction action = {.sa_handler = on_signal}, before;
        sigemptyset(&action.sa_mask);
        sigaction(handled[i], NULL, &before);
        if (before.sa_handler != SIG_IGN) sigaction(handled[i], &action, NULL);
    }
    if (!mkdtemp(dir)) fatal("تعذّر إنشاء مجلد مؤقت: %s", strerror(errno));
    char *c_path = join(dir, "/program.c"), *program_path = join(dir, "/program");
    FILE *f = fopen(c_path, "wb");
    bool written = f != NULL;
    if (f) {
        generate_c(f, program);
        written = !ferror(f);
        written = fclose(f) == 0 && written;
    }
    int code = 1;
    if (!written) fprintf(stderr, "ياسين: تعذّرت كتابة الملف المؤقت\n");
    else {
        /* قد يحمل CC خيارات، مثل «gcc -m64». */
        const char *cc = getenv("CC");
        char *words = join(cc && cc[strspn(cc, " \t")] ? cc : "cc", "");
        char **argv = allocate(sizeof *argv * (strlen(words) + 8));
        int n = 0;
        for (char *w = strtok(words, " \t"); w; w = strtok(NULL, " \t")) argv[n++] = w;
        argv[n++] = "-std=gnu11";
        argv[n++] = execute ? "-O1" : "-O2"; /* التشغيل المباشر يقدّم سرعة الترجمة */
        argv[n++] = "-w";
        argv[n++] = "-o";
        argv[n++] = execute ? program_path : (char *)output;
        argv[n++] = c_path;
        code = run(argv);
        if (code) fprintf(stderr, "ياسين: فشل مترجم C\n");
        else if (execute) code = run((char *[]){program_path, NULL});
    }
    unlink(c_path);
    unlink(program_path);
    rmdir(dir);
    if (interrupted) {
        signal(interrupted, SIG_DFL);
        raise(interrupted);
    }
    return code;
}

static char *default_output(const char *path) {
    const char *slash = strrchr(path, '/');
    char *name = join(slash ? slash + 1 : path, "");
    name[strlen(name) - strlen(".يس")] = '\0';
    if (!*name) fatal("الملف بلا اسم، فحدد الناتج بـ -o");
    return join("./", name);
}

int main(int argc, char **argv) {
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        fputs(usage, stdout);
        return 0;
    }
    if (argc == 2 && (!strcmp(argv[1], "--version") || !strcmp(command_name(argv[1]), "version"))) {
        puts("ياسين " YASIN_VERSION);
        return 0;
    }
    if (argc < 2) { fputs(usage, stderr); return 2; }
    const char *command = command_name(argv[1]);
    bool with_output = argc == 5 && !strcmp(command, "build") && !strcmp(argv[3], "-o");
    if (argc != 3 && !with_output) { fputs(usage, stderr); return 2; }
    bool is_build = !strcmp(command, "build"), is_run = !strcmp(command, "run");
    bool is_c = !strcmp(command, "emit-c"), is_tree = !strcmp(command, "tree");
    bool is_eval = !strcmp(command, "eval");
    if (!is_build && !is_run && !is_c && !is_tree && !is_eval) { fputs(usage, stderr); return 2; }

    read_source(argv[2]);
    const Program *program = parse(lex());
    if (is_c || is_tree) {
        if (is_c) generate_c(stdout, program);
        else print_tree(stdout, program);
        return fflush(stdout) || ferror(stdout);
    }
    if (is_eval) return evaluate(stdout, program);
    const char *output = is_run ? NULL : with_output ? argv[4] : default_output(argv[2]);
    struct stat a, b;
    if (output && stat(output, &a) == 0 && stat(argv[2], &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino)
        fatal("الناتج هو الملف المصدر نفسه");
    return build(program, output, is_run);
}
