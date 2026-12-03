CC ?= cc
CFLAGS ?= -std=gnu11 -O2 -Wall -Wextra -Wpedantic
LDLIBS = -lm
BINS = examples/hello examples/math examples/tools examples/agent examples/codegen tests/test_ai

all: $(BINS)

examples/%: examples/%.c ai.h
	$(CC) $(CFLAGS) -I. -o $@ $< $(LDLIBS)

tests/test_ai: tests/test_ai.c ai.h
	$(CC) $(CFLAGS) -I. -o $@ $< $(LDLIBS)

test: tests/test_ai
	sh tests/run_tests.sh

libcurl:
	$(MAKE) clean
	$(MAKE) CFLAGS="$(CFLAGS) -DAI_USE_LIBCURL" LDLIBS="-lcurl -lm" test

asan:
	$(MAKE) clean
	$(MAKE) CFLAGS="-std=gnu11 -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra" $(BINS)
	sh tests/run_tests.sh

clean:
	rm -f $(BINS)
	rm -rf .ai-cache .ai-test-dir /tmp/ai-test-cache examples/*.dSYM tests/*.dSYM

.PHONY: all test libcurl asan clean
