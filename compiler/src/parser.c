/* النحو: من الكلمات إلى شجرة الإسناد، مع فحص الأسماء والأنواع. */
#include "yasin.h"

#include <string.h>

enum { ALIF = 0x627, LAM = 0x644, WAW = 0x648, FA = 0x641, TA_MARBUTA = 0x629, NUN = 0x646,
       TA = 0x62A, HA = 0x647, MIM = 0x645, YA = 0x64A };

typedef enum { LINK_NONE, LINK_WAW, LINK_FA, LINK_THUMMA } Link;

static Token *tok;
static Symbol *symbols; /* النطاق الحالي */
static int symbol_count;
static Definition *definitions;
static int definition_count;
static Definition *pair; /* التعريف الذي معطاه مثنى، في أثناء جسمه */
static Procedure *procedures;
static int procedure_count;
static Procedure *current_procedure; /* الإجراء الذي يُقرأ جسمه */
static Procedure *verb_procedure;    /* الإجراء الذي وجده verb_at آخر مرة */
static Procedure *pages;             /* «إذا طُلبت الصفحةُ «…» فـ…» */
static int page_count;
static Procedure *current_page;      /* الصفحة التي يُقرأ جوابها */

/* ما قد يكون خطأً لا يُستعمل حتى يُفحص (التصميم ٦-٢). ويجوز في موضعين فقط:
 * قيمة «ليكن»، واسم «كان» قبل «خطأً». */
static bool fallible_ok;

/* ما فُحص بـ«إن كان … خطأً» ولم يكن اسمًا: يُحفظ ناتجه في اسم خفي،
 * فيعود إليه الضمير، ويُقرأ منه إن ذُكرت العبارة نفسها في الجواب. */
typedef struct Narrowed {
    const struct Expr *value;
    Symbol *as;
    struct Narrowed *next;
} Narrowed;
static Narrowed *narrowed;

static TypeVar NUMBER = {.type = TYPE_NUMBER}, TEXT = {.type = TYPE_TEXT};
static TypeVar WRITABLE;
static TypeVar SERVER = {.type = TYPE_SERVER}; /* للضمير بعد «اكتبْ»: عدد أو نص، لا قائمة ولا سجل */

static TypeVar *root(TypeVar *t) {
    while (t->link) t = t->link;
    return t;
}

Type type_of(TypeVar *t) { return root(t)->type; }

static TypeVar *new_type(void) { return allocate(sizeof(TypeVar)); }

static bool unify(TypeVar *a, TypeVar *b) {
    a = root(a);
    b = root(b);
    if (a == b) return true;
    if (a->type == TYPE_UNKNOWN) { a->link = b; return true; }
    if (b->type == TYPE_UNKNOWN) { b->link = a; return true; }
    if (a->type != b->type) return false;
    if (a->type == TYPE_LIST) return unify(a->element, b->element);
    if (a->type == TYPE_RECORD) return a->record == b->record;
    return true;
}

static TypeVar *list_of(TypeVar *element) {
    TypeVar *t = new_type();
    t->type = TYPE_LIST;
    t->element = element;
    return t;
}

static TypeVar *element_of(TypeVar *list) { return root(list)->element; }

static const char *type_name(TypeVar *t) {
    switch (type_of(t)) {
    case TYPE_NUMBER: return "عدد";
    case TYPE_TEXT: return "نص";
    case TYPE_LIST: return "قائمة";
    case TYPE_RECORD: return "سجل";
    case TYPE_SERVER: return "خادم";
    default: return "قيمة";
    }
}

static Record *records;

static bool at_word(const char *form) { return word_is(tok, 0, form); }

static _Noreturn void unexpected(const char *wanted) {
    switch (tok->kind) {
    case T_END: fail(tok->span, QABIH, "انتهى الملف والمنتظر %s", wanted);
    case T_PERIOD: fail(tok->span, QABIH, "الجملة ناقصة: المنتظر %s قبل النقطة", wanted);
    default: fail(tok->span, QABIH, "المنتظر %s لا «%.*s»", wanted, WORD(tok));
    }
}

/* ---- الأسماء ---- */

/* صورة الاسم المعجمية: بلا أل ولا حركة إعراب. */
typedef struct {
    Letter letters[MAX_WORD];
    int count;
    bool definite;
} Name;

static bool has_tanwin(const Token *t) {
    for (int i = 0; i < t->count; i++)
        if (t->letters[i].marks & TANWIN) return true;
    return false;
}

static bool starts_with_al(const Token *t) {
    return t->count > 3 && t->letters[0].cp == ALIF && t->letters[1].cp == LAM;
}

static Name read_name(const Token *t, bool definite, bool drop_alif) {
    Name name = {.count = 0, .definite = definite};
    for (int i = definite ? 2 : 0; i < t->count - (drop_alif ? 1 : 0); i++) {
        name.letters[name.count] = t->letters[i];
        name.letters[name.count++].marks &= (uint16_t)~TANWIN;
    }
    /* شدة الحرف الشمسي بعد أل من النطق لا من بنية الاسم. */
    if (definite) name.letters[0].marks &= (uint16_t)~SHADDA;
    name.letters[name.count - 1].marks &= (uint16_t)~VOWELS;
    return name;
}

/* المنوَّن لا تدخله أل، فألف «التزامٌ» ولامها من أصله. */
static Name name_of(const Token *t) { return read_name(t, starts_with_al(t) && !has_tanwin(t), false); }

static bool same_name(const Name *n, const Symbol *s) {
    if (n->count != s->count || n->definite != s->definite) return false;
    for (int i = 0; i < n->count; i++)
        if (n->letters[i].cp != s->letters[i].cp || !marks_agree(n->letters[i].marks, s->letters[i].marks)) return false;
    return true;
}

/* يوحّد الحروف التي يكثر الخلط بينها، للاقتراح ولمنع الأسماء المتشابهة. */
static uint32_t fold(uint32_t cp) {
    switch (cp) {
    case 0x622: case 0x623: case 0x625: return ALIF;
    case TA_MARBUTA: return 0x647;
    case 0x649: return 0x64A;
    default: return cp;
    }
}

static bool look_alike(const Name *n, const Symbol *s) {
    if (n->count != s->count) return false;
    for (int i = 0; i < n->count; i++)
        if (fold(n->letters[i].cp) != fold(s->letters[i].cp)) return false;
    return true;
}

static int smaller(int a, int b) { return a < b ? a : b; }

static int distance(const Name *n, const Symbol *s) {
    int row[MAX_WORD + 1];
    for (int j = 0; j <= s->count; j++) row[j] = j;
    for (int i = 1; i <= n->count; i++) {
        int diagonal = row[0];
        row[0] = i;
        for (int j = 1; j <= s->count; j++) {
            int above = row[j];
            int change = diagonal + (fold(n->letters[i - 1].cp) != fold(s->letters[j - 1].cp));
            row[j] = smaller(change, smaller(above, row[j - 1]) + 1);
            diagonal = above;
        }
    }
    return row[s->count];
}

static const char *spelling(const Letter *letters, int count, bool definite) {
    char *out = allocate((size_t)count * 4 + 8), *p = out;
    if (definite) { p += encode_utf8(ALIF, p); p += encode_utf8(LAM, p); }
    for (int i = 0; i < count; i++) p += encode_utf8(letters[i].cp, p);
    return out;
}

static const char *symbol_text(const Symbol *s) { return spelling(s->letters, s->count, s->definite); }

static Symbol *find_symbol(const Token *t, const Name *name) {
    Symbol *found = NULL;
    for (Symbol *s = symbols; s; s = s->next) {
        if (!same_name(name, s)) continue;
        if (found) fail(t->span, MULBIS, "«%.*s» تحتمل اسمين لا يفرّق بينهما إلا التشكيل، فاكتبه", WORD(t));
        found = s;
    }
    return found;
}

static bool is_reserved(const Token *t) {
    static const char *const words[] = {
        "اكتب", "ليكن", "لتكن", "زد", "أنقص", "ثم", "في", "إليه", "إليها", "منه", "منها",
        "مضروبا", "مضروبة", "موصولا", "موصولة", "ملحقا", "ملحقة", "خالية", "به", "بها", "مضافا", "مضافة", "مطروحا", "مطروحة",
        "إن", "إذا", "وإلا", "إلا", "كان", "كانت", "لكل", "ما", "دام", "دامت", "من", "إلى", "هو", "هي", "أو", "غير", "لا",
        "اسأل", "مقسوما", "مقسومة", "باقي", "سالب", "على", "نفسه", "نفسها", "فهو", "فهي", "خطأ", "مقروءا", "مقروءة", "أضف", "قيل", "أرجع",
        "أرسل", "استقبل", "مفتوحا", "مفتوحة", "طلبت",
    };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        if (word_is(t, 0, words[i])) return true;
    return false;
}

static void require_name(const char *wanted) {
    if (tok->kind != T_WORD || is_reserved(tok)) unexpected(wanted);
}

static Symbol *use_name(Case wanted) {
    require_name("اسم");
    Name name = name_of(tok);
    bool alif = false, ends_with_alif = tok->count > 2 && tok->letters[tok->count - 1].cp == ALIF;
    bool tanwin_alif = ends_with_alif && (tok->letters[tok->count - 2].marks & TANWIN);
    Symbol *s = NULL;
    /* القراءة الثانية لما أوله ألف ولام أصليتان، كـ«التزام» بلا تشكيل. */
    for (int reading = 0; reading < 2 && !s; reading++) {
        if (reading && !starts_with_al(tok)) break;
        bool definite = name.definite != (reading == 1);
        Name whole = read_name(tok, definite, false);
        if (!tanwin_alif) s = find_symbol(tok, &whole);
        if (definite && !has_tanwin(tok)) continue;
        if (!ends_with_alif) continue;
        Name stem = read_name(tok, definite, true); /* زيدًا ← زيد */
        Symbol *other = find_symbol(tok, &stem);
        if (s && other) fail(tok->span, MULBIS, "«%.*s» تحتمل «%s» و«%s»، فاكتب التشكيل", WORD(tok), symbol_text(other), symbol_text(s));
        if (other) { s = other; alif = true; }
    }
    if (!s) {
        const Symbol *near = NULL;
        int best = 2;
        for (const Symbol *other = symbols; other; other = other->next) {
            int d = distance(&name, other);
            if (d < best && name.count > 2) { best = d; near = other; }
        }
        if (near) fail(tok->span, MUHAL, "لم يُذكر «%.*s» قبل هذا. أتريد «%s»؟", WORD(tok), symbol_text(near));
        fail(tok->span, MUHAL, "لم يُذكر «%.*s» قبل هذا، فأعلنه أولًا بـ«ليكن»، مثل «ليكنِ العمرُ ٥.»", WORD(tok));
    }
    check_ending(tok, wanted, s->definite && !has_tanwin(tok) ? DEFINITE : PROPER, alif);
    tok++;
    return s;
}

/* ---- الجنس ---- */

/* يوافق الاسمُ الجنسَ؟ ومن لم يُعرف جنسه بعد ثبت على أول ما يُستعمل به. */
static bool agree(Symbol *s, bool feminine) {
    if (s->open) {
        s->feminine = feminine;
        s->open = false;
    }
    return s->feminine == feminine;
}

static bool may_agree(const Symbol *s, bool feminine) { return s->open || s->feminine == feminine; }

static bool expr_agrees(const Expr *e, bool feminine) {
    if (e->kind == E_NAME) return agree(e->name, feminine);
    if (e->kind == E_CALL) return agree(e->definition->head, feminine);
    return true;
}

static Symbol *new_symbol(const Name *name, TypeVar *type, bool feminine) {
    Symbol *s = allocate(sizeof *s);
    s->count = name->count;
    s->letters = allocate(sizeof(Letter) * (size_t)name->count);
    memcpy(s->letters, name->letters, sizeof(Letter) * (size_t)name->count);
    s->definite = name->definite;
    s->feminine = feminine || name->letters[name->count - 1].cp == TA_MARBUTA;
    s->type = type;
    s->id = ++symbol_count;
    return s;
}

/* ---- الضمائر المتصلة ---- */

typedef enum { NO_SUFFIX, HIS, HER, THEIR } Suffix;

/* «قسمتِه» ← «قسمت» والضمير. */
static Suffix suffix_of(const Token *t, Token *stem) {
    if (t->kind != T_WORD) return NO_SUFFIX;
    const Letter *l = t->letters;
    int n = t->count, k = 0;
    Suffix s = NO_SUFFIX;
    if (n > 4 && l[n - 1].cp == ALIF && l[n - 2].cp == MIM && l[n - 3].cp == HA) { s = THEIR; k = 3; }
    else if (n > 3 && l[n - 1].cp == ALIF && l[n - 2].cp == HA) { s = HER; k = 2; }
    else if (n > 2 && l[n - 1].cp == HA) { s = HIS; k = 1; }
    if (s) {
        *stem = *t;
        stem->count = n - k;
    }
    return s;
}

/* أتطابق الكلمة الصورة، مجردة أو بضمير؟ يعيد الضمير مزيدًا واحدًا، أو صفرًا. */
static int annexed_at(const char *form) {
    if (word_is(tok, 0, form)) return 1;
    Token stem;
    Suffix s = suffix_of(tok, &stem);
    return s && word_is(&stem, 0, form) ? (int)s + 1 : 0;
}

/* حركة آخر المضاف. count: طوله بلا الضمير. */
static void check_head(const Token *t, int count, Case wanted) {
    const Letter *last = &t->letters[count - 1];
    uint16_t vowel = last->marks & VOWELS;
    if (last->cp == YA) { /* المنقوص: يظهر النصب وحده */
        if (vowel && !(vowel == FATHA && wanted == NASB))
            fail(t->span, QABIH, "«%.*s»: حركة الياء لا توافق موقعها", WORD(t));
        return;
    }
    Token pair_of[2] = {*t, count == t->count ? t[1] : *t};
    pair_of[0].count = count;
    check_ending(pair_of, wanted, ANNEXED, false);
}

static void check_pronoun(const Token *t, int count, Case wanted, Suffix s) {
    uint16_t vowel = t->letters[count].marks & VOWELS;
    if (!vowel) return;
    const Letter *before = &t->letters[count - 1];
    bool kasra = before->cp == YA || (before->marks & KASRA) || (!(before->marks & VOWELS) && wanted == JARR);
    uint16_t expected = s == HER ? FATHA : kasra ? KASRA : DAMMA;
    if (vowel != expected && !(s == HIS && vowel == SUKUN))
        fail(t->span, QABIH, "«%.*s»: حركة الضمير غير صحيحة", WORD(t));
}

static const char *const pronoun_names[] = {"", "الهاء", "ها", "هما"};

