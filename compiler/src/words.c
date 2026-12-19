/* الصرف والإعراب: مطابقة الكلمات، وحركة الآخر، والأعداد المكتوبة. */
#include "yasin.h"

#include <string.h>

enum { HAMZA = 0x621, ALIF = 0x627, TA_MARBUTA = 0x629, WAW = 0x648, MAQSURA = 0x649, YA = 0x64A, TA = 0x62A, NUN = 0x646 };

bool marks_agree(uint16_t a, uint16_t b) {
    uint16_t va = a & VOWELS, vb = b & VOWELS;
    if (va && vb && va != vb) return false;
    /* الشدة المتروكة سهو مقبول، أما السكون مكانها فمخالفة. */
    if ((a & SHADDA) && !(b & SHADDA) && vb == SUKUN) return false;
    if ((b & SHADDA) && !(a & SHADDA) && va == SUKUN) return false;
    return true;
}

static int letters_of(const char *form, Letter out[MAX_WORD]) {
    int count = 0;
    size_t len = strlen(form);
    for (size_t i = 0; i < len;) {
        uint32_t cp = 0;
        i += (size_t)decode_utf8(form + i, len - i, &cp);
        if (cp >= 0x64B && cp <= 0x652) {
            static const uint16_t marks[] = {FATHATAN, DAMMATAN, KASRATAN, FATHA, DAMMA, KASRA, SHADDA, SUKUN};
            out[count - 1].marks |= marks[cp - 0x64B];
        } else out[count++] = (Letter){cp, 0};
    }
    return count;
}

static bool matches(const Letter *word, int count, const char *form) {
    Letter wanted[MAX_WORD];
    if (letters_of(form, wanted) != count) return false;
    for (int i = 0; i < count; i++) {
        uint16_t marks = word[i].marks;
        if (i == count - 1) marks &= (uint16_t)~VOWELS;
        if (word[i].cp != wanted[i].cp || !marks_agree(marks, wanted[i].marks)) return false;
    }
    return true;
}

bool word_is(const Token *t, int skip, const char *form) {
    return t->kind == T_WORD && t->count > skip && matches(t->letters + skip, t->count - skip, form);
}

bool has_prefix(const Token *t, uint32_t cp) {
    return t->kind == T_WORD && t->count > 1 && t->letters[0].cp == cp && marks_agree(t->letters[0].marks, FATHA)
        && !(t->letters[0].marks & SHADDA);
}

static bool ends_phrase(const Token *next) {
    return next->kind != T_WORD && next->kind != T_STRING && next->kind != T_NUMBER;
}

void check_ending(const Token *t, Case wanted, State state, bool alif) {
    static const char *const given_names[] = {"مرفوعة", "منصوبة", "مجرورة"};
    static const char *const place_names[] = {"الرفع", "النصب", "الجر"};
    const Letter *last = &t->letters[t->count - 1 - (alif ? 1 : 0)];
    uint16_t vowel = last->marks & VOWELS;
    Case given = NASB;
    if (!alif) {
        if (last->cp == ALIF || last->cp == MAQSURA) return; /* الإعراب مقدَّر */
        if (wanted == NASB && state == INDEFINITE && (vowel == 0 || vowel == FATHATAN)
            && last->cp != TA_MARBUTA && last->cp != HAMZA && last->cp != 0x623) /* «خطأً» */
            warn(t->span, "«%.*s» منصوبة منوّنة، فتُكتب بألف في آخرها", WORD(t));
        if (vowel == 0) return;
        if (vowel == SUKUN) {
            if (ends_phrase(t + 1)) return; /* وقف */
            fail(t->span, QABIH, "«%.*s» ساكنة الآخر في وسط الجملة، وموقعها %s", WORD(t), place_names[wanted]);
        }
        if (vowel & (DAMMA | DAMMATAN)) given = RAF;
        else if (vowel & (KASRA | KASRATAN)) given = JARR;
    }
    /* جمع المؤنث السالم يُنصب بالكسرة. وما قصر أو بدأ بهمزة قد تكون تاؤه أصلية، كـ«أبيات»، فيُقبل فيه الوجهان. */
    int size = t->count - (state == DEFINITE ? 2 : 0);
    const Letter *start = last - size + 1;
    if (!alif && wanted == NASB && size > 4 && last->cp == TA && last[-1].cp == ALIF) {
        bool root_ta = size < 6 || start->cp == ALIF || start->cp == 0x623 || start->cp == 0x625;
        if (given == JARR) given = NASB;
        else if (given == NASB && !root_ta)
            fail(t->span, QABIH, "«%.*s» جمع مؤنث سالم، فيُنصب بالكسرة", WORD(t));
    }
    if (given != wanted) {
        bool diptote = state == PROPER && wanted == JARR && vowel == FATHA && !alif;
        if (!diptote)
            fail(t->span, QABIH, "«%.*s» %s وموقعها %s", WORD(t), given_names[given], place_names[wanted]);
    }
    bool tanwin = alif || (vowel & TANWIN);
    if (tanwin && state == DEFINITE) fail(t->span, QABIH, "«%.*s»: لا يجتمع التنوين و«ال»", WORD(t));
    if (tanwin && state == ANNEXED) fail(t->span, QABIH, "«%.*s» مضافة، والمضاف لا يُنوَّن", WORD(t));
    if (!tanwin && state == INDEFINITE) fail(t->span, QABIH, "«%.*s» نكرة غير مضافة، فتُنوَّن", WORD(t));
}

