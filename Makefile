CC ?= cc
CPPFLAGS += -Iinclude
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

test-live: system-doctor
	sh tests/test_live.sh
	sh tests/test_actions.sh --check-windows-syntax

clean:
	rm -rf build system-doctor

-include $(objects:.o=.d)