static bool compatible(TypeVar *a, TypeVar *b) {
    Type x = type_of(a), y = b ? type_of(b) : TYPE_UNKNOWN;
    return x == TYPE_UNKNOWN || y == TYPE_UNKNOWN || x == y;
}

static Expr *new_expr(ExprKind kind, TypeVar *type, Span span) {
    Expr *e = allocate(sizeof *e);
    e->kind = kind;
    e->type = type;
    e->span = span;
    return e;
}

static Expr *name_expr(Symbol *s, Span span) {
    Expr *e = new_expr(E_NAME, s->type, span);
    e->name = s;
    return e;
}

static Expr *settle(Expr *e, bool ok);
static bool by_pronoun; /* العبارة ضمير، فلا تُقتبس في الرسالة */

/* مرجع الضمير: الاسم الوحيد في النطاق الذي يوافقه (القسم ٣-٣). */
static Expr *pronoun(Suffix s, TypeVar *wanted, Span at) {
    if (pair && s != THEIR)
        fail(at, MULBIS, "المعطى اثنان، فاكتب «أولُهما» أو «ثانيهما» بدل الضمير");
    if (s == THEIR) fail(at, MUHAL, "«هما» اثنان، ولا يصلح هنا إلا واحد");
    Symbol *found = NULL, *other = NULL;
    /* الأسماء المعلنة، ثم ما فُحص بـ«إن كان … خطأً». */
    Narrowed *n = narrowed;
    for (Symbol *c = symbols; c || n; c = c ? c->next : NULL) {
        if (!c) { c = n->as; n = n->next; }
        if (!may_agree(c, s == HER)) continue;
        if (wanted == &WRITABLE ? type_of(c->type) == TYPE_LIST || type_of(c->type) == TYPE_RECORD : !compatible(c->type, wanted))
            continue;
        if (found) other = c;
        else found = c;
    }
    if (!found) fail(at, MUHAL, "لا اسم يعود إليه الضمير «%s» هنا", pronoun_names[s]);
    if (wanted == &WRITABLE) wanted = NULL;
    if (other)
        fail(at, MULBIS, "الضمير «%s» يحتمل «%s» و«%s»، فاكتب الاسم", pronoun_names[s], symbol_text(found), symbol_text(other));
    agree(found, s == HER);
    if (wanted) unify(found->type, wanted);
    by_pronoun = true;
    Expr *e = settle(name_expr(found, at), false);
    by_pronoun = false;
    return e;
}

static void require(const Expr *e, TypeVar *wanted) {
    if (unify(e->type, wanted)) return;
    if (type_of(wanted) == TYPE_NUMBER) {
        /* اقتبس العبارة إن قصرت، ليعرف المبتدئ أيّ كلمة يقصد الخطأ */
        size_t n = e->span.end - e->span.start;
        const char *at = e->span.file->text + e->span.start;
        bool quoted = n >= 2 && memcmp(at, "«", 2) == 0; /* النص مقتبس أصلًا */
        if (n <= 40 && !memchr(at, '\n', n))
            fail(e->span, MUHAL, quoted ? "%.*s %s، والحساب لا يكون إلا بالأعداد" : "«%.*s» %s، والحساب لا يكون إلا بالأعداد",
                 (int)n, at, type_name(e->type));
        fail(e->span, MUHAL, "هذا %s، والحساب لا يكون إلا بالأعداد", type_name(e->type));
    }
    fail(e->span, MUHAL, "هذا %s، والمنتظر %s", type_name(e->type), type_name(wanted));
}

static void need_number(const Expr *e) { require(e, &NUMBER); }

/* ---- الخطأ قيمة (التصميم ٦-٢) ---- */

static bool same_expr(const Expr *a, const Expr *b) {
    if (!a || !b) return a == b;
    if (a->kind != b->kind || a->number != b->number || a->name != b->name || a->definition != b->definition
        || a->field != b->field || a->item_count != b->item_count || a->text_len != b->text_len)
        return false;
    if (a->text_len && memcmp(a->text, b->text, a->text_len)) return false;
    for (int i = 0; i < a->item_count; i++)
        if (!same_expr(a->items[i], b->items[i])) return false;
    return same_expr(a->left, b->left) && same_expr(a->right, b->right);
}

/* العبارة كما كُتبت بلا تشكيل، لتوضع في جملة الإصلاح المقترحة فلا تخالف حركتُها موقعَها. */
static const char *plain_text(Span at) {
    char *out = allocate(at.end - at.start + 1), *p = out;
    for (size_t i = at.start; i < at.end;) {
        uint32_t cp = 0;
        int n = decode_utf8(at.file->text + i, at.end - i, &cp);
        if (n <= 0) n = 1;
        if (!(cp >= 0x64B && cp <= 0x652)) { memcpy(p, at.file->text + i, (size_t)n); p += n; }
        i += (size_t)n;
    }
    return out;
}

static bool feminine_expr(const Expr *e) {
    const Symbol *s = e->kind == E_NAME ? e->name : e->kind == E_CALL ? e->definition->head : NULL;
    return s && !s->open && s->feminine;
}

/* استُعمل ما قد يكون خطأً قبل فحصه: يُرفض، ومعه الجملة التي تصلحه. */
static bool in_definition;

static _Noreturn void unhandled(const Expr *e) {
    const char *text = plain_text(e->span);
    if (in_definition) /* في الخبر: ينقل التعريف الخطأ أو يستبدل به قيمة */
        fail(e->span, MUHAL, "«%s» قد %s خطأً ولم يُعالَج ذلك. افحص%s في التعريف قبل أن تستعمل%s، مثل: "
             "… خطأٌ إن %s %s خطأً، وإلا فهو …", text, feminine_expr(e) ? "تكون" : "يكون",
             feminine_expr(e) ? "ها" : "ه", feminine_expr(e) ? "ها" : "ه", feminine_expr(e) ? "كانت" : "كان", text);
    if (feminine_expr(e))
        fail(e->span, MUHAL, "«%s» قد تكون خطأً ولم يُعالَج ذلك. افحصها قبل أن تستعملها، مثل: "
             "إن كانت %s خطأً فاكتبْ سببَها، وإلا فاكتبْها.", text, text);
    fail(e->span, MUHAL, "«%s» قد يكون خطأً ولم يُعالَج ذلك. افحصه قبل أن تستعمله، مثل: "
         "إن كان %s خطأً فاكتبْ سببَه، وإلا فاكتبْه.", text, text);
}

/* حال ما قد يكون خطأً في موضعه: سليم بعد الفحص فيُقرأ، أو لم يُفحص، أو ثبت أنه خطأ.
 * ok: يجوز هنا ما لم يُفحص. */
static Expr *settle(Expr *e, bool ok) {
    if (e->kind == E_CALL && e->may_fail)
        for (const Narrowed *n = narrowed; n; n = n->next)
            if (same_expr(n->value, e)) {
                Span span = e->span;
                e = name_expr(n->as, span);
                break;
            }
    if (e->kind == E_NAME && e->name->fallible) {
        if (e->name->fault == SAFE) {
            e->unwrap = true;
            return e;
        }
        e->may_fail = true;
        if (e->name->fault == FAILED && !ok) {
            bool her = !e->name->open && e->name->feminine;
            const char *what = by_pronoun ? "الضمير يعود إلى" : plain_text(e->span);
            fail(e->span, MUHAL, her ? "%s%s%s خطأ هنا، فلا قيمة لها تُستعمل. اكتبْ سببَها بدلها، مثل «فاكتبْ سببَها»"
                                     : "%s%s%s خطأ هنا، فلا قيمة له تُستعمل. اكتبْ سببَه بدله، مثل «فاكتبْ سببَه»",
                 by_pronoun ? "" : "«", what, by_pronoun ? "" : "»");
        }
    }
    if (e->may_fail && !ok) unhandled(e);
    return e;
}

/* بعد «إن كان X خطأً»: X خطأ في جواب هذا الشرط. يعيد الاسم الذي يحمله، أو NULL. */
static Symbol *begin_check(Expr *condition) {
    if (!condition || condition->kind != E_IS_ERROR || !condition->left->may_fail) return NULL;
    Expr *x = condition->left;
    if (x->kind == E_NAME) {
        x->name->fault = FAILED;
        return x->name;
    }
    const Symbol *head = x->definition->head;
    Symbol *s = allocate(sizeof *s);
    *s = *head;
    s->next = NULL;
    s->type = x->type;
    s->fallible = true;
    s->fault = FAILED;
    s->id = ++symbol_count;
    Narrowed *n = allocate(sizeof *n);
    n->value = x;
    n->as = s;
    n->next = narrowed;
    narrowed = n;
    condition->name = s;
    return s;
}

/* ---- الحروف المتصلة: و، ل ---- */

static bool prefix_at(const Token *t, uint32_t cp, uint16_t vowel) {
    if (t->kind != T_WORD || t->letters[0].cp != cp || !marks_agree(t->letters[0].marks, vowel)) return false;
    if (t->letters[0].marks & SHADDA) return false;
    return t->count > 1 || t[1].kind == T_STRING || t[1].kind == T_NUMBER;
}

static bool waw_at(const Token *t) { return prefix_at(t, WAW, FATHA); }
static bool lam_at(const Token *t) { return prefix_at(t, LAM, KASRA); }

/* يحذف الحرف المتصل من الكلمة الحالية، فتُقرأ وحدها. «للعدد» ← «العدد». */
static void strip_prefix(void) {
    if (tok->count == 1) { tok++; return; }
    if (tok->letters[0].cp == LAM && tok->letters[1].cp == LAM && tok->count > 3) {
        Letter *letters = allocate(sizeof(Letter) * (size_t)tok->count);
        memcpy(letters, tok->letters, sizeof(Letter) * (size_t)tok->count);
        letters[0] = (Letter){ALIF, 0};
        tok->letters = letters;
        return;
    }
    tok->letters++;
    tok->count--;
}

/* ---- التعريفات: البحث ---- */

static bool same_letters(const Token *a, const Token *b) {
    if (a->kind != T_WORD || b->kind != T_WORD || a->count != b->count) return false;
    for (int i = 0; i < a->count; i++)
        if (a->letters[i].cp != b->letters[i].cp) return false;
    return true;
}

/* يطابق الاسمَ المضاف، مجردًا أو بضمير؟ وتاء «قسمتِه» هي تاء «قسمة». */
static int annexed_name(const Symbol *s) {
    if (tok->kind != T_WORD) return 0;
    Name n = read_name(tok, false, false);
    if (same_name(&n, s)) return 1;
    Token stem;
    Suffix suffix = suffix_of(tok, &stem);
    if (!suffix) return 0;
    n = read_name(&stem, false, false);
    if (same_name(&n, s)) return (int)suffix + 1;
    if (n.letters[n.count - 1].cp == TA) {
        n.letters[n.count - 1].cp = TA_MARBUTA;
        if (same_name(&n, s)) return (int)suffix + 1;
    }
    return 0;
}

/* ---- الملفات المستعملة (التصميم ٤-٨) ---- */

/* أيرى الملف الذي فيه from ما عُرّف في ملف defined؟ */
static bool sees(const Token *from, const Token *defined) {
    return unit_sees(from->span.file->unit, defined->span.file->unit);
}

static bool any_unit; /* البحث في كل الملفات، لمنع تعريفين باسم واحد */

/* اسم الملف كما يُكتب في جملة الاستعمال: بلا مجلده إن كان في مجلد الملف الذي يستعمله. */
static const char *path_from(const Source *user, const Source *used) {
    const char *a = strrchr(user->path, '/'), *b = strrchr(used->path, '/');
    size_t da = a ? (size_t)(a - user->path) + 1 : 0, db = b ? (size_t)(b - used->path) + 1 : 0;
    return da == db && !strncmp(user->path, used->path, da) ? used->path + db : used->path;
}

/* استُدعي تعريف في ملف لم يستعمله هذا الملف: يُقال أين هو، وما الجملة التي تضيفه. */
static _Noreturn void unseen(const Token *at, const Definition *d) {
    const char *path = path_from(at->span.file, d->start->span.file);
    fail(at->span, MUHAL, "«%s» معرَّف في «%s»، ولم يستعمله هذا الملف. اكتبْ في أوله: يستعملُ هذا الملفُّ «%s».",
         symbol_text(d->head), path, path);
}

/* صفة معرَّفة: «زوجيًّا» و«زوجيةً» و«فرديٍّ». */
static Definition *adjective_at(const Token *t, bool *negated, bool *feminine, bool *alif) {
    if (t->kind != T_WORD || t->count < 2) return NULL;
    *alif = t->letters[t->count - 1].cp == ALIF && t->count > 2;
    Name n = read_name(t, false, *alif);
    *feminine = n.count > 1 && n.letters[n.count - 1].cp == TA_MARBUTA;
    if (*feminine) n.letters[--n.count - 1].marks &= (uint16_t)~VOWELS;
    for (Definition *d = definitions; d; d = d->next) {
        if (d->kind != D_ADJECTIVE) continue;
        if (same_name(&n, d->head)) *negated = false;
        else if (d->negation && same_name(&n, d->negation)) *negated = true;
        else continue;
        if (!any_unit && !sees(t, d->start)) unseen(t, d);
        return d;
    }
    return NULL;
}

/* ---- العبارات ---- */

static Expr *parse_primary(Case wanted);
static Expr *parse_expr(Case wanted);

/* معطى المضاف: الضمير المتصل به، أو ما يليه مجرورًا. */
static Expr *argument(int found, Case wanted, TypeVar *type) {
    Suffix s = (Suffix)(found - 1);
    Token stem;
    int count = s ? (suffix_of(tok, &stem), stem.count) : tok->count;
    Span at = tok->span;
    check_head(tok, count, wanted);
    if (s) check_pronoun(tok, count, wanted, s);
    tok++;
    if (s) return pronoun(s, type, at);
    Expr *e = parse_primary(JARR);
    if (type) require(e, type);
    return e;
}

static Expr *number_expr(int64_t value, Span span) {
    Expr *e = new_expr(E_NUMBER, &NUMBER, span);
    e->number = value;
    return e;
}

static Expr *binary(ExprKind kind, Expr *left, Expr *right, Span span) {
    Expr *e = new_expr(kind, &NUMBER, span);
    e->left = left;
    e->right = right;
    e->span.end = tok[-1].span.end;
    return e;
}

static bool verb_at(const Token *t, int skip, StmtKind *kind, bool *feminine);
static Procedure *procedure_at(const Token *t, int skip, bool any);

/* أتبدأ بعد الفاصلة جملة معطوفة لا عنصر آخر؟ */
static bool link_at(const Token *t) {
    StmtKind kind;
    bool feminine;
    return word_is(t, 0, "ثُمّ") || ((has_prefix(t, WAW) || has_prefix(t, FA)) && verb_at(t, 1, &kind, &feminine));
}