void check_jussive(const Token *t) {
    uint16_t vowel = t->letters[t->count - 1].marks & VOWELS;
    const Token *next = t + 1;
    if (vowel == 0 || (next->kind == T_STRING && (vowel == SUKUN || vowel == KASRA))) return;
    bool wasl = next->kind == T_WORD && next->letters[0].cp == ALIF;
    if (vowel == (wasl ? KASRA : SUKUN)) return;
    fail(t->span, QABIH, wasl ? "«%.*s»: يُكسر آخرها قبل همزة الوصل، كما في «اكتبِ العمرَ»" : "«%.*s»: آخرها ساكن هنا لأن ما بعدها لا يبدأ بـ«ال»، كما في «اكتبْ خمسةً»", WORD(t));
}

/* ---- الأعداد ---- */

typedef enum {
    N_ZERO, N_UNIT, N_TEN, N_TENS, N_HUNDRED, N_HUNDREDS, N_HUNDREDS_ANNEXED,
    N_TEEN_UNIT, N_SCALE, N_SCALE_PLURAL, N_SCALE_DUAL, N_SCALE_DUAL_ANNEXED
} NumeralKind;

/* كيف يظهر إعراب الكلمة. */
typedef enum { BY_VOWEL, WITH_WAW_OR_ALIF, WITH_YA, HIDDEN } Inflection;

typedef struct {
    const char *form;
    NumeralKind kind;
    int64_t value;
    Inflection inflection;
} Numeral;

#define THOUSAND INT64_C(1000)
#define MILLION INT64_C(1000000)
#define BILLION INT64_C(1000000000)

