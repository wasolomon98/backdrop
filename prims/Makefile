# prims: recorded draws, span raster, grid ladder.
# Not the backdrop program. C99, no nested functions, no Blocks.
CC      ?= gcc
CFLAGS  ?= -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration -O2 -D_POSIX_C_SOURCE=200809L
CPPFLAGS += -Iinclude
LDFLAGS ?=
LDLIBS  ?= -lm

SRC = src/prims.c src/grid.c src/png.c

ifeq ($(wildcard gen/berkeley_plus.h),)
else
CPPFLAGS += -DPRIMS_HAVE_PLUS -Igen
endif

.PHONY: all test sanitize demo bench clean

all: test_prims demo_prims

test_prims: test/test.c $(SRC)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ test/test.c $(SRC) $(LDLIBS) -lz

demo_prims: src/demo.c $(SRC)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ src/demo.c $(SRC) $(LDLIBS) -lz

test: test_prims
	./test_prims

demo: demo_prims
	./demo_prims

sanitize:
	$(CC) -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration \
	  -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
	  -D_POSIX_C_SOURCE=200809L $(CPPFLAGS) -o test_prims_san test/test.c $(SRC) -lm -lz
	./test_prims_san

bench_prims: src/bench.c src/bench_rast.c src/grid.c include/prims.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ src/bench.c src/bench_rast.c src/grid.c $(LDLIBS)

clean:
	rm -f test_prims test_prims_san demo_prims bench_prims bench_gcc_* bench_clang_*