/* «قائمةً فيها: ثلاثةٌ، سبعةٌ، خمسةٌ» و«قائمةً خاليةً». */
static Expr *parse_list(Case wanted) {
    Span span = tok->span;
    check_ending(tok, wanted, INDEFINITE, false);
    tok++;
    TypeVar *element = new_type();
    Expr *e = new_expr(E_LIST, list_of(element), span);
    if (word_is(tok, 0, "خَالِيَة")) {
        check_ending(tok, wanted, INDEFINITE, false);
        tok++;
        return e;
    }
    tok++; /* فيها */
    if (tok->kind != T_COLON) unexpected("«:» وعناصر القائمة");
    tok++;
    Expr *items[1024];
    for (;;) {
        Expr *item = parse_expr(RAF);
        if (!unify(item->type, element))
            fail(item->span, MUHAL, "عناصر القائمة من نوع واحد، وهذا %s", type_name(item->type));
        if (e->item_count == 1024) fail(item->span, MUHAL, "القائمة أطول مما يُكتب في البرنامج");
        items[e->item_count++] = item;
        if (tok->kind != T_COMMA || link_at(tok + 1)) break;
        tok++;
    }
    e->items = allocate(sizeof *items * (size_t)e->item_count);
    memcpy(e->items, items, sizeof *items * (size_t)e->item_count);
    e->span.end = tok[-1].span.end;
    return e;
}

static Record *record_named(const Token *t, bool *alif) {
    if (t->kind != T_WORD || t->count < 2) return NULL;
    *alif = t->letters[t->count - 1].cp == ALIF && t->count > 2;
    Name n = read_name(t, false, *alif);
    for (Record *r = records; r; r = r->next)
        if (same_name(&n, r->name) && sees(t, r->start)) return r;
    return NULL;
}

/* «شخصًا اسمُه «زيد» وعمرُه ثلاثون». */
static Expr *parse_record(Record *r, Case wanted, bool alif) {
    Span span = tok->span;
    check_ending(tok, wanted, INDEFINITE, alif);
    tok++;
    Expr *e = new_expr(E_RECORD, r->type, span);
    e->record = r;
    e->item_count = r->count;
    e->items = allocate(sizeof(Expr *) * (size_t)r->count);
    for (int k = 0;; k++) {
        Token saved = *tok;
        if (k) {
            if (!waw_at(tok)) break;
            strip_prefix();
        }
        int field = -1, found = 0;
        for (int i = 0; i < r->count && field < 0; i++)
            if ((found = annexed_name(r->fields[i])) > 1) field = i;
        if (field < 0) {
            if (!k) unexpected("حقل بضميره، مثل «اسمُه»");
            *tok = saved;
            break;
        }
        if (e->items[field]) fail(tok->span, MUHAL, "«%.*s» ذُكر مرتين", WORD(tok));
        Token stem;
        suffix_of(tok, &stem);
        check_head(tok, stem.count, RAF);
        tok++;
        Expr *value = parse_expr(RAF);
        if (!unify(value->type, r->types[field]))
            fail(value->span, MUHAL, "«%s» %s، وهذا %s", symbol_text(r->fields[field]), type_name(r->types[field]), type_name(value->type));
        e->items[field] = value;
    }
    for (int i = 0; i < r->count; i++)
        if (!e->items[i]) fail(span, MUHAL, "لم يُذكر «%s» في «%s»", symbol_text(r->fields[i]), symbol_text(r->name));
    e->span.end = tok[-1].span.end;
    return e;
}

/* «اسمَ زيدٍ» و«طولُه»: حقل السجل. */
static Expr *parse_field(Case wanted) {
    for (Record *r = records; r; r = r->next)
        for (int i = 0; i < r->count && sees(tok, r->start); i++) {
            int found = annexed_name(r->fields[i]);
            if (!found) continue;
            if (found == 1 && (tok[1].kind != T_WORD || is_reserved(&tok[1]))) continue;
            Span span = tok->span;
            const Symbol *field = r->fields[i];
            Expr *of = argument(found, wanted, NULL);
            Record *target = r;
            int index = i;
            if (type_of(of->type) == TYPE_RECORD) {
                target = root(of->type)->record;
                index = -1;
                for (int j = 0; j < target->count; j++)
                    if (target->fields[j]->count == field->count &&
                        !memcmp(target->fields[j]->letters, field->letters, sizeof(Letter) * (size_t)field->count)) index = j;
                if (index < 0) fail(span, MUHAL, "ليس لـ«%s» «%s»", symbol_text(target->name), symbol_text(field));
            } else require(of, r->type);
            Expr *e = new_expr(E_FIELD, target->types[index], span);
            e->left = of;
            e->record = target;
            e->field = index;
            e->span.end = tok[-1].span.end;
            return e;
        }
    return NULL;
}

/* «سببُه» و«سببُ الصفحةِ»: نص الخطأ، بعد أن ثبت بـ«إن كان … خطأً». */
static Expr *parse_reason(int found, Case wanted) {
    Expr *e = new_expr(E_REASON, &TEXT, tok->span);
    Suffix s = (Suffix)(found - 1);
    if (s == THEIR) fail(tok->span, MUHAL, "«هما» اثنان، ولا يصلح هنا إلا واحد");
    if (s) {
        Token stem;
        suffix_of(tok, &stem);
        check_head(tok, stem.count, wanted);
        check_pronoun(tok, stem.count, wanted, s);
        Span at = tok->span;
        tok++;
        Symbol *found_symbol = NULL;
        Narrowed *n = narrowed;
        for (Symbol *c = symbols; c || n; c = c ? c->next : NULL) {
            if (!c) { c = n->as; n = n->next; }
            if (!c->fallible || c->fault != FAILED || !may_agree(c, s == HER)) continue;
            if (found_symbol) fail(at, MULBIS, "الضمير «%s» يحتمل «%s» و«%s»، فاكتب الاسم", pronoun_names[s], symbol_text(found_symbol), symbol_text(c));
            found_symbol = c;
        }
        if (!found_symbol)
            fail(at, MUHAL, "لا خطأ هنا يعود إليه الضمير «%s». «سببُه» يأتي في جواب «إن كان … خطأً»، مثل: "
                 "إن كان متوسطُ الأعدادِ خطأً فاكتبْ سببَه.", pronoun_names[s]);
        agree(found_symbol, s == HER);
        e->left = name_expr(found_symbol, at);
    } else {
        check_head(tok, tok->count, wanted);
        tok++;
        fallible_ok = true;
        Expr *of = parse_primary(JARR);
        if (of->kind != E_NAME || !of->name->fallible || of->name->fault != FAILED)
            fail(of->span, MUHAL, "لا سبب إلا للخطأ، ولم يثبت هنا أن «%s» خطأ. افحصه أولًا بـ«إن كان … خطأً»", plain_text(of->span));
        e->left = of;
    }
    e->span.end = tok[-1].span.end;
    return e;
}

static Expr *parse_builtin(Case wanted) {
    Span span = tok->span;
    int found;
    if ((found = annexed_at("سَبَب"))) return parse_reason(found, wanted);
    if ((found = annexed_at("سَالِب"))) {
        Expr *e = new_expr(E_NEGATE, &NUMBER, span);
        e->left = argument(found, wanted, &NUMBER);
        return e;
    }
    if ((word_is(tok + 1, 0, "حُرُوف") || word_is(tok + 1, 0, "عَنَاصِر")) && (found = annexed_at("عَدَد")) == 1) { /* «عددُ حروفِ الاسمِ» */
        check_head(tok, tok->count, wanted);
        tok++;
        check_head(tok, tok->count, JARR);
        tok++;
        Expr *e = new_expr(E_LETTERS, &NUMBER, span);
        if (word_is(tok - 1, 0, "عَنَاصِر")) { /* «عددُ عناصرِ القائمةِ» */
            e->kind = E_COUNT;
            e->left = parse_primary(JARR);
            require(e->left, list_of(new_type()));
            e->span.end = tok[-1].span.end;
            return e;
        }
        e->left = parse_primary(JARR);
        require(e->left, &TEXT);
        e->span.end = tok[-1].span.end;
        return e;
    }
    if ((found = annexed_at("بَاقِي"))) {
        bool division = false;
        if (found == 1) {
            tok++;
            division = annexed_at("قِسْمَة") || annexed_at("قِسْمَت");
            tok--;
        }
        if (!division) { /* «باقي القائمةِ»: ما بعد أولها */
            Expr *e = new_expr(E_REST, NULL, span);
            e->left = argument(found, wanted, list_of(new_type()));
            e->type = e->left->type;
            e->span.end = tok[-1].span.end;
            return e;
        }
        check_head(tok, tok->count, wanted);
        tok++;
        if (!(found = annexed_at("قِسْمَة")) && !(found = annexed_at("قِسْمَت"))) unexpected("«قسمة» بعد «باقي»");
        Expr *left = argument(found, JARR, &NUMBER);
        if (!word_is(tok, 0, "عَلَى")) unexpected("«على»");
        tok++;
        Expr *right = parse_primary(JARR);
        need_number(right);
        return binary(E_REMAINDER, left, right, span);
    }
    if (word_is(tok, 0, "مَا")) {
        tok++;
        bool before = (found = annexed_at("قَبْل")) != 0;
        if (!before && !(found = annexed_at("بَعْد"))) unexpected("«قبل» أو «بعد» بعد «ما»");
        Expr *of = argument(found, NASB, &NUMBER);
        return binary(before ? E_SUBTRACT : E_ADD, of, number_expr(1, span), span);
    }
    if (pair) {
        for (int i = 0; i < 2; i++) {
            if (!(found = annexed_at(i ? "ثَانِي" : "أَوَّل"))) continue;
            if (found == THEIR + 1 || (found == 1 && same_letters(tok + 1, pair->start + 1))) {
                Token stem;
                check_head(tok, found == 1 ? tok->count : (suffix_of(tok, &stem), stem.count), wanted);
                tok += found == 1 ? 2 : 1;
                return name_expr(pair->params[i], span);
            }
        }
    }
    if ((found = annexed_at("أَوَّل"))) { /* «أولُ القائمةِ» */
        TypeVar *element = new_type();
        Expr *e = new_expr(E_FIRST, element, span);
        e->left = argument(found, wanted, list_of(element));
        e->span.end = tok[-1].span.end;
        return e;
    }
    return NULL;
}

static Expr *call(Definition *d, Span span) {
    Expr *e = new_expr(E_CALL, d->type, span);
    e->definition = d;
    e->may_fail = d->fallible;
    return e;
}

/* المعطى الثاني بعد الواو: «أكبرُ الطولِ والعرضِ». */
static Expr *second_argument(Definition *d) {
    if (!waw_at(tok)) unexpected("«و» والمعطى الثاني");
    strip_prefix();
    Expr *e = parse_primary(JARR);
    require(e, d->params[1]->type);
    return e;
}

static Expr *parse_call(Case wanted) {
    Span span = tok->span;
    for (Definition *d = definitions; d; d = d->next) {
        if (d->kind != D_VALUE) continue;
        if (d->phrase) {
            int i = 0;
            for (; i < d->word_count; i++) {
                if (tok[i].kind != T_WORD || !starts_with_al(&tok[i])) break;
                Name n = name_of(&tok[i]);
                if (!same_name(&n, d->words[i])) break;
            }
            if (i < d->word_count || !lam_at(&tok[i])) continue;
            if (!sees(tok, d->start)) unseen(tok, d);
            for (i = 0; i < d->word_count; i++) check_ending(&tok[i], wanted, DEFINITE, false);
            tok += d->word_count;
            Expr *e = call(d, span);
            if (word_is(tok, 0, "لَه") || word_is(tok, 0, "لَهَا")) {
                Suffix s = tok->count == 2 ? HIS : HER;
                tok++;
                e->left = pronoun(s, d->params[0]->type, span);
            } else {
                strip_prefix();
                e->left = parse_primary(JARR);
                require(e->left, d->params[0]->type);
            }
            e->span.end = tok[-1].span.end;
            return e;
        }
        int found = annexed_name(d->head);
        if (!found) continue;
        if (!sees(tok, d->start)) unseen(tok, d);
        Expr *e = call(d, span);
        if (d->param_count == 2) {
            if (found == THEIR + 1) {
                if (!pair) fail(tok->span, MUHAL, "لا مثنى يعود إليه «هما» هنا");
                check_head(tok, tok->count - 3, wanted);
                tok++;
                e->left = name_expr(pair->params[0], span);
                e->right = name_expr(pair->params[1], span);
                unify(e->left->type, d->params[0]->type);
                unify(e->right->type, d->params[1]->type);
            } else {
                if (found != 1) fail(tok->span, MUHAL, "«%.*s» يأخذ معطيين", WORD(tok));
                e->left = argument(found, wanted, d->params[0]->type);
                e->right = second_argument(d);
            }
        } else e->left = argument(found, wanted, d->params[0]->type);
        e->span.end = tok[-1].span.end;
        return e;
    }
    return NULL;
}

static Expr *primary(Case wanted) {
    if (tok->kind == T_STRING) {
        Expr *e = new_expr(E_TEXT, &TEXT, tok->span);
        e->text = tok->string;
        e->text_len = tok->string_len;
        tok++;
        return e;
    }
    if (tok->kind == T_NUMBER) {
        Expr *e = number_expr(tok->number, tok->span);
        tok++;
        return e;
    }
    int64_t value;
    int words = read_number_words(tok, wanted, &value);
    if (words) {
        Expr *e = number_expr(value, tok->span);
        tok += words;
        e->span.end = tok[-1].span.end;
        return e;
    }
    if (word_is(tok, 0, "قَائِمَة") && (word_is(tok + 1, 0, "فِيهَا") || word_is(tok + 1, 0, "خَالِيَة")))
        return parse_list(wanted);
    bool alif;
    Record *r = record_named(tok, &alif);
    if (r && !starts_with_al(tok)) return parse_record(r, wanted, alif);
    Expr *e = parse_builtin(wanted);
    if (e) return e;
    if (word_is(tok, 0, "مَقْرُوءًا") || word_is(tok, 0, "مَقْرُوءَة"))
        fail(tok->span, MUHAL, "قراءة الملف أمر له أثر، فلا تكون إلا بعد «ليكن» مباشرة، مثل: "
             "ليكنِ النصُّ مقروءًا من الملفِّ «index.html».");
    if (annexed_at("نَاتِج") == 1 && procedure_at(tok + 1, 0, false))
        fail(tok->span, MUHAL, "الإجراء أمر له أثر، فلا يؤخذ ناتجه إلا بعد «ليكن» مباشرة، مثل: ليكنِ الناتجُ %.*s.", (int)(tok[1].span.end - tok->span.start), tok->span.file->text + tok->span.start);
    if (word_is(tok, 0, "خَطَأ"))
        fail(tok->span, MUHAL, "«خطأ» لا يكون إلا ناتجًا لتعريف، مثل: متوسطُ القائمةِ خطأٌ «القائمة خالية» إن كانت القائمةُ خاليةً، وإلا فهو …");
    require_name("عدد أو نص أو اسم");
    if ((e = parse_field(wanted))) return e;
    if ((e = parse_call(wanted))) return e;
    Span span = tok->span;
    e = name_expr(use_name(wanted), span);
    /* «العددُ نفسُه»: توكيد لا يغيّر القيمة. */
    int found = annexed_at("نَفْس");
    if (found == HIS + 1 || found == HER + 1) {
        if (!agree(e->name, found == HER + 1))
            fail(tok->span, QABIH, "«%.*s» لا توافق «%s» في التذكير والتأنيث", WORD(tok), symbol_text(e->name));
        check_head(tok, tok->count - (found == HER + 1 ? 2 : 1), wanted);
        tok++;
    }
    return e;
}

