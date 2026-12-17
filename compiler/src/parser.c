/* النحو: من الكلمات إلى شجرة الإسناد، مع فحص الأسماء والأنواع. */
#include "yasin.h"

#include <string.h>

enum { ALIF = 0x627, LAM = 0x644, WAW = 0x648, FA = 0x641, TA_MARBUTA = 0x629, NUN = 0x646 };

typedef enum { LINK_NONE, LINK_WAW, LINK_FA, LINK_THUMMA } Link;

static const Token *tok;
static Symbol *symbols;
static int symbol_count;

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
        "مضروبا", "مضروبة", "مضافا", "مضافة", "مطروحا", "مطروحة",
        "إن", "إذا", "وإلا", "إلا", "كان", "كانت", "لكل", "ما", "دام", "من", "إلى", "هو", "هي", "أو", "غير", "لا",
        "اسأل", "مقسوما", "مقسومة", "باقي",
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
        fail(tok->span, MUHAL, "لم يُذكر «%.*s» قبل هذا", WORD(tok));
    }
    check_ending(tok, wanted, s->definite && !has_tanwin(tok) ? DEFINITE : PROPER, alif);
    tok++;
    return s;
}

static Symbol *declare(const Token *t, const Name *name, Type type, bool feminine_verb) {
    for (const Symbol *s = symbols; s; s = s->next) {
        if (same_name(name, s)) fail(t->span, MUHAL, "«%.*s» أُعلن من قبل", WORD(t));
        if (look_alike(name, s) && s->definite == name->definite) {
            bool only_marks = true;
            for (int i = 0; i < name->count; i++) only_marks &= name->letters[i].cp == s->letters[i].cp;
            if (!only_marks) fail(t->span, MULBIS, "«%.*s» يشبه «%s» المعلن من قبل، فاختر اسمًا أوضح", WORD(t), symbol_text(s));
        }
    }
    Symbol *s = allocate(sizeof *s);
    s->count = name->count;
    s->letters = allocate(sizeof(Letter) * (size_t)name->count);
    memcpy(s->letters, name->letters, sizeof(Letter) * (size_t)name->count);
    s->definite = name->definite;
    /* «ليكنْ حمزةُ» مذكر، أما «القيمة» فمؤنثة وإن ذُكّر فعلها. */
    s->feminine = feminine_verb || (name->definite && name->letters[name->count - 1].cp == TA_MARBUTA);
    s->type = type;
    s->id = ++symbol_count;
    s->next = symbols;
    symbols = s;
    return s;
}

/* ---- العبارات ---- */

static Expr *new_expr(ExprKind kind, Type type, Span span) {
    Expr *e = allocate(sizeof *e);
    e->kind = kind;
    e->type = type;
    e->span = span;
    return e;
}

static Expr *parse_primary(Case wanted) {
    if (tok->kind == T_STRING) {
        Expr *e = new_expr(E_TEXT, TYPE_TEXT, tok->span);
        e->text = tok->string;
        e->text_len = tok->string_len;
        tok++;
        return e;
    }
    if (tok->kind == T_NUMBER) {
        Expr *e = new_expr(E_NUMBER, TYPE_NUMBER, tok->span);
        e->number = tok->number;
        tok++;
        return e;
    }
    int64_t value;
    int words = read_number_words(tok, wanted, &value);
    if (words) {
        Expr *e = new_expr(E_NUMBER, TYPE_NUMBER, tok->span);
        e->number = value;
        tok += words;
        e->span.end = tok[-1].span.end;
        return e;
    }
    require_name("عدد أو نص أو اسم");
    Span span = tok->span;
    Symbol *s = use_name(wanted);
    Expr *e = new_expr(E_NAME, s->type, span);
    e->name = s;
    return e;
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
};

static const Operation *operation_at(const Token *t, bool *feminine) {
    for (size_t i = 0; i < sizeof operations / sizeof *operations; i++) {
        *feminine = word_is(t, 0, operations[i].feminine);
        if (*feminine || word_is(t, 0, operations[i].masculine)) return &operations[i];
    }
    return NULL;
}

static void need_number(const Expr *e) {
    if (e->type != TYPE_NUMBER) fail(e->span, MUHAL, "هذا نص، ولا يُحسب إلا بالأعداد");
}

static Expr *parse_expr(Case wanted) {
    Expr *left = parse_primary(wanted);
    bool feminine, other;
    const Operation *op = operation_at(tok, &feminine);
    if (!op) return left;
    need_number(left);
    /* الحال توافق صاحبها. والعدد المجرد يقبل الوجهين. */
    if (left->kind == E_NAME && left->name->feminine != feminine)
        fail(tok->span, QABIH, "«%.*s» لا توافق «%s»، فقد أُعلن %s", WORD(tok), symbol_text(left->name),
             left->name->feminine ? "مؤنثًا" : "مذكرًا");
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
        fail(tok->span, QABIH, "«%.*s»: حركة آخرها غير صحيحة", WORD(tok));
    tok++;
    Expr *right = parse_primary(op->operand);
    need_number(right);
    if (operation_at(tok, &other))
        fail(tok->span, MULBIS, "«%.*s» تحتمل أن تعود إلى العبارة كلها أو إلى آخرها، فسمِّ الناتج الأول بـ«ليكن» ثم احسب", WORD(tok));
    Expr *e = new_expr(op->kind, TYPE_NUMBER, left->span);
    e->span.end = right->span.end;
    e->left = left;
    e->right = right;
    return e;
}

