# Yasin: first lessons

A short guide for people who have never programmed, in English for readers who don't know Arabic. It follows the Arabic guide [الدروس.md](الدروس.md) lesson by lesson. Each lesson has one idea, a small program and what the program prints.

The programs stay in Arabic, because Yasin programs *are* Arabic sentences. Under each program is a one-line English gloss. It gives the meaning, not a word-for-word translation.

## Before you start

A Yasin program is a set of Arabic sentences saved in a file whose name ends in `.يس`, such as `تجربة.يس`. Run it like this:

```bash
build/yasin شغّل تجربة.يس
```

(`شغّل` means *run*.) Remember two things:

- Every sentence ends with a full stop.
- Text goes between « and ».

Yasin prints numbers with Arabic-Indic digits: ٠ ١ ٢ ٣ ٤ ٥ ٦ ٧ ٨ ٩ are 0–9.

## Reading the little marks: case endings

The small marks above and below the letters are short vowels. The one on the last letter of a word is its *case ending*, and it shows the word's job in the sentence. English uses word order for this; Arabic uses the ending.

| Ending | Name | Job | Example |
|---|---|---|---|
| ُ  (-u) | nominative | the subject: what the sentence is about | ليكنِ **العمرُ** عشرين: let **the age** be twenty |
| َ  (-a) | accusative | the object of a command, and the value after «ليكن» | اكتبِ **العمرَ**: write **the age** |
| ِ  (-i) | genitive | after a preposition, or the second word of an "X of Y" pair | أصغرَ من **عشرةٍ**: less than **ten** |

- **Doubled endings** (ٌ ً ٍ, said *-un -an -in*) mark an indefinite word: «عشرةً» is *ten*, «عددٍ» is *a number*. A word with «ال» (*the*) never takes them.
- **Commands end in a silent mark** (ْ): «اكتبْ», *write!* Before «ال» it turns into a kasra (ِ) so the words join smoothly: «اكتبِ العمرَ».
- **The marks are optional.** You may leave them all out. But if you write one, the compiler checks it, and a wrong ending is an error. This is rule ٢-٤ in the [design](التصميم.md).

So the same word changes its ending with its job: «العمرُ» is the subject in lesson 2's first line and «العمرَ» is the object of «اكتبِ» in the next.

## Lesson 1: Printing

The command «اكتبْ» (*write!*) shows what comes after it on the screen. Each sentence with «اكتبْ» starts a new line.

```text
اكتبْ «مرحبًا».
اكتبْ «أنا أتعلّم ياسين».
```

*Write "Hello". Write "I am learning Yasin".*

It prints:

```text
مرحبًا
أنا أتعلّم ياسين
```

**Exercise:** Write a program that prints your name on one line, then «أحبّ العربية» (*I love Arabic*) on the next.

## Lesson 2: Names (variables)

«ليكنْ» (*let … be*) gives a value a name, so you can use the name instead of the value later. «زِدْ» (*increase!*) adds to what the name holds.

```text
ليكنِ العمرُ عشرين.
اكتبِ العمرَ.
زِدِ العمرَ واحدًا.
اكتبِ العمرَ.
```

*Let the age be twenty. Write the age. Increase the age by one. Write the age.*

It prints:

```text
٢٠
٢١
```

**Exercise:** Let «العدّاد» (*the counter*) be ten, increase it by five, then print it.

## Lesson 3: Arithmetic

Add with «مضافًا إليه» (*with … added to it*), subtract with «مطروحًا منه» (*with … subtracted from it*) and multiply with «مضروبًا في» (*multiplied by*).

```text
ليكنِ السعرُ عشرةً، وليكنِ الخصمُ ثلاثةً.
اكتبِ السعرَ مضافًا إليه الخصمُ.
اكتبِ السعرَ مطروحًا منه الخصمُ.
اكتبِ السعرَ مضروبًا في الخصمِ.
```

*Let the price be ten, and let the discount be three. Write the price plus, minus and times the discount.*

It prints:

```text
١٣
٧
٣٠
```

**Exercise:** A room is six long and four wide. Print its area: the length multiplied by the width.

## Lesson 4: Conditions

«إن كان» (*if … is*) checks something. If it is true, the part after «فـ» (*then*) runs; otherwise the part after «وإلا» (*or else*) runs.

```text
ليكنِ العمرُ اثني عشر.
إن كان العمرُ أصغرَ من عشرةٍ فاكتبْ «طفل»، وإلا فاكتبْ «كبير».
```

*Let the age be twelve. If the age is less than ten, write "child"; otherwise write "grown-up".*

It prints:

```text
كبير
```

**Exercise:** Let «الرصيد» (*the balance*) be fifty. If it is greater than a hundred, print «غني» (*rich*); otherwise print «ادّخر أكثر» (*save more*).

## Lesson 5: Counting loops

«لكلِّ عددٍ من … إلى …» (*for each number from … to …*) repeats the command once for each number, and «العددُ» (*the number*) is the number reached each time.

```text
لكلِّ عددٍ من واحدٍ إلى خمسةٍ: اكتبِ العددَ.
```

*For each number from one to five: write the number.*

It prints:

```text
١
٢
٣
٤
٥
```