static Expr *parse_primary(Case wanted) {
    bool ok = fallible_ok;
    fallible_ok = false;
    return settle(primary(wanted), ok);
}

typedef struct {
    ExprKind kind;
    const char *masculine, *feminine;
    const char *after_masculine, *after_feminine; /* «إليه» و«إليها» */
    uint16_t after_vowel; /* حركة الهاء في المذكر */
    Case operand;
} Operation;

static const Operation operations[] = {
    {E_MULTIPLY, "مَضْرُوبًا", "مَضْرُوبَة", "فِي", "فِي", 0, JARR},
    {E_ADD, "مُضَافًا", "مُضَافَة", "إِلَيْه", "إِلَيْهَا", KASRA, RAF},
    {E_SUBTRACT, "مَطْرُوحًا", "مَطْرُوحَة", "مِنْه", "مِنْهَا", DAMMA, RAF},
    {E_JOIN, "مَوْصُولًا", "مَوْصُولَة", "بِه", "بِهَا", KASRA, RAF},
    {E_APPEND, "مُلْحَقًا", "مُلْحَقَة", "بِه", "بِهَا", KASRA, RAF},
};

static const Operation *operation_at(const Token *t, bool *feminine) {
    for (size_t i = 0; i < sizeof operations / sizeof *operations; i++) {
        *feminine = word_is(t, 0, operations[i].feminine);
        if (*feminine || word_is(t, 0, operations[i].masculine)) return &operations[i];
    }
    return NULL;
}

static Expr *parse_expr(Case wanted) {
    Expr *left = parse_primary(wanted);
    bool feminine, other;
    const Operation *op = operation_at(tok, &feminine);
    if (!op) return left;
    if (left->may_fail) unhandled(left);
    bool join = op->kind == E_JOIN, append = op->kind == E_APPEND;
    if (join) require(left, &TEXT);
    else if (append) require(left, list_of(new_type()));
    else need_number(left);
    /* الحال توافق صاحبها. والعدد المجرد يقبل الوجهين. */
    if (!expr_agrees(left, feminine)) {
        const Symbol *owner = left->kind == E_NAME ? left->name : left->definition->head;
        fail(tok->span, QABIH, "«%.*s» لا توافق «%s»، فقد أُعلن %s", WORD(tok), symbol_text(owner),
             owner->feminine ? "مؤنثًا" : "مذكرًا");
    }
    if (feminine) check_ending(tok, NASB, INDEFINITE, false);
    tok++;
    const char *after = feminine ? op->after_feminine : op->after_masculine;
    if (!word_is(tok, 0, after)) {
        static char wanted_word[64];
        snprintf(wanted_word, sizeof wanted_word, "«%s»", after);
        unexpected(wanted_word);
    }
    uint16_t vowel = tok->letters[tok->count - 1].marks & VOWELS;
    if (vowel && vowel != (feminine ? 0 : op->after_vowel) && vowel != SUKUN)
        fail(tok->span, QABIH, feminine || !op->after_vowel ? "«%.*s»: حركة آخرها غير صحيحة، والصحيح «%s» بلا حركة"
                               : op->after_vowel == KASRA ? "«%.*s»: حركة آخرها غير صحيحة، والصحيح «%sِ» بالكسر"
                                                          : "«%.*s»: حركة آخرها غير صحيحة، والصحيح «%sُ» بالضم", WORD(tok), after);
    tok++;
    Expr *right;
    int found = annexed_at("نَفْس");
    if (found == HIS + 1 || found == HER + 1) { /* «العددُ مضروبًا في نفسِه» */
        if (!expr_agrees(left, found == HER + 1))
            fail(tok->span, QABIH, "«%.*s» لا توافق صاحبها في التذكير والتأنيث", WORD(tok));
        int count = tok->count - (found == HER + 1 ? 2 : 1);
        check_head(tok, count, op->operand);
        check_pronoun(tok, count, op->operand, (Suffix)(found - 1));
        tok++;
        right = left;
    } else right = parse_primary(op->operand);
    /* يوصل النص بنص أو بعدد يُكتب بأرقامه. */
    if (join) {
        if (type_of(right->type) == TYPE_UNKNOWN) unify(right->type, &TEXT);
        if (type_of(right->type) != TYPE_TEXT && type_of(right->type) != TYPE_NUMBER)
            fail(right->span, MUHAL, "لا يوصل النص إلا بنص أو عدد، وهذا %s", type_name(right->type));
    } else if (append) {
        if (!unify(right->type, element_of(left->type)))
            fail(right->span, MUHAL, "عناصر القائمة من نوع واحد، وهذا %s", type_name(right->type));
    } else need_number(right);
    if (operation_at(tok, &other))
        fail(tok->span, MULBIS, "«%.*s» تحتمل أن تعود إلى العبارة كلها أو إلى آخرها، فسمِّ الناتج الأول بـ«ليكن» ثم احسب", WORD(tok));
    Expr *e = new_expr(op->kind, join ? &TEXT : append ? left->type : &NUMBER, left->span);
    e->span.end = tok[-1].span.end;
    e->left = left;
    e->right = right;
    return e;
}

/* ---- الشرط ---- */

static bool comparison_at(const Token *t, ExprKind *kind) {
    static const struct { const char *form; ExprKind kind; } words[] = {
        {"أَكْبَر", E_GREATER}, {"أَكْثَر", E_GREATER}, {"أَصْغَر", E_LESS}, {"أَقَلّ", E_LESS},
    };
    if (!word_is(t + 1, 0, "مِنْ")) return false;
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        if (word_is(t, 0, words[i].form)) { *kind = words[i].kind; return true; }
    return false;
}

static Expr *compare(ExprKind kind, Expr *left, Expr *right, Span span) {
    if (!unify(left->type, right->type))
        fail(right->span, MUHAL, "لا يُقارَن نص بعدد");
    if (type_of(left->type) == TYPE_LIST || type_of(left->type) == TYPE_RECORD)
        fail(right->span, MUHAL, "لا تُقارَن القوائم والسجلات بعد");
    Expr *e = new_expr(kind, &NUMBER, span);
    e->left = left;
    e->right = right;
    e->span.end = tok[-1].span.end;
    return e;
}

static Expr *adjective(Definition *d, bool negated, bool feminine, Expr *subject, Span span) {
    if (!expr_agrees(subject, feminine))
        fail(span, QABIH, "«%.*s» لا توافق ما وُصف بها في التذكير والتأنيث", WORD(tok - 1));
    require(subject, d->params[0]->type);
    Expr *e = new_expr(negated ? E_IS_NOT : E_IS, &NUMBER, span);
    e->definition = d;
    e->left = subject;
    return e;
}

/* «كان العددُ أكبرَ من صفرٍ» بعد «إن»، و«دام …» بعد «ما». */
static Expr *parse_condition(bool dama) {
    bool kanat = word_is(tok, 0, dama ? "دَامَت" : "كَانَت");
    if (!kanat && !word_is(tok, 0, dama ? "دَام" : "كَان")) unexpected(dama ? "«دام» بعد «ما»" : "«كان» بعد «إن»");
    check_ending(tok, NASB, ANNEXED, false); /* مبني على الفتح */
    Span span = tok->span;
    tok++;
    ExprKind kind;
    bool negated, feminine, alif;
    Expr *subject;
    /* «إن كان أكبرَ من صفرٍ»: اسم كان ضمير مستتر. */
    if (comparison_at(tok, &kind) || word_is(tok, 0, "غَيْر") || word_is(tok, 0, "خَالِيَة") || adjective_at(tok, &negated, &feminine, &alif))
        subject = pronoun(kanat ? HER : HIS, NULL, span);
    else {
        fallible_ok = !dama;
        subject = parse_expr(RAF);
        fallible_ok = false;
        if (kanat && !expr_agrees(subject, true))
            fail(span, QABIH, dama ? "«دامت» للمؤنث، وما بعدها مذكر، فاكتب «دام»" : "«كانت» للمؤنث، وما بعدها مذكر، فاكتب «كان»");
    }
    Span at = tok->span;
    if (word_is(tok, 0, "خَطَأ")) { /* «إن كان متوسطُ الأعدادِ خطأً» */
        if (dama) fail(tok->span, QABIH, "يُفحص الخطأ بـ«إن كان … خطأً»، لا بـ«ما دام»");
        check_ending(tok, NASB, INDEFINITE, false);
        tok++;
        if (!subject->may_fail) {
            const Symbol *n = subject->kind == E_NAME ? subject->name : NULL;
            if (n && n->fallible) /* ثبت قبل هذا أنه سليم */
                warn(subject->span, feminine_expr(subject) ? "ثبت قبل هذا أن «%s» ليست خطأً، فلا حاجة إلى فحصها مرة أخرى"
                                                           : "ثبت قبل هذا أن «%s» ليس خطأً، فلا حاجة إلى فحصه مرة أخرى", plain_text(subject->span));
            else warn(subject->span, "«%s» لا يكون خطأً أبدًا، فلا حاجة إلى الفحص", plain_text(subject->span));
        }
        Expr *e = new_expr(E_IS_ERROR, &NUMBER, at);
        e->left = subject;
        e->span.end = tok[-1].span.end;
        return e;
    }
    if (subject->may_fail) unhandled(subject);
    if (comparison_at(tok, &kind)) {
        check_ending(tok, NASB, ANNEXED, false);
        tok += 2;
        Expr *right = parse_primary(JARR);
        need_number(subject);
        need_number(right);
        return compare(kind, subject, right, at);
    }
    Definition *d;
    bool not = word_is(tok, 0, "غَيْر") && word_is(tok + 1, 0, "خَالِيَة");
    if (not || word_is(tok, 0, "خَالِيَة")) { /* «كانت القائمةُ خاليةً» */
        if (not) { check_ending(tok, NASB, ANNEXED, false); tok++; }
        check_ending(tok, not ? JARR : NASB, INDEFINITE, false);
        tok++;
        require(subject, list_of(new_type()));
        Expr *e = new_expr(E_EMPTY, &NUMBER, at);
        e->left = subject;
        e->number = not;
        return e;
    }
    if (word_is(tok, 0, "غَيْر")) {
        check_ending(tok, NASB, ANNEXED, false);
        tok++;
        if ((d = adjective_at(tok, &negated, &feminine, &alif))) {
            check_ending(tok, JARR, INDEFINITE, alif);
            tok++;
            return adjective(d, !negated, feminine, subject, at);
        }
        return compare(E_NOT_EQUAL, subject, parse_primary(JARR), at);
    }
    if ((d = adjective_at(tok, &negated, &feminine, &alif))) {
        check_ending(tok, NASB, INDEFINITE, alif);
        tok++;
        return adjective(d, negated, feminine, subject, at);
    }
    Expr *right = parse_primary(NASB);
    for (int i = 0; i < 2; i++)
        if (word_is(tok, 0, i ? "فَأَقَلّ" : "فَأَكْثَر")) { /* «تسعين فأكثرَ» */
            check_ending(tok, NASB, ANNEXED, false);
            tok++;
            need_number(subject);
            need_number(right);
            return compare(i ? E_AT_MOST : E_AT_LEAST, subject, right, at);
        }
    return compare(E_EQUAL, subject, right, at);
}

static bool if_at(const Token *t, int skip) {
    return word_is(t, skip, "إِنْ") || word_is(t, skip, "إِذَا");
}

/* «إن» أو «إذا» ثم الشرط. */
static Expr *parse_if(int skip) {
    if (word_is(tok, skip, "إِذَا"))
        warn(tok->span, "«إذا» لحدث منتظر، والفحص بـ«إن»");
    tok++;
    return parse_condition(false);
}

static bool else_at(const Token *t) { return word_is(t, 0, "وَإِلَّا"); }
static bool else_if_at(const Token *t) { return waw_at(t) && t->count > 1 && if_at(t, 1); }

/* «فهو» أو «فهي» بعد «وإلا»، توافق صاحبها. */
static bool skip_pronoun(Symbol *owner, int skip) {
    for (int i = 0; i < 2; i++)
        if (word_is(tok, skip, i ? "هِيَ" : "هُوَ")) {
            if (!agree(owner, i == 1))
                fail(tok->span, QABIH, "«%.*s» لا توافق «%s» في التذكير والتأنيث", WORD(tok), symbol_text(owner));
            tok++;
            return true;
        }
    return false;
}

/* ---- الأوامر ---- */

/* أهذه الكلمة فعل إجراء معرَّف؟ any: في كل الملفات، لمنع إجراءين باسم واحد. */
static Procedure *procedure_at(const Token *t, int skip, bool any) {
    if (t->kind != T_WORD) return NULL;
    for (Procedure *p = procedures; p; p = p->next) {
        if (t->count - skip != p->verb_count) continue;
        int i = 0;
        for (; i < p->verb_count; i++) {
            uint16_t marks = t->letters[skip + i].marks;
            if (i == p->verb_count - 1) marks &= (uint16_t)~VOWELS;
            if (t->letters[skip + i].cp != p->verb[i].cp || !marks_agree(marks, p->verb[i].marks)) break;
        }
        if (i < p->verb_count) continue;
        if (!any && !sees(t, p->start)) continue;
        return p;
    }
    return NULL;
}