/* ---- الأوامر ---- */

/* أول الكلمة فعل من الأفعال المبنية؟ skip لتخطي واو العطف أو فائه. */
static bool verb_at(const Token *t, int skip, StmtKind *kind, bool *feminine) {
    static const struct { const char *form; StmtKind kind; bool feminine; } verbs[] = {
        {"اكْتُبْ", S_WRITE, false}, {"ليَكُنْ", S_LET, false}, {"لتَكُنْ", S_LET, true},
        {"زِدْ", S_INCREASE, false}, {"أَنْقِصْ", S_DECREASE, false},
    };
    for (size_t i = 0; i < sizeof verbs / sizeof *verbs; i++)
        if (word_is(t, skip, verbs[i].form)) {
            *kind = verbs[i].kind;
            *feminine = verbs[i].feminine;
            return true;
        }
    return false;
}

static Stmt *new_stmt(StmtKind kind, Span span) {
    Stmt *s = allocate(sizeof *s);
    s->kind = kind;
    s->span = span;
    return s;
}

static Stmt *parse_command(StmtKind kind, bool feminine) {
    Stmt *s = new_stmt(kind, tok->span);
    check_jussive(tok);
    tok++;
    if (kind == S_WRITE) {
        s->value = parse_expr(NASB);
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
        s->value = parse_expr(NASB);
        s->name = declare(named, &name, s->value->type, feminine);
        return s;
    }
    const Token *target = tok;
    s->name = use_name(NASB);
    if (s->name->type != TYPE_NUMBER) fail(target->span, MUHAL, "«%.*s» نص، ولا يُزاد ولا يُنقص إلا العدد", WORD(target));
    s->value = parse_expr(NASB);
    need_number(s->value);
    return s;
}

static Stmt *parse_clause(int skip) {
    StmtKind kind;
    bool feminine;
    if (verb_at(tok, skip, &kind, &feminine)) return parse_command(kind, feminine);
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
    unexpected("فعل مثل «اكتبْ» أو «ليكنْ» أو «زِدْ» أو «أنقِصْ»");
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

Stmt *parse(const Token *tokens) {
    tok = tokens;
    Stmt *first = NULL, **tail = &first;
    while (tok->kind != T_END) {
        const Stmt *sentence = NULL;
        int skip = 0;
        Link link = LINK_NONE;
        for (;;) {
            Span at = tok->span;
            Stmt *s = parse_clause(skip);
            if (link == LINK_WAW || link == LINK_FA) {
                bool dependent = false;
                for (const Stmt *p = sentence; p; p = p->next) dependent |= depends(s, p);
                if (link == LINK_WAW && dependent)
                    warn(at, "الواو لا تدل على ترتيب، وهذا الأمر متعلق بما قبله، فالأدق «ثم»");
                if (link == LINK_FA && !dependent)
                    warn(at, "الفاء تدل على تعلق الأمر بما قبله، ولا تعلق هنا، فالأدق «و» أو «ثم»");
            }
            *tail = s;
            tail = &s->next;
            if (!sentence) sentence = s;
            if (tok->kind == T_PERIOD) {
                s->ends_sentence = true;
                tok++;
                break;
            }
            bool comma = tok->kind == T_COMMA;
            if (comma) tok++;
            link = parse_link(&skip);
            if (link == LINK_NONE) {
                if (tok->kind == T_END) fail(tok->span, QABIH, "لم تُختم الجملة الأخيرة بنقطة");
                unexpected(comma ? "«و» أو «ثم» أو «ف» بعد الفاصلة" : "نقطة تختم الجملة، أو «ثم»،");
            }
        }
    }
    return first;
}

/* ---- عرض الشجرة ---- */

static void print_expr(FILE *out, const Expr *e) {
    static const char *const names[] = {[E_MULTIPLY] = "ضرب", [E_ADD] = "جمع", [E_SUBTRACT] = "طرح"};
    switch (e->kind) {
    case E_NUMBER: fprintf(out, "%lld", (long long)e->number); break;
    case E_TEXT: fputs("«", out); fwrite(e->text, 1, e->text_len, out); fputs("»", out); break;
    case E_NAME: fprintf(out, "%s#%d", symbol_text(e->name), e->name->id); break;
    default:
        fprintf(out, "(%s ", names[e->kind]);
        print_expr(out, e->left);
        fputc(' ', out);
        print_expr(out, e->right);
        fputc(')', out);
    }
}

void print_tree(FILE *out, const Stmt *program) {
    static const char *const names[] = {"اكتب", "أعلن", "زد", "أنقص"};
    for (const Stmt *s = program; s; s = s->next) {
        fprintf(out, "(%s ", names[s->kind]);
        if (s->name) fprintf(out, "%s#%d ", symbol_text(s->name), s->name->id);
        print_expr(out, s->value);
        fputs(s->ends_sentence ? ").\n" : ")\n", out);
    }
}
