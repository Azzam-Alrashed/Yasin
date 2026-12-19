/* المحلل اللفظي: من حروف الملف إلى كلمات. */
#include "yasin.h"

#include <string.h>

enum { ALIF = 0x627, TATWEEL = 0x640 };

static uint16_t mark_of(uint32_t cp) {
    switch (cp) {
    case 0x64B: return FATHATAN;
    case 0x64C: return DAMMATAN;
    case 0x64D: return KASRATAN;
    case 0x64E: return FATHA;
    case 0x64F: return DAMMA;
    case 0x650: return KASRA;
    case 0x651: return SHADDA;
    case 0x652: return SUKUN;
    case 0x670: return DAGGER;
    default: return 0;
    }
}

static bool is_letter(uint32_t cp) {
    return (cp >= 0x621 && cp <= 0x63A) || (cp >= 0x641 && cp <= 0x64A) || cp == 0x671;
}

/* الهمزة والمدة المركبتان: تُدمجان في الحرف كما تفعل تسوية NFC. */
static uint32_t compose(uint32_t base, uint32_t mark) {
    if (mark == 0x653 && base == 0x627) return 0x622;
    if (mark == 0x654) {
        if (base == 0x627) return 0x623;
        if (base == 0x648) return 0x624;
        if (base == 0x64A) return 0x626;
    }
    if (mark == 0x655 && base == 0x627) return 0x625;
    return 0;
}

static bool is_combining(uint32_t cp) {
    return mark_of(cp) || (cp >= 0x653 && cp <= 0x655);
}

static bool is_bidi_control(uint32_t cp) {
    return (cp >= 0x202A && cp <= 0x202E) || (cp >= 0x2066 && cp <= 0x2069);
}

static bool is_direction_mark(uint32_t cp) {
    return cp == 0x200E || cp == 0x200F || cp == 0x61C;
}

static int digit_of(uint32_t cp, bool *arabic) {
    if (cp >= '0' && cp <= '9') { *arabic = false; return (int)(cp - '0'); }
    if (cp >= 0x660 && cp <= 0x669) { *arabic = true; return (int)(cp - 0x660); }
    return -1;
}

typedef struct {
    size_t pos;
    int line;
} Cursor;

static const Source *file; /* نسخة ثابتة من الملف، تشير إليها مواضع كلماته */

static uint32_t peek(const Cursor *c, int *size) {
    uint32_t cp = 0;
    if (c->pos >= source.len) { *size = 0; return 0; }
    *size = decode_utf8(source.text + c->pos, source.len - c->pos, &cp);
    Span at = {c->pos, c->pos + 1, c->line, file};
    if (*size == 0) fail(at, QABIH, "ترميز الملف ليس UTF-8 صحيحًا");
    at.end = c->pos + (size_t)*size;
    if (is_bidi_control(cp))
        fail(at, QABIH, "محرف تحكم خفي في الاتجاه (U+%04X)، وهو ممنوع لأنه قد يُظهر غير ما يُنفَّذ", (unsigned)cp);
    if ((cp < 0x20 && cp != '\n' && cp != '\t' && cp != '\r') || (cp >= 0x7F && cp < 0xA0))
        fail(at, QABIH, "محرف تحكم غير مقبول (U+%04X)", (unsigned)cp);
    return cp;
}

static Span span_from(size_t start, const Cursor *c) {
    return (Span){start, c->pos, c->line, file};
}

static void lex_word(Cursor *c, Token *t) {
    size_t start = c->pos;
    Letter letters[MAX_WORD];
    int count = 0, size;
    for (;;) {
        uint32_t cp = peek(c, &size);
        if (size == 0) break;
        if (is_letter(cp)) {
            c->pos += (size_t)size;
            if (count == MAX_WORD) fail(span_from(start, c), QABIH, "كلمة أطول من %d حرفًا", MAX_WORD);
            letters[count++] = (Letter){cp == 0x671 ? ALIF : cp, 0};
        } else if (is_combining(cp)) {
            size_t at = c->pos;
            c->pos += (size_t)size;
            if (count == 0) fail(span_from(at, c), QABIH, "حركة بلا حرف قبلها");
            Letter *last = &letters[count - 1];
            uint16_t mark = mark_of(cp);
            if (!mark) {
                uint32_t joined = compose(last->cp, cp);
                if (!joined) fail(span_from(at, c), QABIH, "همزة أو مدة على حرف لا يقبلها");
                last->cp = joined;
            } else {
                if ((last->marks & mark) || ((mark & VOWELS) && (last->marks & VOWELS)))
                    fail(span_from(at, c), QABIH, "حركتان على حرف واحد");
                last->marks |= mark;
            }
        } else if (cp == TATWEEL) {
            size_t at = c->pos;
            c->pos += (size_t)size;
            fail(span_from(at, c), QABIH, "التطويل «ـ» غير مقبول في الكلمات، فاحذفه");
        } else if (cp == 0x6A9 || cp == 0x6CC) {
            size_t at = c->pos;
            c->pos += (size_t)size;
            fail(span_from(at, c), QABIH, "حرف فارسي يشبه «%s» العربية، فاكتب العربية", cp == 0x6A9 ? "ك" : "ي");
        } else if (is_direction_mark(cp)) {
            Cursor next = *c;
            next.pos += (size_t)size;
            int after;
            uint32_t following = peek(&next, &after);
            if (after && (is_letter(following) || is_combining(following)))
                fail(span_from(c->pos, &next), QABIH, "علامة اتجاه خفية داخل كلمة");
            break;
        } else break;
    }
    /* «صفراً» و«صفرًا» كتابتان لشيء واحد، فنردّ الأولى إلى الثانية. */
    if (count > 1 && letters[count - 1].cp == ALIF && (letters[count - 1].marks & FATHATAN)
        && !(letters[count - 2].marks & VOWELS)) {
        letters[count - 1].marks &= (uint16_t)~FATHATAN;
        letters[count - 2].marks |= FATHATAN;
    }
    for (int i = 0; i < count - 1; i++)
        if ((letters[i].marks & TANWIN) && !(i == count - 2 && (letters[i + 1].cp == ALIF || letters[i + 1].cp == 0x649) && (letters[i].marks & FATHATAN)))
            fail(span_from(start, c), QABIH, "التنوين لا يكون إلا في آخر الكلمة");
    t->kind = T_WORD;
    t->count = count;
    t->letters = allocate(sizeof(Letter) * (size_t)count);
    memcpy(t->letters, letters, sizeof(Letter) * (size_t)count);
    t->span = span_from(start, c);
}