/* أول الكلمة فعل من الأفعال المبنية؟ skip لتخطي واو العطف أو فائه. */
static bool verb_at(const Token *t, int skip, StmtKind *kind, bool *feminine) {
    static const struct { const char *form; StmtKind kind; bool feminine; } verbs[] = {
        {"اكْتُبْ", S_WRITE, false}, {"اكْتُبْه", S_WRITE, false}, {"اكْتُبْهَا", S_WRITE, false},
        {"ليَكُنْ", S_LET, false}, {"لتَكُنْ", S_LET, true},
        {"زِدْ", S_INCREASE, false}, {"أَنْقِصْ", S_DECREASE, false}, {"أَضِفْ", S_APPEND_FILE, false},
        {"أَرْجِعْ", S_RETURN, false}, {"أَرْسِلْ", S_SEND, false}, {"اسْتَقْبِلْ", S_SERVE, false},
    };
    for (size_t i = 0; i < sizeof verbs / sizeof *verbs; i++)
        if (word_is(t, skip, verbs[i].form)) {
            *kind = verbs[i].kind;
            *feminine = verbs[i].feminine;
            return true;
        }
    Procedure *p = procedure_at(t, skip, false);
    if (!p) return false;
    *kind = S_CALL;
    *feminine = false;
    verb_procedure = p;
    return true;
}

static Stmt *new_stmt(StmtKind kind, Span span) {
    Stmt *s = allocate(sizeof *s);
    s->kind = kind;
    s->span = span;
    return s;
}

static Symbol *declare(const Token *t, const Name *name, TypeVar *type, bool feminine_verb) {
    for (const Symbol *s = symbols; s; s = s->next) {
        if (same_name(name, s)) fail(t->span, MUHAL, "«%.*s» أُعلن من قبل", WORD(t));
        if (look_alike(name, s) && s->definite == name->definite) {
            bool only_marks = true;
            for (int i = 0; i < name->count; i++) only_marks &= name->letters[i].cp == s->letters[i].cp;
            if (!only_marks) fail(t->span, MULBIS, "«%.*s» يشبه «%s» المعلن من قبل، فاختر اسمًا أوضح", WORD(t), symbol_text(s));
        }
    }
    for (const Definition *d = definitions; d; d = d->next)
        if (!d->phrase && (same_name(name, d->head) || (d->negation && same_name(name, d->negation))))
            fail(t->span, MUHAL, "«%.*s» اسم تعريف في البرنامج", WORD(t));
    /* «ليكنْ حمزةُ» مذكر، أما «القيمة» فمؤنثة وإن ذُكّر فعلها. */
    Symbol *s = new_symbol(name, type, feminine_verb);
    s->feminine = feminine_verb || (name->definite && name->letters[name->count - 1].cp == TA_MARBUTA);
    s->next = symbols;
    symbols = s;
    return s;
}

/* «في الملفِّ «out.html»» و«إلى الملفِّ …» و«من الملفِّ …»: يعيد اسم الملف، وهو نص. */
static Expr *parse_file(const char *preposition) {
    if (!at_word(preposition)) {
        static char wanted[64];
        snprintf(wanted, sizeof wanted, "«%s الملفِّ» واسم الملف", !strcmp(preposition, "مِنْ") ? "من" : !strcmp(preposition, "إِلَى") ? "إلى" : "في");
        unexpected(wanted);
    }
    tok++;
    if (!at_word("المَلَفّ")) unexpected("«الملفِّ» واسمه، مثل «الملفِّ «index.html»»");
    check_ending(tok, JARR, DEFINITE, false);
    tok++;
    Expr *path = parse_primary(JARR);
    if (!unify(path->type, &TEXT))
        fail(path->span, MUHAL, "اسم الملف نص بين « و»، مثل «index.html»، وهذا %s", type_name(path->type));
    return path;
}

static const char *verb_text(const Procedure *p) { return spelling(p->verb, p->verb_count, false); }

/* معطيات الإجراء بعد فعله: «حيِّ «أحمد»» و«اجمعْ ٣ و٤». */
static void parse_arguments(const Procedure *p, Expr **first, Expr **second) {
    for (int i = 0; i < p->param_count; i++) {
        if (i) {
            if (!waw_at(tok)) unexpected("«و» والمعطى الثاني");
            strip_prefix();
        } else if (tok->kind == T_PERIOD || tok->kind == T_COMMA || tok->kind == T_END)
            fail(tok->span, MUHAL, "«%s» يأخذ %s، فاكتبه بعده", verb_text(p), p->param_count == 2 ? "معطيين بينهما الواو" : "معطى");
        Expr *e = parse_expr(NASB);
        if (!unify(e->type, p->params[i]->type))
            fail(e->span, MUHAL, "«%s» يأخذ %s، وهذا %s", symbol_text(p->params[i]), type_name(p->params[i]->type), type_name(e->type));
        *(i ? second : first) = e;
    }
}

static Stmt *parse_command(StmtKind kind, bool feminine) {
    Stmt *s = new_stmt(kind, tok->span);
    if (kind == S_CALL) { /* «حيِّ «أحمد»» */
        s->procedure = verb_procedure;
        tok++;
        parse_arguments(s->procedure, &s->value, &s->limit);
        return s;
    }
    if (kind == S_RETURN) { /* «أرجِعِ المجموعَ» */
        if (!current_procedure)
            fail(tok->span, MUHAL, "«أرجِعْ» لا تكون إلا في إجراء، مثل: إذا قيل اجمعِ العددَ والآخرَ فأرجِعِ العددَ مضافًا إليه الآخرُ.");
        check_jussive(tok);
        tok++;
        s->value = parse_expr(NASB);
        if (!unify(current_procedure->result, s->value->type))
            fail(s->value->span, MUHAL, "«أرجِعْ» في الإجراء الواحد بنوع واحد، وهذا %s", type_name(s->value->type));
        return s;
    }
    if (kind == S_SEND) { /* «أرسلْ «أهلًا» بالحالةِ ٤٠٤» */
        if (!current_page)
            fail(tok->span, MUHAL, "«أرسلْ» لا تكون إلا في جواب صفحة، مثل: إذا طُلبت الصفحةُ «/» فأرسلْ «أهلًا».");
        check_jussive(tok);
        tok++;
        s->value = parse_expr(NASB);
        Type t = type_of(s->value->type);
        if (t != TYPE_TEXT && t != TYPE_NUMBER)
            fail(s->value->span, MUHAL, "يُرسل النص أو العدد، وهذا %s", type_name(s->value->type));
        if (at_word("بِالحَالَة")) {
            check_ending(tok, JARR, DEFINITE, false);
            tok++;
            s->limit = parse_primary(JARR);
            if (s->limit->kind != E_NUMBER || s->limit->number < 100 || s->limit->number > 599)
                fail(s->limit->span, MUHAL, "حالة الرد عدد مكتوب بين ١٠٠ و٥٩٩، مثل «بالحالةِ ٤٠٤»");
        }
        return s;
    }
    if (kind == S_SERVE) { /* «استقبلِ الزوارَ على الخادمِ» */
        if (current_procedure || current_page)
            fail(tok->span, MUHAL, "«استقبلْ» لا تكون في إجراء ولا في صفحة، فاكتبها في البرنامج نفسه");
        check_jussive(tok);
        tok++;
        if (!at_word("الزُّوَّار")) unexpected("«الزوارَ»، مثل: استقبلِ الزوارَ على الخادمِ.");
        check_ending(tok, NASB, DEFINITE, false);
        tok++;
        if (!at_word("عَلَى")) unexpected("«على» والخادم، مثل: استقبلِ الزوارَ على الخادمِ.");
        tok++;
        s->value = parse_primary(JARR);
        if (!unify(s->value->type, &SERVER))
            fail(s->value->span, MUHAL, "يُستقبل الزوار على خادم، مثل «ليكنِ الخادمُ مفتوحًا على المنفذِ ٨٠٨٠.»، وهذا %s", type_name(s->value->type));
        return s;
    }
    Token stem;
    Suffix object = kind == S_WRITE ? suffix_of(tok, &stem) : NO_SUFFIX;
    if (object) { /* «اكتبْه»: المفعول ضمير متصل */
        Span at = tok->span;
        tok++;
        s->value = pronoun(object, &WRITABLE, at);
        if (at_word("فِي") && word_is(tok + 1, 0, "المَلَفّ")) s->file = parse_file("فِي");
        return s;
    }
    check_jussive(tok);
    tok++;
    if (kind == S_WRITE || kind == S_APPEND_FILE) {
        s->value = parse_expr(NASB);
        if (type_of(s->value->type) == TYPE_SERVER)
            fail(s->value->span, MUHAL, "الخادم لا يُكتب، فاكتبْ ما شئت عنه نصًّا");
        if (type_of(s->value->type) == TYPE_LIST || type_of(s->value->type) == TYPE_RECORD)
            fail(s->value->span, MUHAL, type_of(s->value->type) == TYPE_LIST ? "لا تُكتب القائمة كلها مرة واحدة بعدُ، فاكتب عناصرها واحدًا واحدًا" : "لا يُكتب السجل كله مرة واحدة بعدُ، فاكتب عناصره واحدًا واحدًا");
        if (kind == S_APPEND_FILE) s->file = parse_file("إِلَى");
        else if (at_word("فِي") && word_is(tok + 1, 0, "المَلَفّ")) s->file = parse_file("فِي");
        return s;
    }
    if (kind == S_LET) {
        require_name("اسم يُعلن");
        int64_t ignored;
        if (read_number_words(tok, RAF, &ignored)) fail(tok->span, QABIH, "«%.*s» عدد، ولا يصلح اسمًا", WORD(tok));
        const Token *named = tok;
        Name name = name_of(tok);
        const Letter *last = &tok->letters[tok->count - 1];
        if (tok->count > 2 && last->cp == ALIF && (last[-1].marks & TANWIN))
            fail(tok->span, QABIH, "«%.*s» منصوبة وموقعها الرفع. وإن كان الاسم مقصورًا كـ«عصًا» فعرّفه بـ«ال»", WORD(tok));
        if (last->marks & KASRATAN)
            fail(tok->span, QABIH, "«%.*s» مجرورة وموقعها الرفع. وإن كان الاسم منقوصًا كـ«قاضٍ» فعرّفه بـ«ال»", WORD(tok));
        bool dual = tok->count > 3 && last->cp == NUN && last[-1].cp == ALIF && (last->marks & KASRA);
        bool plural = tok->count > 3 && last->cp == NUN && last[-1].cp == WAW && (last->marks & FATHA);
        if (dual || plural) fail(tok->span, QABIH, "«%.*s»: المثنى والجمع السالم غير مدعومين اسمًا بعد", WORD(tok));
        check_ending(tok, RAF, name.definite ? DEFINITE : PROPER, false);
        tok++;
        bool read_masculine = word_is(tok, 0, "مَقْرُوءًا");
        if (read_masculine || word_is(tok, 0, "مَقْرُوءَة")) { /* «ليكنِ النصُّ مقروءًا من الملفِّ «…»» */
            bool her = feminine || (name.definite && name.letters[name.count - 1].cp == TA_MARBUTA);
            if (read_masculine == her)
                fail(tok->span, QABIH, "«%.*s» لا توافق «%.*s»، فاكتبْ «%s»", WORD(tok), WORD(named), her ? "مقروءةً" : "مقروءًا");
            Expr *e = new_expr(E_READ_FILE, &TEXT, tok->span);
            check_ending(tok, NASB, INDEFINITE, read_masculine);
            tok++;
            e->left = parse_file("مِنْ");
            e->may_fail = true;
            e->span.end = tok[-1].span.end;
            s->value = e;
        } else if (word_is(tok, 0, "مَفْتُوحًا") || word_is(tok, 0, "مَفْتُوحَة")) { /* «ليكنِ الخادمُ مفتوحًا على المنفذِ ٨٠٨٠» */
            bool masculine = word_is(tok, 0, "مَفْتُوحًا");
            bool her = feminine || (name.definite && name.letters[name.count - 1].cp == TA_MARBUTA);
            if (masculine == her)
                fail(tok->span, QABIH, "«%.*s» لا توافق «%.*s»، فاكتبْ «%s»", WORD(tok), WORD(named), her ? "مفتوحةً" : "مفتوحًا");
            Expr *e = new_expr(E_OPEN_SERVER, &SERVER, tok->span);
            check_ending(tok, NASB, INDEFINITE, masculine);
            tok++;
            if (!at_word("عَلَى")) unexpected("«على المنفذِ» ورقمه، مثل «مفتوحًا على المنفذِ ٨٠٨٠»");
            tok++;
            if (!at_word("المَنْفَذ")) unexpected("«المنفذِ» ورقمه، مثل «المنفذِ ٨٠٨٠»");
            check_ending(tok, JARR, DEFINITE, false);
            tok++;
            e->left = parse_primary(JARR);
            need_number(e->left);
            e->may_fail = true;
            e->span.end = tok[-1].span.end;
            s->value = e;
        } else if (annexed_at("نَاتِج") == 1 && procedure_at(tok + 1, 0, false)) { /* «ليكنِ الناتجُ ناتجَ اجمعْ ٣ و٤» */
            Expr *e = new_expr(E_PERFORM, NULL, tok->span);
            check_head(tok, tok->count, NASB);
            tok++;
            e->procedure = procedure_at(tok, 0, false);
            if (!e->procedure->result)
                fail(tok->span, MUHAL, "«%.*s» لا يُرجع شيئًا، فلا ناتج له. وإن أردت ناتجًا فاختم جسمه بـ«أرجِعْ …»", WORD(tok));
            e->type = e->procedure->result;
            tok++;
            parse_arguments(e->procedure, &e->left, &e->right);
            e->span.end = tok[-1].span.end;
            s->value = e;
        } else {
            fallible_ok = true;
            s->value = parse_expr(NASB);
            fallible_ok = false;
        }
        s->name = declare(named, &name, s->value->type, feminine);
        s->name->fallible = s->value->may_fail;
        s->name->fault = s->value->may_fail ? MAY_FAIL : SAFE;
        return s;
    }
    const Token *target = tok;
    s->name = use_name(NASB);
    if (s->name->fallible)
        fail(target->span, MUHAL, "«%.*s» قد يكون خطأً، فلا يُزاد ولا يُنقص", WORD(target));
    if (!unify(s->name->type, &NUMBER)) fail(target->span, MUHAL, "«%.*s» نص، ولا يُزاد ولا يُنقص إلا العدد", WORD(target));
    s->value = parse_expr(NASB);
    need_number(s->value);
    return s;
}

