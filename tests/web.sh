#!/bin/bash
# يشغّل مثال الخادم ويزوره. الاستعمال: make test (ويحتاج curl)
cd "$(dirname "$0")/.." || exit 1
yasin=${YASIN:-build/yasin}
mode=${YASIN_MODE:-شغّل}
if ! command -v curl >/dev/null; then echo "اختبار الويب: لا curl، فتُرك"; exit 0; fi
tmp=$(mktemp -d) || exit 1
pid=
trap '[ -n "$pid" ] && { kill $pid; wait $pid; } 2>/dev/null; rm -rf "$tmp"' EXIT
failed=0
flunk() { failed=$((failed + 1)); echo "✗ ويب ($mode): $1"; [ -z "$2" ] || printf '%s\n' "$2" | sed 's/^/    /'; }

# الأرقام العربية للمنفذ في نص البرنامج.
arabic() { echo "$1" | sed 's/0/٠/g; s/1/١/g; s/2/٢/g; s/3/٣/g; s/4/٤/g; s/5/٥/g; s/6/٦/g; s/7/٧/g; s/8/٨/g; s/9/٩/g'; }

for try in 1 2 3 4 5; do
    port=$((20000 + RANDOM % 20000))
    sed "s/المنفذِ ٨٠٨٠/المنفذِ $(arabic $port)/" examples/٣٣-خادم.يس > "$tmp/خادم.يس"
    "$yasin" "$mode" "$tmp/خادم.يس" > "$tmp/out" 2> "$tmp/err" &
    pid=$!
    for _ in $(seq 100); do
        grep -q "يستقبل" "$tmp/err" && break
        kill -0 $pid 2>/dev/null || break
        sleep 0.1
    done
    grep -q "يستقبل" "$tmp/err" && break
    wait $pid 2>/dev/null; pid=
done
[ -n "$pid" ] || { flunk "لم يبدأ الخادم" "$(cat "$tmp/out" "$tmp/err")"; exit 1; }

url=http://127.0.0.1:$port
get() { curl -s --max-time 10 "$url$1"; }
status() { curl -s --max-time 10 -o /dev/null -w '%{http_code}' "$url$1"; }

[[ $(get /) == *"<h1>أهلًا بك في ياسين</h1><a href='/عن'>"* ]] || flunk "/" "$(get /)"
[[ $(get /%D8%B9%D9%86) == "<p>مرحبًا يا زائرَنا</p>" ]] || flunk "/عن" "$(get /%D8%B9%D9%86)"
[ "$(get /%D8%B9%D8%AF%D8%AF)" = "٤٢" ] || flunk "/عدد" "$(get /%D8%B9%D8%AF%D8%AF)"
[ "$(status /لا-شيء)" = 404 ] || flunk "404"
[[ $(curl -s -D - -o /dev/null "$url/") == *"text/html; charset=utf-8"* ]] || flunk "نوع المحتوى"

# زوار كثيرون معًا.
for i in $(seq 20); do get /%D8%B9%D8%AF%D8%AF > "$tmp/many.$i" & done
wait $(jobs -p | grep -v "^$pid$") 2>/dev/null
for i in $(seq 20); do [ "$(cat "$tmp/many.$i")" = "٤٢" ] || { flunk "زائر $i من ٢٠" "$(cat "$tmp/many.$i")"; break; }; done

# المنفذ المستعمل خطأ قيمة يكتبه البرنامج، ثم ينتهي بلا خطأ تشغيل.
out=$("$yasin" "$mode" "$tmp/خادم.يس" 2>&1); code=$?
[ $code = 0 ] && [[ $out == *"المنفذ مستعمل"* ]] || flunk "المنفذ المستعمل (رمز $code)" "$out"

[ "$failed" = 0 ] && echo "اختبار الويب ($mode): نجح"
[ "$failed" = 0 ]