**Exercise:** Print double each number from one to five.

## Lesson 6: Loops with a condition

«ما دام» (*as long as*) repeats the commands while the condition stays true. «أنقِصْ» (*decrease!*) subtracts from the name, so the counter reaches zero and the loop stops.

```text
ليكنِ العدّادُ ثلاثةً.
ما دام العدّادُ أكبرَ من صفرٍ: اكتبِ العدّادَ، ثم أنقِصِ العدّادَ واحدًا.
```

*Let the counter be three. As long as the counter is greater than zero: write the counter, then decrease it by one.*

It prints:

```text
٣
٢
١
```

**Exercise:** Start the counter at five and decrease it by two each time, as long as it is greater than zero. What is printed?

## Lesson 7: Text

«موصولًا به» (*joined with*) joins one piece of text to another, and «عددُ حروفِ» (*the number of letters of*) counts the letters in a text.

```text
ليكنِ الاسمُ «ياسين».
ليكنِ الترحيبُ «أهلًا يا » موصولًا به الاسمُ.
اكتبِ الترحيبَ.
اكتبْ عددَ حروفِ الاسمِ.
```

*Let the name be "Yasin". Let the greeting be "Welcome, " joined with the name. Write the greeting. Write the number of letters in the name.*

It prints:

```text
أهلًا يا ياسين
٥
```

**Exercise:** Join «صباح الخير يا » (*Good morning, *) with the name «منى» (*Muna*), print the result, then print its number of letters.

## Lesson 8: Lists

A list holds many values under one name. «لكلِّ اسمٍ في …» (*for each name in …*) goes through its items one by one, «ثم» (*then*) puts two commands on the same output line, and «عددُ عناصرِ» (*the number of items of*) counts them.

```text
لتكنِ الأسماءُ قائمةً فيها: «علي»، «منى»، «سارة».
لكلِّ اسمٍ في الأسماءِ: اكتبْ «أهلًا »، ثم اكتبِ الاسمَ.
اكتبْ عددَ عناصرِ الأسماءِ.
```

*Let the names be a list holding "Ali", "Muna", "Sara". For each name: write "Welcome ", then the name. Write how many items the names list has.*

It prints:

```text
أهلًا علي
أهلًا منى
أهلًا سارة
٣
```

**Exercise:** Make a list holding two, four and six, and print the square of each number (the number multiplied by itself).

## Answers to the exercises

Try first, then look. Your answer may have a different shape and still be right.

### Exercise 1

```text
اكتبْ «اسمي ياسين».
اكتبْ «أحبّ العربية».
```

*Write "My name is Yasin". Write "I love Arabic".*

It prints:

```text
اسمي ياسين
أحبّ العربية
```

### Exercise 2

```text
ليكنِ العدّادُ عشرةً.
زِدِ العدّادَ خمسةً.
اكتبِ العدّادَ.
```

*Let the counter be ten. Increase the counter by five. Write the counter.*

It prints:

```text
١٥
```

### Exercise 3

```text
ليكنِ الطولُ ستةً، وليكنِ العرضُ أربعةً.
اكتبِ الطولَ مضروبًا في العرضِ.
```

*Let the length be six, and let the width be four. Write the length multiplied by the width.*

It prints:

```text
٢٤
```

### Exercise 4

```text
ليكنِ الرصيدُ خمسين.
إن كان الرصيدُ أكبرَ من مئةٍ فاكتبْ «غني»، وإلا فاكتبْ «ادّخر أكثر».
```

*Let the balance be fifty. If the balance is greater than a hundred, write "rich"; otherwise write "save more".*

It prints:

```text
ادّخر أكثر
```

### Exercise 5

```text
لكلِّ عددٍ من واحدٍ إلى خمسةٍ: اكتبِ العددَ مضروبًا في اثنين.
```

*For each number from one to five: write the number multiplied by two.*

It prints:

```text
٢
٤
٦
٨
١٠
```

### Exercise 6

```text
ليكنِ العدّادُ خمسةً.
ما دام العدّادُ أكبرَ من صفرٍ: اكتبِ العدّادَ، ثم أنقِصِ العدّادَ اثنين.
```

*Let the counter be five. As long as the counter is greater than zero: write the counter, then decrease it by two.*

It prints:

```text
٥
٣
١
```

### Exercise 7

```text
ليكنِ الاسمُ «منى».
ليكنِ الترحيبُ «صباح الخير يا » موصولًا به الاسمُ.
اكتبِ الترحيبَ.
اكتبْ عددَ حروفِ الترحيبِ.
```

*Let the name be "Muna". Let the greeting be "Good morning, " joined with the name. Write the greeting. Write its number of letters.*

It prints:

```text
صباح الخير يا منى
١٧
```

### Exercise 8

```text
لتكنِ الأعدادُ قائمةً فيها: اثنان، أربعةٌ، ستةٌ.
لكلِّ عددٍ في الأعدادِ: اكتبِ العددَ مضروبًا في العددِ.
```

*Let the numbers be a list holding two, four, six. For each number in the numbers: write the number multiplied by itself.*

It prints:

```text
٤
١٦
٣٦
```

## Next

Change the numbers and text in these programs and see what changes. The [`examples`](../examples) folder has more programs.