static Stmt *parse_clause(int skip) {
    StmtKind kind;
    bool feminine;
    if (verb_at(tok, skip, &kind, &feminine)) return parse_command(kind, feminine);
    if (if_at(tok, skip)) fail(tok->span, QABIH, "الشرط في أول الجملة وحده، فابدأ له جملة جديدة");
    if (skip == 0 && (tok->kind == T_STRING || tok->kind == T_NUMBER || (tok->kind == T_WORD && !is_reserved(tok)))) {
        /* «العددَ اكتبْ»: مفعول مقدَّم. */
        const Token *start = tok;
        bool has_verb = false;
        for (const Token *t = tok; t->kind == T_WORD || t->kind == T_STRING || t->kind == T_NUMBER; t++)
            if (verb_at(t, 0, &kind, &feminine)) { has_verb = true; break; }
        if (has_verb && kind == S_WRITE) {
            Expr *value = parse_expr(NASB);
            if (!verb_at(tok, 0, &kind, &feminine) || kind != S_WRITE) unexpected("«اكتبْ»");
            Stmt *s = new_stmt(S_WRITE, start->span);
            check_jussive(tok);
            tok++;
            s->value = value;
            return s;
        }
    }
    unexpected("فعل مثل «اكتبْ» أو «ليكنْ» أو «زِدْ» أو «أنقِصْ» أو «أضِفْ»");
}

static bool expr_uses(const Expr *e, const Symbol *s) {
    return e && (e->name == s || expr_uses(e->left, s) || expr_uses(e->right, s));
}

/* أيعتمد الأمر الثاني على اسم غيّره الأول، أو يغيّر اسمًا قرأه الأول؟ */
static bool depends(const Stmt *second, const Stmt *first) {
    return (first->name && (second->name == first->name || expr_uses(second->value, first->name)))
        || (second->name && expr_uses(first->value, second->name));
}

static Link parse_link(int *skip) {
    StmtKind kind;
    bool feminine;
    *skip = 0;
    if (at_word("ثُمّ")) {
        uint16_t vowel = tok->letters[tok->count - 1].marks & VOWELS;
        if (vowel && vowel != FATHA) fail(tok->span, QABIH, "«%.*s»: العاطفة هي «ثُمَّ» بفتح آخرها", WORD(tok));
        tok++;
        return LINK_THUMMA;
    }
    for (int i = 0; i < 2; i++)
        if (has_prefix(tok, i ? FA : WAW) && verb_at(tok, 1, &kind, &feminine)) {
            *skip = 1;
            return i ? LINK_FA : LINK_WAW;
        }
    return LINK_NONE;
}

/* أوامر مترابطة إلى النقطة، أو في جواب الشرط إلى «وإلا» أو «وإن». */
static Stmt *parse_commands(int skip, bool answer) {
    Stmt *first = NULL, **tail = &first;
    Link link = LINK_NONE;
    for (;;) {
        Span at = tok->span;
        Stmt *s = parse_clause(skip);
        if (link == LINK_WAW || link == LINK_FA) {
            bool dependent = false;
            for (const Stmt *p = first; p; p = p->next) dependent |= depends(s, p);
            if (link == LINK_WAW && dependent)
                warn(at, "الواو لا تدل على ترتيب، وهذا الأمر متعلق بما قبله، فالأدق «ثم»");
            if (link == LINK_FA && !dependent)
                warn(at, "الفاء تدل على تعلق الأمر بما قبله، ولا تعلق هنا، فالأدق «و» أو «ثم»");
        }
        *tail = s;
        tail = &s->next;
        if (tok->kind == T_PERIOD) {
            s->ends_sentence = true;
            tok++;
            return first;
        }
        bool comma = tok->kind == T_COMMA;
        if (comma) tok++;
        if (answer && (else_at(tok) || else_if_at(tok))) {
            s->ends_sentence = true;
            return first;
        }
        link = parse_link(&skip);
        if (link == LINK_NONE) {
            if (tok->kind == T_END) fail(tok->span, QABIH, "لم تُختم الجملة الأخيرة بنقطة");
            unexpected(comma ? "«و» أو «ثم» أو «ف» بعد الفاصلة" : "نقطة تختم الجملة، أو «ثم»،");
        }
    }
}

/* جواب الشرط مقرون بالفاء، وما أُعلن فيه لا يُرى بعده. */
static Stmt *parse_answer(void) {
    StmtKind kind;
    bool feminine;
    if (!has_prefix(tok, FA) || !verb_at(tok, 1, &kind, &feminine)) unexpected("جواب الشرط مقرونًا بالفاء، مثل «فاكتبْ»");
    Symbol *saved = symbols;
    Stmt *body = parse_commands(1, true);
    symbols = saved;
    return body;
}

/* «إن كان … فاكتبْ …، وإن كان … فاكتبْ …، وإلا فاكتبْ ….» */
static Stmt *parse_if_command(void) {
    Stmt *s = new_stmt(S_IF, tok->span);
    Branch **tail = &s->branches;
    Narrowed *saved = narrowed;
    Symbol *checked[64];
    int checks = 0;
    for (int skip = 0;; skip = 1) {
        Branch *b = allocate(sizeof *b);
        b->condition = parse_if(skip);
        Symbol *x = begin_check(b->condition);
        b->body = parse_answer();
        if (x) { /* ما بعد هذا الجواب لا يبلغه إلا السليم */
            x->fault = SAFE;
            if (checks < 64) checked[checks++] = x;
        }
        *tail = b;
        tail = &b->next;
        if (tok[-1].kind == T_PERIOD) break;
        if (else_at(tok)) {
            tok++;
            b = allocate(sizeof *b);
            b->body = parse_answer();
            *tail = b;
            if (tok[-1].kind != T_PERIOD) unexpected("نقطة بعد «وإلا» وجوابها");
            break;
        }
        if (!else_if_at(tok)) unexpected("«وإن» أو «وإلا»");
    }
    for (int i = 0; i < checks; i++) checked[i]->fault = MAY_FAIL; /* لا يبقى الفحص بعد جملته */
    narrowed = saved;
    s->ends_sentence = true;
    return s;
}

/* ---- التكرار ---- */

static bool for_at(const Token *t) { return word_is(t, 0, "لكُلّ"); }
static bool while_at(const Token *t) { return word_is(t, 0, "مَا") && (word_is(t + 1, 0, "دَام") || word_is(t + 1, 0, "دَامَت")); }

/* جسم التكرار بعد النقطتين إلى النقطة، وما أُعلن فيه لا يُرى بعده. */
static Stmt *parse_loop_body(Symbol *saved) {
    if (tok->kind != T_COLON) unexpected("«:» قبل جسم التكرار");
    tok++;
    if (if_at(tok, 0) || for_at(tok) || while_at(tok))
        fail(tok->span, QABIH, "الشرط والتكرار داخل التكرار غير مدعومين بعد");
    Stmt *body = parse_commands(0, false);
    symbols = saved;
    return body;
}

/* «لكلِّ عددٍ من واحدٍ إلى عشرةٍ: اكتبِ العددَ.» */
static Stmt *parse_for(void) {
    Stmt *s = new_stmt(S_FOR, tok->span);
    check_ending(tok, JARR, ANNEXED, false);
    tok++;
    require_name("اسم نكرة بعد «لكل»، مثل «عددٍ»");
    const Token *named = tok;
    Name name = name_of(tok);
    if (name.definite) fail(tok->span, QABIH, "«%.*s» معرفة، وبعد «لكل» نكرة تُدخل اسمًا جديدًا، مثل «عددٍ»", WORD(tok));
    check_ending(tok, JARR, INDEFINITE, false);
    tok++;
    if (at_word("فِي")) { /* «لكلِّ عددٍ في الأعدادِ» */
        tok++;
        s->value = parse_expr(JARR);
        require(s->value, list_of(new_type()));
        Symbol *saved = symbols;
        name.definite = true;
        s->name = declare(named, &name, element_of(s->value->type), false);
        s->body = parse_loop_body(saved);
        s->ends_sentence = true;
        return s;
    }
    if (!at_word("مِنْ")) unexpected("«من» وأول المدى، أو «في» وقائمة");
    tok++;
    s->value = parse_expr(JARR);
    need_number(s->value);
    if (!at_word("إِلَى")) unexpected("«إلى» وآخر المدى");
    tok++;
    s->limit = parse_expr(JARR);
    need_number(s->limit);
    Symbol *saved = symbols;
    name.definite = true; /* يُذكر بعدُ معرفةً: «العدد» */
    s->name = declare(named, &name, &NUMBER, false);
    s->body = parse_loop_body(saved);
    s->ends_sentence = true;
    return s;
}

/* «ما دام العدّادُ أكبرَ من صفرٍ: اكتبِ العدّادَ.» */
static Stmt *parse_while(void) {
    Stmt *s = new_stmt(S_WHILE, tok->span);
    tok++;
    s->value = parse_condition(true);
    s->body = parse_loop_body(symbols);
    s->ends_sentence = true;
    return s;
}

/* ---- التعريفات ---- */

static bool sentence_has(const Token *t, bool (*test)(const Token *)) {
    for (; t->kind != T_PERIOD && t->kind != T_END; t++)
        if (test(t)) return true;
    return false;
}

static bool is_definition_word(const Token *t) {
    return word_is(t, 0, "هُوَ") || word_is(t, 0, "هِيَ") || (has_prefix(t, FA) && (word_is(t, 1, "هُوَ") || word_is(t, 1, "هِيَ")))
        || if_at(t, 0);
}

static bool is_verb(const Token *t) {
    StmtKind kind;
    bool feminine;
    return verb_at(t, 0, &kind, &feminine) || ((has_prefix(t, WAW) || has_prefix(t, FA)) && verb_at(t, 1, &kind, &feminine));
}

/* أهي جملة اسمية تعرّف شيئًا؟ ما سبق فيها «هو» أو «إن» فعلًا فهي تعريف، وما خلا من الفعل كذلك. */
static bool declarative(const Token *t) {
    if (t->kind != T_WORD || is_reserved(t)) return false;
    const Procedure *p = procedure_at(t, 0, true);
    if (p && !sees(t, p->start)) { /* إجراء في ملف لم يُستعمل */
        const char *path = path_from(t->span.file, p->start->span.file);
        fail(t->span, MUHAL, "«%.*s» إجراء في «%s»، ولم يستعمله هذا الملف. اكتبْ في أوله: يستعملُ هذا الملفُّ «%s».", WORD(t), path, path);
    }
    for (; t->kind != T_PERIOD && t->kind != T_END; t++) {
        if (is_definition_word(t)) return true;
        if (is_verb(t)) return false;
    }
    return true;
}

static Symbol *param_symbol(const Token *t, int drop) {
    Name n = read_name(t, true, false);
    n.count -= drop;
    n.letters[n.count - 1].marks &= (uint16_t)~VOWELS;
    Symbol *s = new_symbol(&n, new_type(), false);
    s->open = !s->feminine;
    /* «مساحةُ المستطيلِ»: المعطى سجل إن سُمّي باسم نوعه. */
    Name plain = n;
    plain.definite = false;
    for (Record *r = records; r; r = r->next)
        if (same_name(&plain, r->name) && sees(t, r->start)) s->type = r->type;
    return s;
}

static Symbol *head_symbol(const Token *t, bool definite) {
    Name n = read_name(t, definite, false);
    Symbol *s = new_symbol(&n, NULL, false);
    s->open = !s->feminine;
    return s;
}

static bool is_their(const Token *t) {
    Token stem;
    return suffix_of(t, &stem) == THEIR && (word_is(&stem, 0, "أَوَّل") || word_is(&stem, 0, "ثَانِي"));
}

static const Token *dual_param = NULL;
static bool names_pair(const Token *t) {
    return (word_is(t, 0, "أَوَّل") || word_is(t, 0, "ثَانِي")) && same_letters(t + 1, dual_param);
}

static void check_new_definition(const Definition *d, const Token *at) {
    for (const Definition *o = definitions; o; o = o->next) {
        if (d->phrase != o->phrase || d->word_count != o->word_count) continue;
        bool clash = true;
        for (int i = 0; i < d->word_count; i++) {
            const Symbol *a = d->words[i], *b = o->words[i];
            Name n = {.count = a->count, .definite = a->definite};
            memcpy(n.letters, a->letters, sizeof(Letter) * (size_t)a->count);
            clash &= look_alike(&n, b) && a->definite == b->definite;
        }
        if (clash && o->start->span.file != at->span.file)
            fail(at->span, MULBIS, "«%.*s» عُرّف من قبل في «%s»، والاسم الواحد تعريف واحد في البرنامج كله، فغيّر أحدهما",
                 WORD(at), path_from(at->span.file, o->start->span.file));
        if (clash) fail(at->span, MUHAL, "«%.*s» عُرّف من قبل", WORD(at));
    }
}

static bool returns_error(const Token *t);

