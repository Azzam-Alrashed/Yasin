// يولّد syntaxes/yasin.tmLanguage.json من قوائم الكلمات في المترجم.
// يقرأ compiler/src/words.c وcompiler/src/parser.c ولا يغيّرهما.
// التشغيل من جذر المشروع: node tools/vscode/generate.js
'use strict';
const fs = require('fs');
const path = require('path');

const root = path.resolve(__dirname, '../..');
const words = fs.readFileSync(path.join(root, 'compiler/src/words.c'), 'utf8');
const parser = fs.readFileSync(path.join(root, 'compiler/src/parser.c'), 'utf8');

const MARKS = '\\u064B-\\u0652\\u0670'; // التنوين والحركات والشدة والسكون والألف الخنجرية
const bare = (s) => s.normalize('NFC').replace(/[ً-ْٰ]/g, '');
const block = (src, start) => {
    const i = src.indexOf(start);
    if (i < 0) throw new Error('لم توجد في المترجم: ' + start);
    return src.slice(i, src.indexOf('};', i));
};
const strings = (text) => [...text.matchAll(/"([^"]*)"/g)].map((m) => m[1]);

// ---- ألفاظ العدد: المدخلات الحرفية ثم ما تولّده الماكروهات ----
const table = block(words, 'static const Numeral numerals[]');
const numerals = new Set();
for (const m of table.matchAll(/\{"([^"]+)", N_/g)) numerals.add(bare(m[1]));
const macro = (name) => [...table.matchAll(new RegExp('^\\s*' + name + '\\(.*$', 'gm'))]
    .flatMap((line) => [...line[0].matchAll(new RegExp(name + '\\(([^)]*)\\)', 'g'))].map((c) => strings(c[1])));
for (const [stem] of macro('TENS')) ['ون', 'ين'].forEach((e) => numerals.add(bare(stem) + e));
for (const [w] of macro('HUNDRED')) {
    const s = bare(w);
    ['ة', 'تان', 'تين', 'تا', 'تي'].forEach((e) => numerals.add(s + e));
    ['ثلاث', 'أربع', 'خمس', 'ست', 'سبع', 'ثمان', 'ثماني', 'تسع'].forEach((u) => numerals.add(u + s + 'ة'));
}
for (const [word, plural] of macro('SCALE')) {
    const s = bare(word);
    [s, bare(plural), s + 'ان', s + 'ين'].forEach((x) => numerals.add(x));
}

// ---- الأفعال والكلمات المحجوزة ----
const verbs = new Set(strings(block(parser, 'verbs[] = {')).map(bare));
verbs.add('اسأل'); // أمر الإدخال، في قائمة المحجوزات
const reserved = strings(block(parser, 'static bool is_reserved')).map(bare);
const control = new Set(['إن', 'إذا', 'وإلا', 'إلا', 'كان', 'كانت', 'لكل', 'ما', 'دام', 'دامت', 'ثم', 'من', 'إلى', 'على', 'أو', 'غير', 'لا']);
const keywords = reserved.filter((w) => control.has(w));
const others = reserved.filter((w) => !control.has(w) && !verbs.has(w));

// كل حرف يجوز أن تتبعه حركات، لأن التشكيل اختياري.
const letters = (w) => [...w].map((c) => c.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + '[' + MARKS + ']*').join('');
const alt = (list) => [...new Set(list)].sort((a, b) => b.length - a.length).map(letters).join('|');
const before = '(?<![\\p{L}' + MARKS + '])';
const after = '(?![\\p{L}' + MARKS + '])';
// الأفعال والأدوات قد تسبقها واو العطف أو فاء الجواب، والعدد قد تلحقه ألف التنوين.
const prefix = '(?:[وف][' + MARKS + ']*)?';
const word = (list, extra = '') => before + prefix + '(?:' + alt(list) + ')' + extra + after;

const grammar = {
    $schema: 'https://raw.githubusercontent.com/martinring/tmlanguage/master/tmlanguage.json',
    name: 'Yasin',
    scopeName: 'source.yasin',
    comment: 'مولَّد بـ generate.js، فلا تعدّله يدويًّا.',
    patterns: [
        { name: 'string.quoted.other.yasin', begin: '«', end: '»' },
        { name: 'constant.numeric.yasin', match: '[0-9٠-٩]+' },
        { name: 'keyword.other.command.yasin', match: word([...verbs]) },
        { name: 'keyword.control.yasin', match: word(keywords) },
        { name: 'constant.numeric.word.yasin', match: word([...numerals], '(?:ا[' + MARKS + ']*)?') },
        { name: 'keyword.operator.yasin', match: word(others) },
        { name: 'punctuation.separator.yasin', match: '[.،:]' },
    ],
};
// يدعم محرك VS Code ‏\p{L} في التعابير؛ ولا يدعم العلم u، فلا حاجة إليه.
const out = path.join(__dirname, 'syntaxes/yasin.tmLanguage.json');
fs.mkdirSync(path.dirname(out), { recursive: true });
fs.writeFileSync(out, JSON.stringify(grammar, null, 2) + '\n');
console.log(`${verbs.size} أفعال، ${keywords.length} أدوات، ${numerals.size} ألفاظ عدد، ${others.length} كلمات أخرى`);