static const Numeral numerals[] = {
    {"صِفْر", N_ZERO, 0, BY_VOWEL},
    {"وَاحِد", N_UNIT, 1, BY_VOWEL}, {"وَاحِدَة", N_UNIT, 1, BY_VOWEL},
    {"اثْنَان", N_UNIT, 2, WITH_WAW_OR_ALIF}, {"اثْنَيْن", N_UNIT, 2, WITH_YA},
    {"اثْنَتَان", N_UNIT, 2, WITH_WAW_OR_ALIF}, {"اثْنَتَيْن", N_UNIT, 2, WITH_YA},
    {"ثَلَاثَة", N_UNIT, 3, BY_VOWEL}, {"ثَلَاث", N_UNIT, 3, BY_VOWEL},
    {"أَرْبَعَة", N_UNIT, 4, BY_VOWEL}, {"أَرْبَع", N_UNIT, 4, BY_VOWEL},
    {"خَمْسَة", N_UNIT, 5, BY_VOWEL}, {"خَمْس", N_UNIT, 5, BY_VOWEL},
    {"سِتَّة", N_UNIT, 6, BY_VOWEL}, {"سِتّ", N_UNIT, 6, BY_VOWEL},
    {"سَبْعَة", N_UNIT, 7, BY_VOWEL}, {"سَبْع", N_UNIT, 7, BY_VOWEL},
    {"ثَمَانِيَة", N_UNIT, 8, BY_VOWEL}, {"ثَمَانِي", N_UNIT, 8, HIDDEN}, {"ثَمَان", N_UNIT, 8, HIDDEN},
    {"تِسْعَة", N_UNIT, 9, BY_VOWEL}, {"تِسْع", N_UNIT, 9, BY_VOWEL},
    {"عَشَرَة", N_TEN, 10, BY_VOWEL}, {"عَشْرَة", N_TEN, 10, BY_VOWEL},
    {"عَشَر", N_TEN, 10, BY_VOWEL}, {"عَشْر", N_TEN, 10, BY_VOWEL},
    {"أَحَد", N_TEEN_UNIT, 11, HIDDEN}, {"إِحْدَى", N_TEEN_UNIT, 11, HIDDEN},
    {"اثْنَا", N_TEEN_UNIT, 12, WITH_WAW_OR_ALIF}, {"اثْنَيْ", N_TEEN_UNIT, 12, WITH_YA},
    {"اثْنَتَا", N_TEEN_UNIT, 12, WITH_WAW_OR_ALIF}, {"اثْنَتَيْ", N_TEEN_UNIT, 12, WITH_YA},
#define TENS(stem, value) {stem "ُون", N_TENS, value, WITH_WAW_OR_ALIF}, {stem "ِين", N_TENS, value, WITH_YA}
    TENS("عِشْر", 20), TENS("ثَلَاث", 30), TENS("أَرْبَع", 40), TENS("خَمْس", 50),
    TENS("سِتّ", 60), TENS("سَبْع", 70), TENS("ثَمَان", 80), TENS("تِسْع", 90),
#undef TENS
#define HUNDRED(word) \
    {word "ة", N_HUNDRED, 100, BY_VOWEL}, \
    {word "تَان", N_HUNDREDS, 200, WITH_WAW_OR_ALIF}, {word "تَيْن", N_HUNDREDS, 200, WITH_YA}, \
    {word "تَا", N_HUNDREDS_ANNEXED, 200, WITH_WAW_OR_ALIF}, {word "تَيْ", N_HUNDREDS_ANNEXED, 200, WITH_YA}, \
    {"ثَلَاث" word "ة", N_HUNDREDS, 300, BY_VOWEL}, {"أَرْبَع" word "ة", N_HUNDREDS, 400, BY_VOWEL}, \
    {"خَمْس" word "ة", N_HUNDREDS, 500, BY_VOWEL}, {"سِتّ" word "ة", N_HUNDREDS, 600, BY_VOWEL}, \
    {"سَبْع" word "ة", N_HUNDREDS, 700, BY_VOWEL}, {"ثَمَان" word "ة", N_HUNDREDS, 800, BY_VOWEL}, \
    {"ثَمَانِي" word "ة", N_HUNDREDS, 800, BY_VOWEL}, {"تِسْع" word "ة", N_HUNDREDS, 900, BY_VOWEL}
    HUNDRED("مِئ"), HUNDRED("مِائ"),
#undef HUNDRED
#define SCALE(word, plural, value) \
    {word, N_SCALE, value, BY_VOWEL}, {plural, N_SCALE_PLURAL, value, BY_VOWEL}, \
    {word "َان", N_SCALE_DUAL, value, WITH_WAW_OR_ALIF}, {word "َيْن", N_SCALE_DUAL, value, WITH_YA}
    SCALE("أَلْف", "آلَاف", THOUSAND), SCALE("مِلْيُون", "مَلَايِين", MILLION), SCALE("مِلْيَار", "مِلْيَارَات", BILLION),
#undef SCALE
};

typedef struct {
    const Numeral *numeral;
    bool alif;
} Found;

