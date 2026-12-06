CC ?= cc
CPPFLAGS += -Iinclude -Ibuild
CFLAGS ?= -O2
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic

objects := $(patsubst src/%.c,build/%.o,$(wildcard src/*.c))

.PHONY: all test test-live clean

all: system-doctor

system-doctor: $(objects)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/%.o: src/%.c Makefile | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build:
	mkdir -p $@

build/test_core: tests/test_core.c build/snapshot.o build/runner.o $(wildcard include/*.h)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(filter %.c %.o,$^) $(LDLIBS)

test: system-doctor build/test_core
	./build/test_core
	sh tests/test_menu.sh
	sh tests/test_diagnosis.sh
	sh tests/test_actions.sh
	sh tests/test_comparison.sh
	sh tests/test_storage.sh
	sh tests/test_batch.sh
	sh tests/test_disk_refresh.sh
	sh tests/test_terminal.sh
	sh tests/test_guided.sh

test-live: system-doctor
	sh tests/test_live.sh
	sh tests/test_actions.sh --check-windows-syntax
	./system-doctor --scan-downloads | awk '/검사 [0-9]+개/ { found=1 } END { if (!found) exit 1; print "실제 Windows 다운로드 읽기 전용 스캔 통과" }'

clean:
	rm -rf build system-doctor

-include $(objects:.o=.d)

build/storage_script.h: windows/storage.ps1 | build
	od -An -v -tu1 $< | awk '{for (i=1; i<=NF; i++) printf "%s,", $$i; print ""}' > $@

build/storage.o: build/storage_script.h

.PHONY: test-recycle-live
test-recycle-live: system-doctor
	./system-doctor --test-recycle-dummy

build/close_app_script.h: windows/close_app.ps1 | build
	od -An -v -tu1 $< | awk '{for (i=1; i<=NF; i++) printf "%s,", $$i; print ""}' > $@

build/actions.o: build/close_app_script.h

.PHONY: test-close-live
test-close-live: system-doctor
	./system-doctor --test-close-dummy

build/programs_script.h: windows/programs.ps1 | build
	od -An -v -tu1 $< | awk '{for (i=1; i<=NF; i++) printf "%s,", $$i; print ""}' > $@

build/programs.o: build/programs_script.h
