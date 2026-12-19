#!/bin/bash
# يشغّل كل الاختبارات. الاستعمال: make test
#   tests/accept/*.يس  برنامج مقبول، وناتجه المنتظر في الملف المجاور .ناتج
#   tests/reject/*.txt برنامج مرفوض في كل سطر، وبعد ⇐ جزء من رسالته
#   tests/warn/*.txt   مثله، لكنه مقبول مع تنبيه
#   tests/units/       ملفات يستعمل بعضها بعضًا. ما بجانبه .رسالة فمرفوض، وفيها جزء من رسالته
# كل برنامج مقبول يُفحص أيضًا بلا تشكيل، ويجب أن تبقى شجرته وناتجه كما هما.
cd "$(dirname "$0")/.." || exit 1
yasin=${YASIN:-build/yasin}
mode=${YASIN_MODE:-شغّل} # أو نفّذ: التشغيل المباشر
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
passed=0 failed=0

pass() { passed=$((passed + 1)); }
flunk() { failed=$((failed + 1)); echo "✗ $1"; [ -z "$2" ] || printf '%s\n' "$2" | sed 's/^/    /'; }

# يحذف الحركات خارج النصوص.
strip() { perl -CSD -Mutf8 -pe 's/(«[^»]*»)|[\x{064B}-\x{0652}]/$1 \/\/ ""/ge' "$1"; }

accept() { # الملف، الناتج المنتظر
    local out plain
    if ! "$yasin" "$mode" "$1" >"$tmp/out" 2>"$tmp/err"; then flunk "$1" "$(cat "$tmp/err")"; return; fi
    if ! out=$(diff "$2" "$tmp/out"); then flunk "$1: ناتج مختلف" "$out"; return; fi
    # بجانب الأصل، لتُفهم أسماء الملفات المستعملة من مجلده.
    plain="$(dirname "$1")/.بلا-تشكيل-$$.يس"
    strip "$1" > "$plain"
    plain=$("$yasin" شجرة "$plain" 2>&1; rm -f "$plain")
    if [ "$plain" != "$("$yasin" شجرة "$1" 2>&1)" ]; then flunk "$1: اختلفت الشجرة بلا تشكيل" "$plain"; return; fi
    pass
}

for f in tests/accept/*.يس; do accept "$f" "${f%.يس}.ناتج"; done
for f in tests/examples/*.ناتج; do accept "examples/$(basename "$f" .ناتج).يس" "$f"; done

messages() { # المجلد، رمز الخروج المنتظر
    local line program expected out code
    while IFS= read -r line || [ -n "$line" ]; do
        case $line in ''|'#'*) continue ;; esac
        program=${line%% ⇐ *} expected=${line##* ⇐ }
        printf '%s\n' "$program" > "$tmp/case.يس"
        out=$("$yasin" شجرة "$tmp/case.يس" 2>&1 >/dev/null); code=$?
        if [ "$code" != "$2" ]; then flunk "$program: رمز الخروج $code" "$out"
        elif [[ $out != *"$expected"* ]]; then flunk "$program: المنتظر «$expected»" "$out"
        else pass; fi
    done < <(for f in "$1"/*.txt; do cat "$f"; echo; done)
}
messages tests/reject 1
messages tests/warn 0

# ملفات مرفوضة يستعمل بعضها بعضًا
for f in tests/units/*.رسالة; do
    program=${f%.رسالة}.يس expected=$(cat "$f")
    out=$("$yasin" شجرة "$program" 2>&1 >/dev/null); code=$?
    if [ "$code" != 1 ]; then flunk "$program: رمز الخروج $code" "$out"
    elif [[ $out != *"$expected"* ]]; then flunk "$program: المنتظر «$expected»" "$out"
    else pass; fi
done

# أخطاء التشغيل
while IFS= read -r line || [ -n "$line" ]; do
    printf '%s\n' "${line%% ⇐ *}" > "$tmp/case.يس"
    out=$("$yasin" "$mode" "$tmp/case.يس" 2>&1); code=$?
    if [ $code != 1 ] || [[ $out != *"${line##* ⇐ }"* ]]; then flunk "$line" "$out"; else pass; fi
done < tests/runtime.txt

echo "نجح $passed، وفشل $failed"
[ "$failed" = 0 ]
