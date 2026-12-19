/* مترجم ياسين: التعريفات المشتركة بين وحداته. */
#ifndef YASIN_H
#define YASIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* ---- الحروف والحركات ---- */

enum {
    FATHATAN = 1, DAMMATAN = 2, KASRATAN = 4,
    FATHA = 8, DAMMA = 16, KASRA = 32,
    SHADDA = 64, SUKUN = 128, DAGGER = 256,
    TANWIN = FATHATAN | DAMMATAN | KASRATAN,
    VOWELS = TANWIN | FATHA | DAMMA | KASRA | SUKUN
};

enum { MAX_WORD = 64 };

/* الحرف ومعه حركاته مجموعةً، فلا أثر لترتيب كتابتها. */
typedef struct {
    uint32_t cp;
    uint16_t marks;
} Letter;

/* ---- الملف والرسائل ---- */

typedef struct {
    const char *path;
    char *text;
    size_t len;
    int unit; /* رقم الملف بين ملفات البرنامج */
} Source;

typedef struct {
    size_t start, end; /* موضع الكلمة في الملف بالبايت */
    int line;
    const Source *file;
} Span;

/* أصناف الخطأ في القسم ٧ من وثيقة التصميم. */
typedef enum { QABIH, MULBIS, MUHAL } ErrorKind;

extern Source source;

/* إن ضُبط yasin_trap عاد الخطأ إليه بدل إنهاء البرنامج، وكُتبت الرسالة في yasin_errors. */
#include <setjmp.h>
extern jmp_buf *yasin_trap;
extern FILE *yasin_errors;
_Noreturn void yasin_give_up(void);