static Found find_numeral(const Token *t, int skip) {
    if (t->kind != T_WORD || t->count <= skip) return (Found){0};
    for (int alif = 0; alif < 2; alif++) {
        int count = t->count - skip - alif;
        if (count < 1 || (alif && (t->letters[t->count - 1].cp != ALIF || t->letters[t->count - 2].cp == TA_MARBUTA))) break;
        for (size_t i = 0; i < sizeof numerals / sizeof *numerals; i++) {
            const Numeral *n = &numerals[i];
            if (alif && (n->inflection == WITH_WAW_OR_ALIF || n->inflection == WITH_YA)) continue;
            if (matches(t->letters + skip, count, n->form)) return (Found){n, alif};
        }
    }
    return (Found){0};
}

static bool next_is(const Token *t, NumeralKind kind) {
    const Numeral *n = find_numeral(t, 0).numeral;
    return n && n->kind == kind;
}

static uint16_t final_vowel(const Token *t) { return t->letters[t->count - 1].marks & VOWELS; }

static void check_numeral(const Token *t, Found f, Case wanted, State state) {
    uint16_t vowel = final_vowel(t), allowed = 0;
    switch (f.numeral->kind) {
    case N_TENS: allowed = FATHA; break;
    case N_UNIT: allowed = KASRA; break; /* اثنان واثنين */
    case N_HUNDREDS: case N_SCALE_DUAL: allowed = KASRA; break;
    default: allowed = SUKUN | KASRA; break;
    }
    if (f.numeral->inflection != BY_VOWEL && f.numeral->inflection != HIDDEN && vowel && !(vowel & allowed)
        && !(vowel == SUKUN && ends_phrase(t + 1)))
        fail(t->span, QABIH, "«%.*s»: حركة آخرها غير صحيحة، والصحيح %s", WORD(t),
             allowed == FATHA ? "الفتح، كما في «عشرينَ»" : allowed == KASRA ? "الكسر، كما في «اثنينِ»" : "السكون أو الكسر");
    switch (f.numeral->inflection) {
    case BY_VOWEL: check_ending(t, wanted, state, f.alif); break;
    case WITH_WAW_OR_ALIF:
        if (wanted != RAF) fail(t->span, QABIH, "«%.*s» مرفوعة وموقعها %s، فتُكتب بالياء", WORD(t), wanted == NASB ? "النصب" : "الجر");
        break;
    case WITH_YA:
        if (wanted == RAF) fail(t->span, QABIH, "«%.*s» منصوبة أو مجرورة وموقعها الرفع، فتُكتب بالواو أو الألف", WORD(t));
        break;
    case HIDDEN:
        if (t->letters[t->count - 1 - f.alif].cp == YA) { /* ثماني */
            if ((f.alif && (wanted != NASB || state == ANNEXED)) || (vowel & ~(FATHA | SUKUN)) || (vowel == FATHA && wanted != NASB))
                fail(t->span, QABIH, "«%.*s»: حركة آخرها لا توافق موقعها", WORD(t));
        } else if (f.alif || (vowel && !(vowel & (KASRA | KASRATAN))) || (vowel && wanted == NASB)) /* ثمانٍ */
            fail(t->span, QABIH, "«%.*s»: لا توافق موقعها، فالنصب «ثمانيًا» وغيره «ثمانٍ»", WORD(t));
        break;
    }
}

static bool has_ta(const Token *t) { return t->letters[t->count - 1].cp == TA_MARBUTA; }

/* المخالفة في التذكير والتأنيث لا تغيّر القيمة، فهي تنبيه. */
static void check_gender(bool agrees, const Token *a, const Token *b) {
    if (!agrees) warn(a->span, "«%.*s» و«%.*s» لا تتطابقان في التذكير والتأنيث", WORD(a), WORD(b));
}