static void lex_digits(Cursor *c, Token *t) {
    size_t start = c->pos;
    bool arabic = false, first = true;
    int size;
    int64_t value = 0;
    for (;;) {
        bool kind;
        int digit = digit_of(peek(c, &size), &kind);
        if (size == 0 || digit < 0) break;
        c->pos += (size_t)size;
        if (!first && kind != arabic)
            fail(span_from(start, c), QABIH, "خُلطت الأرقام ٠–٩ و0–9 في عدد واحد");
        arabic = kind;
        first = false;
        if (__builtin_mul_overflow(value, 10, &value) || __builtin_add_overflow(value, digit, &value))
            fail(span_from(start, c), MUHAL, "العدد أكبر من سعة العدد الصحيح (٦٤ بتًّا)");
    }
    uint32_t cp = peek(c, &size);
    if (size && (is_letter(cp) || is_combining(cp) || cp == 0x66B || cp == 0x66C))
        fail(span_from(start, c), QABIH, "العدد ملتصق بما بعده");
    if (size && cp == '.') {
        Cursor next = *c;
        next.pos++;
        bool kind;
        int after;
        if (digit_of(peek(&next, &after), &kind) >= 0 && after)
            fail(span_from(start, c), QABIH, "العدد العشري غير مدعوم بعد");
    }
    t->kind = T_NUMBER;
    t->number = value;
    t->span = span_from(start, c);
}

static void lex_string(Cursor *c, Token *t) {
    size_t start = c->pos;
    int size;
    peek(c, &size);
    c->pos += (size_t)size;
    size_t inside = c->pos;
    Span opening = span_from(start, c);
    for (;;) {
        uint32_t cp = peek(c, &size);
        if (size == 0 || cp == '\n') fail(opening, QABIH, "نص لم يُغلق، فأضف «»» في آخره");
        if (cp == 0xAB) fail(span_from(c->pos, c), QABIH, "علامة «» داخل نص لم يُغلق");
        if (cp == 0xBB) break;
        c->pos += (size_t)size;
    }
    t->kind = T_STRING;
    t->string = source.text + inside;
    t->string_len = c->pos - inside;
    c->pos += (size_t)size;
    t->span = span_from(start, c);
}

Token *lex(void) {
    size_t capacity = 64, count = 0;
    Token *tokens = allocate(sizeof(Token) * capacity);
    Source *copy = allocate(sizeof *copy);
    *copy = source;
    file = copy;
    Cursor c = {0, 1};
    if (source.len >= 3 && memcmp(source.text, "\xEF\xBB\xBF", 3) == 0) c.pos = 3;
    for (;;) {
        int size;
        uint32_t cp = peek(&c, &size);
        Token t = {0};
        size_t start = c.pos;
        bool arabic;
        if (size == 0) t.kind = T_END;
        else if (cp == '\n') { c.pos++; c.line++; continue; }
        else if (cp == ' ' || cp == '\t' || cp == '\r' || cp == 0xA0 || is_direction_mark(cp)) {
            c.pos += (size_t)size;
            continue;
        }
        else if (is_letter(cp) || is_combining(cp) || cp == TATWEEL || cp == 0x6A9 || cp == 0x6CC) lex_word(&c, &t);
        else if (digit_of(cp, &arabic) >= 0) lex_digits(&c, &t);
        else if (cp == 0xAB) lex_string(&c, &t);
        else {
            c.pos += (size_t)size;
            if (cp == '.') t.kind = T_PERIOD;
            else if (cp == 0x60C) t.kind = T_COMMA;
            else if (cp == ':') t.kind = T_COLON;
            else if (cp == ',') fail(span_from(start, &c), QABIH, "الفاصلة العربية هي «،»");
            else if (cp == '"') fail(span_from(start, &c), QABIH, "يُكتب النص بين « و»");
            else fail(span_from(start, &c), QABIH, "المحرف «%.*s» ليس من ياسين، فاحذفه أو ضعه داخل نص بين « و»", size, source.text + start);
        }
        if (t.span.line == 0) t.span = span_from(start, &c);
        if (count == capacity) {
            Token *bigger = allocate(sizeof(Token) * capacity * 2);
            memcpy(bigger, tokens, sizeof(Token) * count);
            tokens = bigger;
            capacity *= 2;
        }
        tokens[count++] = t;
        if (t.kind == T_END) return tokens;
    }
}
