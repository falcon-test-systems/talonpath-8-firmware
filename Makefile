CC ?= cc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Werror -pedantic

.PHONY: all test test-sanitize target clean
all: test

build/test_core: firmware/core/talon.c firmware/core/talon.h tests/test_core.c
	mkdir -p build
	$(CC) $(CFLAGS) -Ifirmware/core firmware/core/talon.c tests/test_core.c -o $@

test: build/test_core
	./build/test_core
	python3 tests/test_cli.py

test-sanitize:
	mkdir -p build
	$(CC) -std=c99 -g -O1 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer -Ifirmware/core firmware/core/talon.c tests/test_core.c -o build/test_core_sanitize
	ASAN_OPTIONS=detect_leaks=0 ./build/test_core_sanitize

target:
	$(MAKE) -C firmware/avr

clean:
	rm -rf build
	$(MAKE) -C firmware/avr clean