/* جزءا العدد المركب مبنيان على الفتح. */
static void check_fixed(const Token *t) {
    uint16_t vowel = final_vowel(t);
    if (t->letters[t->count - 1].cp == YA && vowel == SUKUN) return; /* ثمانيْ عشرة */
    if (t->letters[t->count - 1].cp == ALIF && t->letters[t->count - 2].cp != TA && t->letters[t->count - 2].cp != NUN)
        fail(t->span, QABIH, "«%.*s» جزء من عدد مركب، فلا تُنوَّن", WORD(t));
    if (vowel && vowel != FATHA && !(vowel == SUKUN && ends_phrase(t + 1)))
        fail(t->span, QABIH, "«%.*s» جزء من عدد مركب، فتُبنى على الفتح", WORD(t));
}

/* «ثلاثُمئةٍ»: يظهر الإعراب على جزئها الأول، والثاني مجرور دائمًا. */
static void check_joined_hundred(const Token *t, Case wanted, State state) {
    static const uint16_t vowels[] = {DAMMA, FATHA, KASRA};
    int first = t->count - (t->letters[t->count - 3].cp == ALIF ? 5 : 4);
    uint16_t vowel = t->letters[first].marks & VOWELS;
    check_ending(t, JARR, state, false);
    if (vowel && vowel != vowels[wanted] && t->letters[first].cp != YA
        && !(vowel == KASRA && t->letters[first].cp == NUN)) /* ثمانِمئة: الكسرة أثر الياء المحذوفة */
        fail(t->span, QABIH, "«%.*s»: حركة جزئها الأول لا توافق موقعها", WORD(t));
}

