/* يتحقق أن yasin_run_source يعيد الخطأ ولا ينهي المستضيف، وأن التشغيل يتكرر نظيفًا. */
#include "../compiler/src/yasin.h"

#include <stdlib.h>
#include <string.h>

static int failed;

static void check(const char *program, int code, const char *out_has, const char *err_has) {
    char *out = NULL, *err = NULL;
    size_t out_len = 0, err_len = 0;
    FILE *o = open_memstream(&out, &out_len), *e = open_memstream(&err, &err_len);
    int got = yasin_run_source(program, strlen(program), o, e);
    fclose(o);
    fclose(e);
    if (got != code || !strstr(out, out_has) || !strstr(err, err_has)) {
        printf("✗ %s\n    رمز %d، ناتج «%s»، خطأ «%s»\n", program, got, out, err);
        failed++;
    }
    free(out);
    free(err);
}

int main(void) {
    for (int round = 0; round < 3; round++) {
        check("اكتبْ ٥ مضروبًا في ٣.", 0, "١٥", "");
        check("اكتبِ ٥ مضروبًا في ٣.", 1, "", "آخرها ساكن");
        check("اكتبْ باقي قسمةِ ٥ على صفرٍ.", 1, "", "قسمة على صفر");
        check("دورُ العددِ هو دورُ ما بعدَه مضافًا إليه واحدٌ. اكتبْ دورَ ١.", 1, "", "الاستدعاء أعمق");
        check("مربعُ العددِ هو العددُ مضروبًا في نفسِه. اكتبْ مربعَ ٤.", 0, "١٦", "");
        check("اكتبْ مربعَ ٤.", 1, "", "");                     /* لا يبقى تعريف من قبل */
        check("ليكنِ العددُ ٧. اكتبِ العددَ.", 0, "٧", "");
        check("ليكنِ العددُ ٧. اكتبِ العددَ.", 0, "٧", "");   /* ولا اسم */
        check("يستعملُ هذا الملفُّ «قوائم.يس». اكتبْ ١.", 1, "", "لا يُستعمل ملف آخر في التشغيل من نص");
    }
    printf("%s\n", failed ? "فشل اختبار الاستضافة" : "نجح اختبار الاستضافة");
    return failed != 0;
}