/* صدر التعريف: الاسم والمعطى. يُقرأ قبل الأجسام ليُستدعى التعريف قبل موضعه. */
static Definition *parse_head(void) {
    Definition *d = allocate(sizeof *d);
    d->start = tok;
    d->type = new_type();
    const Token *first = tok;
    bool definite = starts_with_al(tok) && !has_tanwin(tok);
    bool negated, feminine, alif;
    if (definite && tok[1].kind == T_WORD && !starts_with_al(&tok[1]) && !lam_at(&tok[1]) && if_at(&tok[2], 0)) {
        /* «العددُ زوجيٌّ إن …» */
        d->kind = D_ADJECTIVE;
        check_ending(tok, RAF, DEFINITE, false);
        d->params[0] = param_symbol(tok, 0);
        d->param_count = 1;
        tok++;
        any_unit = true;
        if (adjective_at(tok, &negated, &feminine, &alif)) fail(tok->span, MUHAL, "«%.*s» عُرّفت من قبل", WORD(tok));
        any_unit = false;
        check_ending(tok, RAF, INDEFINITE, false);
        Name n = read_name(tok, false, false);
        feminine = n.letters[n.count - 1].cp == TA_MARBUTA;
        if (feminine) n.letters[--n.count - 1].marks &= (uint16_t)~VOWELS;
        if (!agree(d->params[0], feminine))
            fail(tok->span, QABIH, "«%.*s» لا توافق «%s» في التذكير والتأنيث", WORD(tok), symbol_text(d->params[0]));
        d->head = new_symbol(&n, NULL, false);
        d->words[0] = d->head;
        d->word_count = 1;
        tok++;
        for (const Token *t = tok; t->kind != T_PERIOD && t->kind != T_END; t++) {
            if (!else_at(t)) continue;
            int skip = has_prefix(t + 1, FA) ? 1 : 0;
            const Token *word = t + 1 + (word_is(t + 1, skip, "هُوَ") || word_is(t + 1, skip, "هِيَ"));
            if (word->kind != T_WORD) break;
            Name m = read_name(word, false, false);
            if (m.letters[m.count - 1].cp == TA_MARBUTA) m.letters[--m.count - 1].marks &= (uint16_t)~VOWELS;
            d->negation = new_symbol(&m, NULL, false);
            break;
        }
    } else if (definite) {
        /* «القيمةُ المطلقةُ للعددِ» */
        d->kind = D_VALUE;
        d->phrase = true;
        while (tok->kind == T_WORD && starts_with_al(tok) && !lam_at(tok) && d->word_count < 4) {
            check_ending(tok, RAF, DEFINITE, false);
            d->words[d->word_count++] = head_symbol(tok, true);
            tok++;
        }
        if (!lam_at(tok)) unexpected("معطى باللام، مثل «للعددِ»");
        strip_prefix();
        if (!starts_with_al(tok)) unexpected("معطى معرّف بـ«ال»");
        check_ending(tok, JARR, DEFINITE, false);
        d->params[0] = param_symbol(tok, 0);
        d->param_count = 1;
        d->head = d->words[0];
        tok++;
    } else {
        /* «مربعُ العددِ» و«أكبرُ العددين» */
        d->kind = D_VALUE;
        require_name("اسم يُعرَّف");
        check_ending(tok, RAF, ANNEXED, false);
        d->head = head_symbol(tok, false);
        d->words[0] = d->head;
        d->word_count = 1;
        tok++;
        if (tok->kind != T_WORD || !starts_with_al(tok)) unexpected("معطى معرّف بـ«ال» بعد اسم التعريف");
        const Letter *l = tok->letters;
        int n = tok->count;
        dual_param = tok;
        bool dual = n > 5 && l[n - 1].cp == NUN && l[n - 2].cp == YA && (sentence_has(tok, is_their) || sentence_has(tok + 1, names_pair));
        if (dual) {
            uint16_t vowel = l[n - 1].marks & VOWELS;
            if (vowel && vowel != KASRA && !(vowel == SUKUN && (tok[1].kind == T_PERIOD)))
                fail(tok->span, QABIH, "«%.*s»: نون المثنى مكسورة", WORD(tok));
            d->params[0] = param_symbol(tok, 2);
            d->params[1] = param_symbol(tok, 2);
            d->param_count = 2;
        } else {
            check_ending(tok, JARR, DEFINITE, false);
            d->params[0] = param_symbol(tok, 0);
            d->param_count = 1;
        }
        tok++;
    }
    check_new_definition(d, first);
    d->body = tok;
    d->fallible = d->kind == D_VALUE && returns_error(tok);
    while (tok->kind != T_PERIOD && tok->kind != T_END) tok++;
    if (tok->kind == T_END) fail(tok->span, QABIH, "لم تُختم الجملة الأخيرة بنقطة");
    d->end = ++tok;
    d->id = ++definition_count;
    return d;
}

/* قيمة فرع من التعريف، ومنها «خطأٌ «…»»، و«خطأٌ» وحده ينقل خطأً فُحص في شرطه. */
static Expr *branch_value(const Definition *d, const Branch *b) {
    if (!word_is(tok, 0, "خَطَأ")) return parse_expr(RAF);
    if (!d->fallible) fail(tok->span, QABIH, "«خطأ» هنا لا يُفهم ناتجًا للتعريف، فاكتبه في أول القيمة: خطأٌ «…»");
    Expr *e = new_expr(E_ERROR, new_type(), tok->span);
    check_ending(tok, RAF, INDEFINITE, false);
    tok++;
    if (tok->kind != T_PERIOD && tok->kind != T_COMMA && !if_at(tok, 0)) {
        e->left = parse_expr(RAF);
        if (!unify(e->left->type, &TEXT))
            fail(e->left->span, MUHAL, "سبب الخطأ نص يقرؤه المستعمل، وهذا %s، مثل: خطأٌ «القائمة خالية»", type_name(e->left->type));
    } else {
        const Expr *c = b->condition;
        if (!c || c->kind != E_IS_ERROR || !c->left->may_fail)
            fail(e->span, MUHAL, "«خطأٌ» بلا سبب ينقل خطأً فُحص في شرطه، مثل «خطأٌ إن كان متوسطُها خطأً». "
                 "وإلا فاكتبْ سببه نصًّا، مثل: خطأٌ «القائمة خالية»");
        Expr *reason = new_expr(E_REASON, &TEXT, e->span);
        reason->left = name_expr(c->name ? c->name : c->left->name, e->span);
        e->left = reason;
    }
    e->span.end = tok[-1].span.end;
    return e;
}

/* أفي التعريف قيمة «خطأٌ»؟ تُعرف قبل الأجسام، لأن التعريف قد يُستدعى قبل موضعه. */
static bool returns_error(const Token *t) {
    for (const Token *start = t; t->kind != T_PERIOD && t->kind != T_END; t++) {
        if (t != start && !else_at(t - 1) && t[-1].kind != T_COMMA) continue;
        const Token *w = t;
        int skip = has_prefix(w, FA) || has_prefix(w, WAW) ? 1 : 0;
        if (word_is(w, skip, "هُوَ") || word_is(w, skip, "هِيَ")) { w++; skip = 0; }
        if (word_is(w, skip, "خَطَأ") || (skip && word_is(w, 0, "خَطَأ"))) return true;
    }
    return false;
}

static void parse_body(Definition *d) {
    in_definition = true;
    tok = (Token *)d->body;
    symbols = d->param_count == 1 ? d->params[0] : NULL;
    pair = d->param_count == 2 ? d : NULL;
    Branch **tail = &d->branches;
    if (d->kind == D_ADJECTIVE) {
        Branch *b = allocate(sizeof *b);
        b->condition = parse_if(0);
        d->branches = b;
        if (tok->kind == T_COMMA) tok++;
        if (else_at(tok)) {
            tok++;
            int skip = has_prefix(tok, FA) ? 1 : 0;
            if (!skip_pronoun(d->params[0], skip) && skip) strip_prefix();
            bool negated, feminine, alif;
            if (adjective_at(tok, &negated, &feminine, &alif) != d || !negated) unexpected("صفة مقابلة بعد «وإلا»");
            check_ending(tok, RAF, INDEFINITE, false);
            if (!agree(d->params[0], feminine))
                fail(tok->span, QABIH, "«%.*s» لا توافق «%s» في التذكير والتأنيث", WORD(tok), symbol_text(d->params[0]));
            tok++;
        }
        if (tok->kind != T_PERIOD) unexpected("نقطة تختم التعريف، أو «وإلا»");
        return;
    }
    if (tok->kind == T_PERIOD) unexpected("خبر للمبتدأ");
    bool otherwise = false;
    Narrowed *saved = narrowed;
    for (;;) {
        skip_pronoun(d->head, 0);
        Branch *b = allocate(sizeof *b);
        /* يُقرأ الشرط قبل القيمة التي تسبقه، فيُعرف في القيمة ما فحصه: «صفرٌ إن كان متوسطُها خطأً». */
        Token *value = tok, *condition = tok, *after = NULL;
        while (condition->kind != T_PERIOD && condition->kind != T_END && !else_at(condition) && !if_at(condition, 0))
            condition++;
        Symbol *x = NULL;
        if (if_at(condition, 0)) {
            tok = condition;
            b->condition = parse_if(0);
            x = begin_check(b->condition);
            after = tok;
            tok = value;
        }
        b->value = branch_value(d, b);
        if (after) {
            if (tok != condition) unexpected("«إن» وشرطها، أو نقطة");
            tok = after;
        }
        if (x) x->fault = SAFE; /* ما بعد هذه القيمة لا يبلغه إلا السليم */
        if (!unify(d->type, b->value->type)) fail(b->value->span, MUHAL, "نواتج التعريف مختلفة النوع: عدد ونص");
        *tail = b;
        tail = &b->next;
        if (tok->kind == T_COMMA) tok++;
        if (!b->condition) {
            if (tok->kind != T_PERIOD) unexpected("نقطة تختم التعريف");
            narrowed = saved;
            return;
        }
        if (tok->kind == T_PERIOD) {
            if (!otherwise) fail(tok->span, QABIH, "تعريف القيمة المشروط يحتاج إلى «وإلا» تبيّن قيمته في غير ذلك");
            narrowed = saved;
            return;
        }
        if (else_at(tok)) {
            tok++;
            otherwise = true;
            if (!has_prefix(tok, FA)) unexpected("«ف» بعد «وإلا»، مثل «فهو»");
            if (!skip_pronoun(d->head, 1)) strip_prefix();
            continue;
        }
        if (!waw_at(tok)) unexpected("«وإلا» أو «و» وقيمة أخرى");
        strip_prefix();
    }
}

/* ---- الإجراءات (التصميم ٤-٩) ---- */

static bool procedure_head_at(const Token *t) { return word_is(t, 0, "إِذَا") && word_is(t + 1, 0, "قِيل"); }

static bool is_return(const Token *t) { return word_is(t, 0, "أَرْجِعْ") || ((has_prefix(t, FA) || has_prefix(t, WAW)) && word_is(t, 1, "أَرْجِعْ")); }

/* «إذا قيل حيِّ الضيفَ فـ…»: الفعل والمعطيات. يُقرأ قبل كل شيء، فالفعل يُعرف أمرًا في كل الجمل. */
static Procedure *parse_procedure_head(void) {
    Procedure *p = allocate(sizeof *p);
    p->start = tok;
    tok += 2;
    StmtKind kind;
    bool feminine;
    if (verb_at(tok, 0, &kind, &feminine) && kind != S_CALL)
        fail(tok->span, MUHAL, "«%.*s» فعل في اللغة، فاختر للإجراء فعلًا آخر", WORD(tok));
    if (tok->kind != T_WORD || is_reserved(tok)) unexpected("فعل أمر يسمّي الإجراء بعد «إذا قيل»، مثل «حيِّ»");
    if (procedure_at(tok, 0, true)) fail(tok->span, MUHAL, "«%.*s» عُرّف إجراءً من قبل", WORD(tok));
    if (tok->count > MAX_WORD) fail(tok->span, QABIH, "الفعل أطول مما يُدعم");
    memcpy(p->verb, tok->letters, sizeof(Letter) * (size_t)tok->count);
    p->verb_count = tok->count;
    p->verb[p->verb_count - 1].marks &= (uint16_t)~VOWELS;
    tok++;
    while (tok->kind == T_WORD && !has_prefix(tok, FA) && p->param_count < 2) {
        if (p->param_count) {
            if (!waw_at(tok)) break;
            strip_prefix();
        }
        if (!starts_with_al(tok) || has_tanwin(tok)) unexpected("معطى معرّف بـ«ال»، مثل «الضيفَ»");
        check_ending(tok, NASB, DEFINITE, false);
        Name n = read_name(tok, true, false);
        if (p->param_count && same_name(&n, p->params[0])) fail(tok->span, MUHAL, "«%.*s» ذُكر مرتين", WORD(tok));
        p->params[p->param_count] = new_symbol(&n, new_type(), false);
        p->params[p->param_count]->open = !p->params[p->param_count]->feminine;
        p->param_count++;
        tok++;
    }
    if (!has_prefix(tok, FA)) unexpected("جسم الإجراء مقرونًا بالفاء، مثل «فاكتبْ»");
    p->body_start = tok;
    for (const Token *t = tok; t->kind != T_PERIOD && t->kind != T_END; t++)
        if (is_return(t)) p->result = new_type();
    while (tok->kind != T_PERIOD && tok->kind != T_END) tok++;
    if (tok->kind == T_END) fail(tok->span, QABIH, "لم تُختم الجملة الأخيرة بنقطة");
    p->end = ++tok;
    p->id = ++procedure_count;
    return p;
}

static void collect_locals(Procedure *p) {
    int n = p->param_count;
    for (const Stmt *s = p->body; s; s = s->next) n += s->kind == S_LET;
    p->locals = allocate(sizeof(Symbol *) * (size_t)(n ? n : 1));
    for (int i = 0; i < p->param_count; i++) p->locals[p->local_count++] = p->params[i];
    for (const Stmt *s = p->body; s; s = s->next)
        if (s->kind == S_LET) p->locals[p->local_count++] = s->name;
}

/* الجسم جملة واحدة، ولا يرى إلا معطياته وما أُعلن فيه. */
static void parse_procedure_body(Procedure *p) {
    tok = (Token *)p->body_start;
    symbols = NULL;
    for (int i = 0; i < p->param_count; i++) {
        p->params[i]->next = symbols;
        symbols = p->params[i];
    }
    current_procedure = p;
    p->body = parse_commands(1, false);
    current_procedure = NULL;
    for (Stmt *s = p->body; s; s = s->next) {
        s->ends_sentence = false; /* ما يكتبه جزء من سطر من استدعاه */
        if (s->kind == S_RETURN && s->next)
            fail(s->span, QABIH, "«أرجِعْ» آخر أمر في الإجراء، فانقلها إلى آخره");
    }
    collect_locals(p);
    symbols = NULL;
}

/* ---- الصفحات: «إذا طُلبت الصفحةُ «/» فأرسلْ …» ---- */

static bool page_head_at(const Token *t) { return word_is(t, 0, "إِذَا") && word_is(t + 1, 0, "طُلِبَت"); }

static Procedure *parse_page_head(void) {
    Procedure *p = allocate(sizeof *p);
    p->start = tok;
    tok += 2;
    if (!at_word("الصَّفْحَة")) unexpected("«الصفحةُ» ومسارها، مثل: إذا طُلبت الصفحةُ «/» فأرسلْ «أهلًا».");
    check_ending(tok, RAF, DEFINITE, false);
    tok++;
    if (tok->kind != T_STRING) unexpected("مسار الصفحة بين « و»، مثل «/» أو «/عن»");
    const char *path = tok->string;
    size_t len = tok->string_len;
    if (!len || path[0] != '/')
        fail(tok->span, MUHAL, "مسار الصفحة يبدأ بـ«/»، مثل «/عن»");
    for (size_t i = 0; i < len; i++)
        if (path[i] == '?' || path[i] == '#' || path[i] == ' ' || path[i] == ':' || path[i] == '*' || path[i] == '%' || !path[i])
            fail(tok->span, MUHAL, "مسار الصفحة لا يحوي «%c»، فاكتبه كما يظهر في العنوان، مثل «/مقالات/الأولى»", path[i] ? path[i] : '0');
    for (const Procedure *q = pages; q; q = q->next)
        if (q->page_len == len && !memcmp(q->page, path, len))
            fail(tok->span, MUHAL, "الصفحة «%.*s» عُرّفت من قبل", (int)len, path);
    if (tok->span.file->unit != main_unit)
        fail(tok->span, MUHAL, "الصفحات تُعرّف في الملف الذي يُشغَّل، لا في ملف مستعمَل");
    p->page = path;
    p->page_len = len;
    tok++;
    if (!has_prefix(tok, FA)) unexpected("جواب الصفحة مقرونًا بالفاء، مثل «فأرسلْ»");
    p->body_start = tok;
    while (tok->kind != T_PERIOD && tok->kind != T_END) tok++;
    if (tok->kind == T_END) fail(tok->span, QABIH, "لم تُختم الجملة الأخيرة بنقطة");
    p->end = ++tok;
    p->id = ++page_count;
    return p;
}