_Noreturn void fail(Span at, ErrorKind kind, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
void warn(Span at, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
_Noreturn void fatal(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void *allocate(size_t size);

/* يقرأ محرفًا واحدًا، ويعيد طوله بالبايت أو صفرًا إن فسد الترميز. */
int decode_utf8(const char *s, size_t len, uint32_t *cp);
int encode_utf8(uint32_t cp, char out[4]);

/* ---- المحلل اللفظي ---- */

typedef enum { T_WORD, T_STRING, T_NUMBER, T_PERIOD, T_COMMA, T_COLON, T_END } TokenKind;

typedef struct {
    TokenKind kind;
    Span span;
    Letter *letters; /* للكلمة */
    int count;
    int64_t number;      /* للعدد المكتوب بالأرقام */
    const char *string;  /* للنص، بلا علامتيه */
    size_t string_len;
} Token;

Token *lex(void);

/* ---- الملفات المستعملة (التصميم ٤-٨) ---- */

/* يقرأ الملف وما يستعمله، ويعيد كلماتها متصلة: المستعمَل أولًا، والملف المشغَّل آخرًا. */
Token *load_program(const char *path);
/* يُعدّ للتشغيل من نص، حيث لا ملفات تُستعمل. */
void load_text(void);
extern bool units_loaded; /* قرأ load_program الملفات، فجمل الاستعمال قد حُلّت */
extern int main_unit;
/* أيرى الملف from تعريفات الملف to؟ */
bool unit_sees(int from, int to);

/* ---- الكلمات ---- */

typedef enum { RAF, NASB, JARR } Case;
typedef enum { INDEFINITE, DEFINITE, ANNEXED, PROPER } State;

bool marks_agree(uint16_t a, uint16_t b);
/* أتطابق الكلمة، بعد حذف skip من أولها، هذه الصورة؟ لا تُفحص حركة الآخر. */
bool word_is(const Token *t, int skip, const char *form);
bool has_prefix(const Token *t, uint32_t cp);
/* يفحص حركة الآخر بموقع الكلمة. alif: حُذفت من آخرها ألف التنوين. */
void check_ending(const Token *t, Case wanted, State state, bool alif);
void check_jussive(const Token *t);
/* نص الكلمة كما كتبها المبرمج. */
#define WORD(t) (int)((t)->span.end - (t)->span.start), (t)->span.file->text + (t)->span.start

/* يقرأ عددًا مكتوبًا بالكلمات من at، ويعيد عدد الكلمات المقروءة أو صفرًا. */
int read_number_words(const Token *at, Case wanted, int64_t *value);

/* ---- شجرة الإسناد ---- */

typedef enum { TYPE_UNKNOWN, TYPE_NUMBER, TYPE_TEXT, TYPE_LIST, TYPE_RECORD, TYPE_SERVER } Type;

/* نوع يُستنتج: يُربط بغيره حتى يُعرف. */
struct Record;

typedef struct TypeVar {
    struct TypeVar *link;
    Type type;
    struct TypeVar *element; /* للقائمة */
    struct Record *record;   /* للسجل */
} TypeVar;

Type type_of(TypeVar *t);

/* حال القيمة التي قد تكون خطأً، في موضع من البرنامج. */
typedef enum { SAFE, MAY_FAIL, FAILED } Fault;

typedef struct Symbol {
    Letter *letters; /* بلا أل ولا إعراب */
    int count;
    bool definite, feminine;
    bool open; /* لم يُعرف جنسه بعد، كمعطى بلا تاء */
    bool fallible;  /* قيمته قد تكون خطأً، كما أُعلن */
    Fault fault;    /* حاله الآن في الشرط: لم يُفحص، أو خطأ، أو سليم */
    TypeVar *type;
    int id;
    struct Symbol *next;
} Symbol;

typedef enum {
    E_NUMBER, E_TEXT, E_NAME, E_MULTIPLY, E_ADD, E_SUBTRACT, E_REMAINDER, E_NEGATE, E_CALL, E_JOIN, E_LETTERS,
    E_LIST, E_FIRST, E_REST, E_EMPTY, E_APPEND, E_COUNT, E_RECORD, E_FIELD,
    /* الشروط */
    E_GREATER, E_LESS, E_AT_LEAST, E_AT_MOST, E_EQUAL, E_NOT_EQUAL, E_IS, E_IS_NOT,
    /* الخطأ: «خطأٌ «…»» و«إن كان … خطأً» و«سببُه» */
    E_ERROR, E_IS_ERROR, E_REASON,
    /* «مقروءًا من الملفِّ «…»»: نص أو خطأ */
    E_READ_FILE,
    /* «ناتجَ اجمعْ ٣ و٤»: ناتج إجراء */
    E_PERFORM,
    /* «مفتوحًا على المنفذِ ٨٠٨٠»: خادم أو خطأ */
    E_OPEN_SERVER
} ExprKind;

struct Definition;
struct Procedure;

typedef struct Expr {
    ExprKind kind;
    TypeVar *type;
    Span span;
    int64_t number;
    const char *text;
    size_t text_len;
    Symbol *name;
    struct Definition *definition; /* للاستدعاء والصفة */
    struct Procedure *procedure;   /* لناتج الإجراء */
    struct Expr *left, *right;
    struct Expr **items;   /* عناصر القائمة، وحقول السجل بترتيبها */
    int item_count;
    struct Record *record;
    int field;
    bool may_fail; /* قد يكون خطأً: لا يُستعمل حتى يُفحص */
    bool unwrap;   /* اسم قد يكون خطأً، وقد ثبت هنا أنه سليم */
} Expr;

/* «للشخصِ اسمٌ وعمرٌ.» */
enum { MAX_FIELDS = 16 };
typedef struct Record {
    Symbol *name; /* بلا أل */
    Symbol *fields[MAX_FIELDS];
    TypeVar *types[MAX_FIELDS];
    int count;
    TypeVar *type;
    const Token *start, *end;
    struct Record *next;
} Record;

struct Stmt;

/* فرع شرط: condition فارغ في «وإلا». */
typedef struct Branch {
    Expr *condition;
    Expr *value;        /* في التعريف */
    struct Stmt *body;  /* في الأمر */
    struct Branch *next;
} Branch;

typedef enum { D_VALUE, D_ADJECTIVE } DefinitionKind;

typedef struct Definition {
    DefinitionKind kind;
    Symbol *head;        /* الاسم، أو الصفة */
    Symbol *negation;    /* الصفة المقابلة بعد «وإلا» */
    Symbol *words[4];    /* للتعريف المركب: «القيمة المطلقة» */
    int word_count;
    bool phrase;         /* المعطى باللام */
    Symbol *params[2];
    int param_count;
    TypeVar *type;
    Branch *branches;
    bool fallible;       /* أحد نواتجه «خطأٌ» */
    const Token *start, *body, *end;
    int id;
    struct Definition *next;
} Definition;

typedef enum { S_WRITE, S_LET, S_INCREASE, S_DECREASE, S_IF, S_FOR, S_WHILE, S_APPEND_FILE, S_CALL, S_RETURN,
    S_SEND,  /* «أرسلْ س [بالحالةِ ن]» في جواب صفحة: الحالة في limit */
    S_SERVE  /* «استقبلِ الزوارَ على الخادمِ» */
} StmtKind;

typedef struct Stmt {
    StmtKind kind;
    Span span;
    Symbol *name;
    Expr *value;         /* وفي «لكل» أول المدى، وفي «ما دام» الشرط */
    Expr *limit;         /* آخر المدى في «لكل» */
    struct Stmt *body;   /* جسم التكرار */
    Branch *branches;
    Expr *file;          /* «اكتبْ … في الملفِّ «…»» و«أضِفْ … إلى الملفِّ «…»» */
    struct Procedure *procedure; /* «حيِّ «أحمد»»: المعطيان في value وlimit */
    bool ends_sentence;
    struct Stmt *next;
} Stmt;

/* «إذا قيل حيِّ الضيفَ فاكتبْ …» (التصميم ٤-٩)، و«إذا طُلبت الصفحةُ «/» فأرسلْ …». */
typedef struct Procedure {
    const char *page;     /* مسار الصفحة لمعالج الصفحة، وإلا NULL */
    size_t page_len;
    Letter verb[MAX_WORD]; /* الفعل بلا حركة آخره */
    int verb_count;
    Symbol *params[2];
    int param_count;
    Stmt *body;
    TypeVar *result;      /* نوع ما يُرجعه، أو NULL */
    Symbol **locals;      /* المعطيات وما أُعلن في الجسم، ليُحفظ في الاستدعاء الذاتي */
    int local_count;
    const Token *start, *body_start, *end;
    int id;
    struct Procedure *next;
} Procedure;

typedef struct {
    Definition *definitions;
    Procedure *procedures;
    Procedure *pages;
    Stmt *commands;
} Program;

Program *parse(Token *tokens);
void print_tree(FILE *out, const Program *program);
void generate_c(FILE *out, const Program *program);
/* أيفتح البرنامج خادمًا أو يعرّف صفحة؟ فيحتاج إلى الخيوط عند الربط. */
bool program_serves(const Program *program);
/* يشغّل البرنامج مباشرة بلا مترجم C، ويعيد رمز الخروج. */
int evaluate(FILE *out, const Program *program);

/* يشغّل نصًّا مباشرة دون أن ينهي البرنامج المستضيف، كتطبيق الآيباد.
 * يكتب الناتج في out ورسالة الخطأ في err، ويعيد صفرًا إن نجح. */
int yasin_run_source(const char *text, size_t len, FILE *out, FILE *err);

#endif