int read_number_words(const Token *at, Case wanted, int64_t *value) {
    const Token *t = at;
    int64_t total = 0, last_scale = INT64_MAX, multiplier = 0;
    /* المجموعة: ما دون الألف. order يحفظ ترتيب المئات ثم الآحاد ثم العقود. */
    int64_t group = 0, last_part = 0;
    int order = 0;
    for (bool first = true;; first = false) {
        if (!first && !has_prefix(t, WAW)) break;
        int skip = first ? 0 : 1;
        Found f = find_numeral(t, skip);
        if (!f.numeral) break;
        const Numeral *n = f.numeral;
        const Token *word = t;       /* الكلمة التي يظهر عليها إعراب هذا الجزء */
        Found shown = f;
        bool scale_only = false, fixed = false;
        int64_t part = n->value;
        int rank;
        switch (n->kind) {
        case N_ZERO:
            if (!first) goto done;
            check_numeral(t, f, wanted, INDEFINITE);
            *value = 0;
            return 1;
        case N_UNIT:
            rank = 2;
            if (part >= 3 && next_is(t + 1, N_TEN)) {
                check_fixed(t);
                check_fixed(t + 1);
                check_gender(has_ta(t) != has_ta(t + 1), t, t + 1);
                part += 10;
                rank = 3;
                fixed = true;
                t++;
            } else if (part >= 3 && next_is(t + 1, N_HUNDRED)) {
                if (order >= 1) goto done;
                check_numeral(t, f, wanted, ANNEXED);
                check_gender(!has_ta(t), t, t + 1);
                part *= 100;
                rank = 1;
                word = ++t;
                shown = find_numeral(t, 0);
            }
            break;
        case N_TEEN_UNIT: {
            bool feminine = t->letters[t->count - 1].cp == MAQSURA || t->letters[t->count - 2].cp == TA;
            if (part == 11 && has_prefix(t + 1, WAW)) { /* أحدٌ وعشرون */
                const Numeral *tens = find_numeral(t + 1, 1).numeral;
                if (tens && tens->kind == N_TENS) {
                    if (!feminine) check_ending(t, wanted, INDEFINITE, f.alif);
                    part = 1;
                    rank = 2;
                    fixed = true;
                    break;
                }
            }
            if (!next_is(t + 1, N_TEN)) {
                if (first) return 0;
                goto done;
            }
            if (n->inflection == HIDDEN) check_fixed(t);
            else check_numeral(t, f, wanted, ANNEXED);
            check_fixed(t + 1);
            check_gender(feminine == has_ta(t + 1), t, t + 1);
            rank = 3;
            fixed = true;
            t++;
            break;
        }
        case N_TEN: case N_TENS: rank = 3; break;
        case N_HUNDRED: case N_HUNDREDS: case N_HUNDREDS_ANNEXED: rank = 1; break;
        case N_SCALE: case N_SCALE_DUAL: rank = 0; scale_only = true; break;
        default:
            if (first) return 0;
            goto done;
        }
        if (scale_only) {
            /* «مئةُ ألفٍ وألفٌ»: يُعاد الألف بعد المئات الكاملة. */
            bool again = n->value == last_scale && multiplier && multiplier % 100 == 0;
            if (group || (n->value >= last_scale && !again))
                fail(t->span, QABIH, "ترتيب العدد غير صحيح عند «%.*s»، فابدأ بالأكبر", WORD(t));
            multiplier = 0;
            check_numeral(t, f, wanted, INDEFINITE);
            total += n->kind == N_SCALE_DUAL ? 2 * n->value : n->value;
            last_scale = n->value;
            t++;
            continue;
        }
        /* بعد الآحاد لا يأتي إلا عقد من العشرين فما فوق. */
        if (rank <= order || (order == 2 && n->kind != N_TENS))
            fail(word->span, QABIH, "ترتيب العدد غير صحيح عند «%.*s»: تأتي المئات ثم الآحاد ثم العشرات، كما في «مئةٌ وخمسةٌ وعشرون»", WORD(word));
        order = rank;
        group += part;
        last_part = part;
        t++;
        /* الجزء الثاني من «ثلاثِ مئةٍ» مجرور دائمًا. */
        Case part_case = n->kind == N_UNIT && rank == 1 ? JARR : wanted;

        bool joined = n->kind == N_HUNDREDS && part > 200;

        Found scale = find_numeral(t, 0);
        bool scaled = scale.numeral && (scale.numeral->kind == N_SCALE || scale.numeral->kind == N_SCALE_PLURAL);
        if (!scaled) {
            if (n->kind == N_HUNDREDS_ANNEXED)
                fail(word->span, QABIH, "«%.*s» حُذفت نونها ولا مضاف إليه بعدها", WORD(word));
            if (joined) check_joined_hundred(word, wanted, INDEFINITE);
            else if (!fixed) check_numeral(word, shown, part_case, INDEFINITE);
            continue;
        }
        if (scale.numeral->value >= last_scale)
            fail(t->span, QABIH, "ترتيب العدد غير صحيح عند «%.*s»، فابدأ بالأكبر، كما في «ألفان وثلاثمئة»", WORD(t));
        bool few = last_part >= 3 && last_part <= 10;   /* ثلاثةُ آلافٍ */
        bool many = last_part >= 11 && last_part <= 99; /* عشرون ألفًا */
        if (last_part < 3) fail(t->span, QABIH, "«%.*s» لا تأتي بعد «%.*s»", WORD(t), WORD(word));
        if (n->kind == N_HUNDREDS && part == 200)
            fail(word->span, QABIH, "«%.*s» مضافة، فتُحذف نونها", WORD(word));
        if (joined) check_joined_hundred(word, wanted, ANNEXED);
        if (!fixed && !joined) check_numeral(word, shown, part_case, many ? INDEFINITE : ANNEXED);
        if (few) check_gender(has_ta(word), word, t);
        if (scale.numeral->kind == N_SCALE_PLURAL && scale.numeral->value == MILLION) {
            uint16_t vowel = final_vowel(t); /* ملايين ممنوعة من الصرف */
            if (vowel && vowel != FATHA && !(vowel == SUKUN && ends_phrase(t + 1)))
                fail(t->span, QABIH, "«%.*s» ممنوعة من الصرف، فتُفتح ولا تُنوَّن", WORD(t));
        } else check_numeral(t, scale, many ? NASB : JARR, INDEFINITE);
        if (few != (scale.numeral->kind == N_SCALE_PLURAL))
            warn(t->span, few ? "الفصيح هنا الجمع بدل «%.*s»" : "الفصيح هنا المفرد بدل «%.*s»", WORD(t));
        total += group * scale.numeral->value;
        last_scale = scale.numeral->value;
        multiplier = group;
        group = 0;
        order = 0;
        t++;
    }
done:
    *value = total + group;
    return (int)(t - at);
}
