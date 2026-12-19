CC ?= cc
CFLAGS ?= -O2 -g
override CFLAGS += -std=gnu11 -Wall -Wextra

SRC := $(wildcard compiler/src/*.c)
OBJ := $(SRC:compiler/src/%.c=build/%.o) build/runtime.o

build/yasin: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ)

build/%.o: compiler/src/%.c compiler/src/yasin.h build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

# بيئة التشغيل نص داخل المترجم، فلا يحتاج إلى ملفات بجانبه.
build/runtime.c: runtime/yasin_runtime.c | build
	{ echo 'const char runtime_source[] =' && sed 's/\\/\\\\/g; s/"/\\"/g; s/^/"/; s/$$/\\n"/' $< && echo ';'; } > $@

build/runtime.o: build/runtime.c build/flags
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p $@

test: build/yasin
	tests/run.sh
	YASIN_MODE=نفّذ tests/run.sh
	$(CC) $(CFLAGS) -o build/api tests/api.c $(filter-out build/main.o,$(OBJ)) && build/api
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