/* الجواب جملة واحدة كجسم الإجراء، ولا يرى أسماء البرنامج: الزوار يُخدمون معًا. */
static void parse_page_body(Procedure *p) {
    tok = (Token *)p->body_start;
    symbols = NULL;
    current_page = p;
    p->body = parse_commands(1, false);
    current_page = NULL;
    for (Stmt *s = p->body; s; s = s->next) s->ends_sentence = s->next == NULL;
    collect_locals(p);
    symbols = NULL;
}

/* أسماء نكرة بينها الواو إلى النقطة: «اسمٌ وعمرٌ.» */
static bool fields_follow(const Token *t) {
    for (bool first = true;; first = false, t++) {
        if (t->kind != T_WORD || is_reserved(t) || (starts_with_al(t) && !has_tanwin(t))) return false;
        if (!first && !waw_at(t)) return false;
        if (t[1].kind == T_PERIOD) return true;
    }
}

/* «للشخصِ اسمٌ وعمرٌ.» */
static bool record_decl_at(const Token *t) {
    StmtKind kind;
    bool feminine;
    return lam_at(t) && t->count > 3 && t->letters[1].cp == LAM && !verb_at(t, 0, &kind, &feminine)
        && declarative(t) && fields_follow(t + 1);
}

static Record *parse_record_decl(void) {
    Record *r = allocate(sizeof *r);
    r->start = tok;
    strip_prefix();
    check_ending(tok, JARR, DEFINITE, false);
    Name n = name_of(tok);
    n.definite = false;
    r->name = new_symbol(&n, NULL, false);
    tok++;
    r->type = new_type();
    r->type->type = TYPE_RECORD;
    r->type->record = r;
    for (;;) {
        if (r->count) {
            if (!waw_at(tok)) break;
            strip_prefix();
        }
        require_name("حقل نكرة، مثل «اسمٌ»");
        if (r->count == MAX_FIELDS) fail(tok->span, MUHAL, "حقول السجل أكثر مما يُدعم");
        Name f = read_name(tok, false, false);
        for (int i = 0; i < r->count; i++)
            if (same_name(&f, r->fields[i])) fail(tok->span, MUHAL, "«%.*s» ذُكر مرتين", WORD(tok));
        check_ending(tok, RAF, INDEFINITE, false);
        r->fields[r->count] = new_symbol(&f, NULL, false);
        r->types[r->count++] = new_type();
        tok++;
    }
    if (tok->kind != T_PERIOD) unexpected("نقطة تختم جملة السجل، أو «و» وحقل آخر");
    tok++;
    r->end = tok;
    return r;
}

Program *parse(Token *tokens) {
    /* يبدأ كل برنامج نظيفًا، فقد يشغّل المستضيف برامج كثيرة واحدًا بعد آخر. */
    symbols = NULL;
    definitions = NULL;
    pair = NULL;
    narrowed = NULL;
    fallible_ok = in_definition = by_pronoun = false;
    dual_param = NULL;
    records = NULL;
    procedures = current_procedure = NULL;
    procedure_count = 0;
    pages = current_page = NULL;
    page_count = 0;
    Record **record_tail = &records;
    Program *program = allocate(sizeof *program);
    Definition **tail = &program->definitions;
    /* الإجراءات أولًا، لأن أفعالها تفرّق الأمر من التعريف في كل جملة. */
    Procedure **procedure_tail = &program->procedures, **page_tail = &program->pages;
    for (tok = tokens; tok->kind != T_END;) {
        if (page_head_at(tok)) {
            *page_tail = parse_page_head();
            if (!pages) pages = *page_tail;
            page_tail = &(*page_tail)->next;
            continue;
        }
        if (procedure_head_at(tok)) {
            *procedure_tail = parse_procedure_head();
            if (!procedures) procedures = *procedure_tail;
            procedure_tail = &(*procedure_tail)->next;
            continue;
        }
        while (tok->kind != T_PERIOD && tok->kind != T_END) tok++;
        if (tok->kind == T_PERIOD) tok++;
    }
    const Procedure *next_procedure = program->procedures, *next_page = program->pages;
    for (tok = tokens; tok->kind != T_END;) {
        if (next_page && tok == next_page->start) {
            tok = (Token *)next_page->end;
            next_page = next_page->next;
            continue;
        }
        if (next_procedure && tok == next_procedure->start) {
            tok = (Token *)next_procedure->end;
            next_procedure = next_procedure->next;
            continue;
        }
        if (word_is(tok, 0, "يَسْتَعْمِل")) { /* «يستعملُ هذا الملفُّ «…».»: حلّها load_program */
            if (!units_loaded) fail(tok->span, MUHAL, "لا يُستعمل ملف آخر في التشغيل من نص، فشغّل البرنامج من ملف");
            while (tok->kind != T_PERIOD && tok->kind != T_END) tok++;
            if (tok->kind == T_PERIOD) tok++;
            continue;
        }
        if (record_decl_at(tok)) {
            *record_tail = parse_record_decl();
            record_tail = &(*record_tail)->next;
            continue;
        }
        if (declarative(tok)) {
            Definition *d = parse_head();
            *tail = d;
            tail = &d->next;
            definitions = program->definitions;
            continue;
        }
        while (tok->kind != T_PERIOD && tok->kind != T_END) tok++;
        if (tok->kind == T_PERIOD) tok++;
    }
    for (Definition *d = program->definitions; d; d = d->next) parse_body(d);
    in_definition = false;
    for (Procedure *p = program->procedures; p; p = p->next) parse_procedure_body(p);
    for (Procedure *p = program->pages; p; p = p->next) parse_page_body(p);
    next_procedure = program->procedures;
    next_page = program->pages;
    symbols = NULL;
    pair = NULL;
    tok = tokens;
    Stmt **commands = &program->commands;
    const Definition *next = program->definitions;
    while (tok->kind != T_END) {
        if (next_page && tok == next_page->start) {
            tok = (Token *)next_page->end;
            next_page = next_page->next;
            continue;
        }
        if (next_procedure && tok == next_procedure->start) {
            tok = (Token *)next_procedure->end;
            next_procedure = next_procedure->next;
            continue;
        }
        if (next && tok == next->start) {
            tok = (Token *)next->end;
            next = next->next;
            continue;
        }
        const Record *r = records;
        while (r && r->start != tok) r = r->next;
        if (r) { tok = (Token *)r->end; continue; }
        if (word_is(tok, 0, "يَسْتَعْمِل")) {
            while (tok->kind != T_PERIOD) tok++;
            tok++;
            continue;
        }
        if (tok->span.file->unit != main_unit)
            fail(tok->span, MUHAL, "«%s» ملف مستعمَل، فلا أوامر فيه: الاستعمال خبر لا أثر له. "
                 "انقل هذا الأمر إلى الملف الذي يُشغَّل", strrchr(tok->span.file->path, '/') ? strrchr(tok->span.file->path, '/') + 1 : tok->span.file->path);
        Stmt *s = if_at(tok, 0) ? parse_if_command() : for_at(tok) ? parse_for()
            : while_at(tok) ? parse_while() : parse_commands(0, false);
        *commands = s;
        while (s->next) s = s->next;
        commands = &s->next;
    }
    return program;
}

/* ---- عرض الشجرة ---- */

static void print_expr(FILE *out, const Expr *e);

static void print_definition_name(FILE *out, const Definition *d) {
    for (int i = 0; i < d->word_count; i++) fprintf(out, "%s%s", i ? " " : "", symbol_text(d->words[i]));
}

static void print_expr(FILE *out, const Expr *e) {
    static const char *const names[] = {
        [E_MULTIPLY] = "ضرب", [E_ADD] = "جمع", [E_SUBTRACT] = "طرح", [E_REMAINDER] = "باقي", [E_NEGATE] = "سالب", [E_JOIN] = "وصل", [E_LETTERS] = "عدد حروف",
        [E_FIRST] = "أول", [E_REST] = "باقي", [E_APPEND] = "ألحق", [E_COUNT] = "عدد عناصر",
        [E_GREATER] = "أكبر", [E_LESS] = "أصغر", [E_AT_LEAST] = "لا يقل", [E_AT_MOST] = "لا يزيد",
        [E_EQUAL] = "يساوي", [E_NOT_EQUAL] = "لا يساوي", [E_IS_NOT] = "ليس",
        [E_ERROR] = "خطأ", [E_REASON] = "سبب", [E_READ_FILE] = "اقرأ", [E_PERFORM] = "ناتج", [E_OPEN_SERVER] = "افتح",
    };
    switch (e->kind) {
    case E_NUMBER: fprintf(out, "%lld", (long long)e->number); return;
    case E_TEXT: fputs("«", out); fwrite(e->text, 1, e->text_len, out); fputs("»", out); return;
    case E_NAME: fprintf(out, "%s#%d", symbol_text(e->name), e->name->id); return;
    case E_CALL: case E_IS:
        fputc('(', out);
        print_definition_name(out, e->definition);
        break;
    case E_LIST: case E_RECORD:
        fputs(e->kind == E_LIST ? "(قائمة" : "(سجل ", out);
        if (e->kind == E_RECORD) fputs(symbol_text(e->record->name), out);
        for (int i = 0; i < e->item_count; i++) { fputc(' ', out); print_expr(out, e->items[i]); }
        fputc(')', out);
        return;
    case E_FIELD: fprintf(out, "(%s", symbol_text(e->record->fields[e->field])); break;
    case E_EMPTY: fputs(e->number ? "(غير خالية" : "(خالية", out); break;
    case E_PERFORM: fprintf(out, "(ناتج %s", verb_text(e->procedure)); break;
    case E_IS_ERROR:
        fputs("(خطأ؟", out);
        if (e->name) fprintf(out, " %s#%d", symbol_text(e->name), e->name->id);
        break;
    case E_IS_NOT:
        fprintf(out, "(%s ", names[e->kind]);
        print_definition_name(out, e->definition);
        break;
    default: fprintf(out, "(%s", names[e->kind]);
    }
    if (e->left) { fputc(' ', out); print_expr(out, e->left); }
    if (e->right) { fputc(' ', out); print_expr(out, e->right); }
    fputc(')', out);
}

static void print_commands(FILE *out, const Stmt *s, int depth) {
    static const char *const names[] = {"اكتب", "أعلن", "زد", "أنقص", [S_APPEND_FILE] = "أضف", [S_RETURN] = "أرجع", [S_SEND] = "أرسل", [S_SERVE] = "استقبل"};
    for (; s; s = s->next) {
        for (int i = 0; i < depth; i++) fputs("  ", out);
        if (s->kind == S_IF) {
            fputs("(شرط\n", out);
            for (const Branch *b = s->branches; b; b = b->next) {
                for (int i = 0; i <= depth; i++) fputs("  ", out);
                if (b->condition) {
                    fputs("(إن ", out);
                    print_expr(out, b->condition);
                } else fputs("(وإلا", out);
                fputc('\n', out);
                print_commands(out, b->body, depth + 2);
            }
            for (int i = 0; i < depth; i++) fputs("  ", out);
            fputs(").\n", out);
            continue;
        }
        if (s->kind == S_FOR || s->kind == S_WHILE) {
            if (s->kind == S_FOR) {
                fprintf(out, "(لكل %s#%d %s", symbol_text(s->name), s->name->id, s->limit ? "" : "في ");
                print_expr(out, s->value);
                if (s->limit) { fputc(' ', out); print_expr(out, s->limit); }
            } else {
                fputs("(ما دام ", out);
                print_expr(out, s->value);
            }
            fputc('\n', out);
            print_commands(out, s->body, depth + 1);
            for (int i = 0; i < depth; i++) fputs("  ", out);
            fputs(").\n", out);
            continue;
        }
        if (s->kind == S_CALL) {
            fprintf(out, "(%s", verb_text(s->procedure));
            if (s->value) { fputc(' ', out); print_expr(out, s->value); }
            if (s->limit) { fputc(' ', out); print_expr(out, s->limit); }
            fputs(s->ends_sentence ? ").\n" : ")\n", out);
            continue;
        }
        fprintf(out, "(%s ", names[s->kind]);
        if (s->file) {
            fputs(s->kind == S_APPEND_FILE ? "إلى " : "في ", out);
            print_expr(out, s->file);
            fputc(' ', out);
        }
        if (s->name) fprintf(out, "%s#%d ", symbol_text(s->name), s->name->id);
        print_expr(out, s->value);
        if (s->kind == S_SEND && s->limit) { fputc(' ', out); print_expr(out, s->limit); }
        fputs(s->ends_sentence ? ").\n" : ")\n", out);
    }
}

void print_tree(FILE *out, const Program *program) {
    for (const Procedure *p = program->procedures; p; p = p->next) {
        fprintf(out, "(إجراء %s (", verb_text(p));
        for (int i = 0; i < p->param_count; i++)
            fprintf(out, "%s%s#%d", i ? " " : "", symbol_text(p->params[i]), p->params[i]->id);
        fputs(")\n", out);
        print_commands(out, p->body, 1);
        fputs(").\n", out);
    }
    for (const Procedure *p = program->pages; p; p = p->next) {
        fputs("(صفحة «", out);
        fwrite(p->page, 1, p->page_len, out);
        fputs("»\n", out);
        print_commands(out, p->body, 1);
        fputs(").\n", out);
    }
    for (const Definition *d = program->definitions; d; d = d->next) {
        fputs(d->kind == D_ADJECTIVE ? "(صفة " : "(عرّف ", out);
        print_definition_name(out, d);
        if (d->negation) fprintf(out, "/%s", symbol_text(d->negation));
        fputs(" (", out);
        for (int i = 0; i < d->param_count; i++)
            fprintf(out, "%s%s#%d", i ? " " : "", symbol_text(d->params[i]), d->params[i]->id);
        fputs(")", out);
        for (const Branch *b = d->branches; b; b = b->next) {
            fputs("\n  ", out);
            if (d->kind == D_ADJECTIVE) { print_expr(out, b->condition); continue; }
            if (b->condition) {
                fputs("(إن ", out);
                print_expr(out, b->condition);
                fputc(' ', out);
            } else if (b != d->branches) fputs("(وإلا ", out);
            print_expr(out, b->value);
            if (b->condition || b != d->branches) fputc(')', out);
        }
        fputs(").\n", out);
    }
    print_commands(out, program->commands, 0);
}
