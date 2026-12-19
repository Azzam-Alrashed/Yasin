CC ?= cc
CFLAGS ?= -O2 -g
override CFLAGS += -std=gnu11 -Wall -Wextra

SRC := $(wildcard compiler/src/*.c)
# الشبكة تُبنى في المترجم للتشغيل المباشر، وتُضمَّن نصًّا في البرامج التي تخدم صفحات.
NET_LIB := tcp http server static template
NET_OBJ := $(NET_LIB:%=build/net_%.o)
OBJ := $(SRC:compiler/src/%.c=build/%.o) build/runtime.o build/web.o build/net_source.o $(NET_OBJ)

build/yasin: $(OBJ)
	$(CC) $(CFLAGS) -pthread -o $@ $(OBJ)

build/net_%.o: runtime/net/%.c runtime/net/yasin_net.h runtime/net/internal.h build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

build/net_source.c: runtime/net/yasin_net.h runtime/net/internal.h $(NET_LIB:%=runtime/net/%.c) | build
	{ echo 'const char net_source[] =' && cat $^ | grep -v '^#include "' | sed 's/\\/\\\\/g; s/"/\\"/g; s/^/"/; s/$$/\\n"/' && echo ';'; } > $@

build/net_source.o: build/net_source.c build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

build/%.o: compiler/src/%.c compiler/src/yasin.h build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

# بيئة التشغيل نص داخل المترجم، فلا يحتاج إلى ملفات بجانبه.
build/runtime.c: runtime/yasin_runtime.c | build
	{ echo 'const char runtime_source[] =' && sed 's/\\/\\\\/g; s/"/\\"/g; s/^/"/; s/$$/\\n"/' $< && echo ';'; } > $@

build/web.c: runtime/yasin_web.c | build
	{ echo 'const char web_source[] =' && sed 's/\\/\\\\/g; s/"/\\"/g; s/^/"/; s/$$/\\n"/' $< && echo ';'; } > $@

build/web.o: build/web.c build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

build/runtime.o: build/runtime.c build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p $@

test: build/yasin
	tests/run.sh
	YASIN_MODE=نفّذ tests/run.sh
	tests/web.sh
	YASIN_MODE=نفّذ tests/web.sh
	$(CC) $(CFLAGS) -pthread -o build/api tests/api.c $(filter-out build/main.o,$(OBJ)) && build/api
	$(MAKE) net-test

# شبكة ياسين (الخطوات ٨–١١)، مكتبة C مستقلة إلى أن تُعرض في اللغة.
NET_SRC := $(wildcard runtime/net/*.c)
net-test: $(NET_SRC) runtime/net/yasin_net.h | build
	$(CC) $(CFLAGS) -pthread -o build/net_test $(NET_SRC) && build/net_test

# التثبيت: المترجم ملف واحد، وبيئة التشغيل مضمّنة فيه.
# ويحتاج عند التشغيل إلى مترجم C (cc أو ما في CC) لأمرَي شغّل وابنِ.
PREFIX ?= /usr/local
install: build/yasin
	mkdir -p $(DESTDIR)$(PREFIX)/bin
	cp build/yasin $(DESTDIR)$(PREFIX)/bin/yasin
	chmod 755 $(DESTDIR)$(PREFIX)/bin/yasin

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/yasin

clean:
	rm -rf build

# يتغير هذا الملف إذا تغيرت الخيارات، فيُعاد البناء.
build/flags: FORCE | build
	@echo '$(CC) $(CFLAGS)' | cmp -s - $@ || echo '$(CC) $(CFLAGS)' > $@

FORCE:

.DELETE_ON_ERROR:
.PHONY: test net-test install uninstall clean FORCE
