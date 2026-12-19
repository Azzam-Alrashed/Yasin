# سجل التغييرات

## v0.1.0 — الإصدار الأول

أول إصدار قابل للتثبيت. اللغة في أولها، وقد تتغير صيغها قبل الإصدار ١.٠.

### ما يعمل

- **الكتابة:** «اكتبْ» للأعداد والنصوص.
- **الأسماء:** «ليكنْ» و«لتكنْ» للإعلان، و«زِدْ» و«أنقصْ» للتعديل.
- **الأعداد:** بالكلمات العربية حتى المليارات، وبالأرقام ٠–٩ أو 0–9، وأعداد صحيحة من ٦٤ بتًّا يُكشف تجاوز سعتها.
- **الحساب:** مضافًا إليه، ومطروحًا منه، ومضروبًا في، ومقسومًا على، وباقي القسمة.
- **التعريفات:** «مربعُ العددِ هو…»، والتعريفات المشروطة بـ«إن… وإلا»، والاستدعاء الذاتي، والضمائر العائدة.
- **الشرط:** «إن كان… فـ… وإلا…».
- **التكرار:** «لكلِّ عددٍ من… إلى…:» و«ما دام…».
- **الربط:** الواو والفاء و«ثم» بين الأوامر، مع تنبيه حين لا تناسب الأداة المعنى.
- **النصوص:** الوصل وعدد الحروف.
- **القوائم والسجلات:** إنشاؤها، وأولها وباقيها وطولها، والإلحاق بها، والسجلات بحقول مسماة.
- **التشكيل اختياري:** فإن كُتب فحصه المترجم.
- **رسائل الخطأ عربية**، فيها السطر والكلمة وإصلاح مقترح، ومصنفة: قبيح، وملبس، ومحال.
- **الأوامر:** شغّل، ونفّذ (تشغيل مباشر بلا مترجم C)، وابنِ، وسي، وشجرة، والإصدار.
- **امتداد VS Code** في `tools/vscode` يلوّن ملفات `.يس`.
- **المنصات:** macOS ولينكس.

### ما لم يعمل بعد

- الإدخال (مثال ٠٥)، ومعالجة الخطأ قيمةً (٢٤)، والبحث والترتيب (٢٥ و٢٧)، وأمثلة ١٧–٢٠.
- الإجراءات ذات المعاملات، والملفات، والوحدات.
- مكتبة الشبكة في `runtime/net` مكتوبة بـ C ومختبرة، لكنها لم تُعرض في اللغة بعد.

### English

Yasin 0.1.0 is the first installable release of a programming language whose programs are Classical Arabic sentences, compiled to native code through C. It supports printing, variables, Arabic number words and digits, arithmetic, definitions with conditions and recursion, `if`/`else`, counted and `while` loops, text joining, lists and records. Diacritics are optional but checked when written, and every error message is in Arabic with the line, the offending word and a suggested fix. It runs on macOS and Linux and needs a C compiler for `run` and `build`. Input, error values, files, modules and functions with parameters are not there yet.
