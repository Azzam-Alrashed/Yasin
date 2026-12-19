# ياسين

لغة برمجة عامة مفتوحة المصدر، يُكتب برنامجها جملًا عربية فصيحة.

```text
ليكنِ الطولُ خمسةً، وليكنِ العرضُ ثلاثةً. اكتبِ الطولَ مضروبًا في العرضِ.
```

يكتب هذا البرنامج `١٥`.

> **English:** Yasin is an open-source, general-purpose programming language whose programs are real Classical Arabic sentences. It compiles to native code through C. It is at an early stage: printing, variables, arithmetic, definitions, conditionals, loops, text joining, lists and records work so far. New to programming? Start with the [first lessons in English](docs/lessons-en.md).

## الفكرة

ليست ياسين لغة أجنبية بكلمات عربية، بل يقوم نحوها على نحو العربية نفسها:

- **الجملة الفعلية تأمر:** «اكتبِ العمرَ.»
- **الجملة الاسمية تعرّف:** «مربعُ العددِ هو العددُ مضروبًا في نفسِه.»
- **التشكيل اختياري:** لك أن تتركه، فإن كتبت حركة الإعراب فحصها المترجم.
- **لكل برنامج معنى واحد:** ما احتمل قراءتين يُرفض ولا يُخمَّن معناه.

وهدفها أن تجمع أمان الذاكرة، وسرعة تقارب C، وقوة تعبير كقوة Lisp. هذه غايات لم تُقس بعد.

## التجربة

تحتاج إلى `make` ومترجم C مثل `clang`. تعمل ياسين على macOS ولينكس.

```bash
git clone https://github.com/Azzam-Alrashed/Yasin.git
cd Yasin
make
build/yasin شغّل examples/٠١-ترحيب.يس
```

فيظهر:

```text
السلامُ عليكم ورحمةُ اللهِ وبركاتُه
```

## التثبيت

ياسين ملف تنفيذي واحد، وبيئة التشغيل مضمّنة فيه. ويحتاج إلى مترجم C (`cc` أو ما في المتغير `CC`) لأمرَي «شغّل» و«ابنِ». أما «نفّذ» فلا يحتاج إليه.

**من إصدار جاهز:** نزّل ملف `tar.gz` المناسب لنظامك من صفحة [الإصدارات](https://github.com/Azzam-Alrashed/Yasin/releases)، ثم:

```bash
tar -xzf yasin-0.1.0-macos-arm64.tar.gz
sudo cp yasin-0.1.0-macos-arm64/bin/yasin /usr/local/bin/
```

**من المصدر:**

```bash
make
sudo make install
```

ويُثبَّت في `/usr/local/bin`. ولتثبيته في مجلدك بلا `sudo`:

```bash
make install PREFIX=$HOME/.local
```

ثم تأكد أن `$HOME/.local/bin` في `PATH`، وجرّب:

```bash
yasin --version
yasin شغّل examples/٠١-ترحيب.يس
```

وللحذف: `make uninstall` بالـ `PREFIX` نفسه.

> **English:** Download a release archive and copy `bin/yasin` onto your `PATH`, or run `make && make install PREFIX=…` (default `/usr/local`). The single binary embeds its runtime; `run` and `build` need a C compiler. Check with `yasin --version`.

## برنامجك الأول

احفظ هذه الجمل في ملف اسمه `تجربة.يس`:

```text
ليكن الاسم «ياسين».
اكتب «أهلًا يا »، ثم اكتب الاسم.

ليكن العداد عشرة.
زد العداد خمسة.
اكتب العداد.
```

ثم شغّله:

```bash
build/yasin شغّل تجربة.يس
```

وتذكّر أمرين:

- كل جملة تنتهي بنقطة.
- يُكتب النص بين « و».

إن كنت جديدًا على البرمجة فابدأ بـ[الدروس الأولى](docs/الدروس.md).

## ما يعمل الآن

| الميزة | الأمثلة | الحال |
|---|---|---|
| الكتابة والأسماء والجمع والطرح والضرب | ٠١–٠٤ | تعمل |
| التعريفات والشروط | ٠٦ و٠٨–١٢ و١٥ | تعمل |
| التكرار | ١٣–١٤ | يعمل، والمتداخل منه لاحقًا |
| النصوص: الوصل وعدد الحروف | — | يعمل، والبحث والتقطيع لاحقًا |
| بقية الأمثلة العددية | ١٦–٢٠ | التالية |
| القوائم والسجلات | ٠٧ و٢١–٢٣ و٢٦ و٢٨ | تعمل |
| الخطأ قيمة، والبحث والترتيب | ٢٤–٢٥ و٢٧ | لاحقًا |
| الإدخال | ٠٥ | لاحقًا |

الأمثلة التي لم يحن دورها مكتوبة لتوجيه التصميم، ويرفضها المترجم الآن.

وانظر [خارطة الطريق](docs/خارطة-الطريق.md) لما يلزم قبل بناء المواقع بياسين.

## بنية المشروع

| المجلد | المحتوى |
|---|---|
| [docs](docs) | [وثيقة التصميم](docs/التصميم.md) ومصادرها من كتب النحو |
| [compiler](compiler) | المترجم وأوامره |
| [runtime](runtime) | بيئة التشغيل |
| [examples](examples) | برامج بلغة ياسين |
| [tests](tests) | الاختبارات |
| [stdlib](stdlib) | المكتبة القياسية (لم تبدأ) |
| [benchmarks](benchmarks) | قياس الأداء (لم يبدأ) |
| [tools](tools) | أدوات المطور (لم تبدأ) |

## المشاركة

المشروع في أوله، والرأي في التصميم يفيد بقدر ما يفيد الكود:

- **في اللغة:** راجع [وثيقة التصميم](docs/التصميم.md)، وفي القسم ١٢ منها القرارات المفتوحة.
- **في الكود:** ابدأ من [دليل المترجم](compiler/README.md)، وشغّل `make test` قبل إرسال تعديلك.
- **وجدت خطأ؟** افتح [بلاغًا](https://github.com/Azzam-Alrashed/Yasin/issues) ومعه الجملة التي كتبتها ورسالة المترجم.

## الترخيص

[MIT](LICENSE)
