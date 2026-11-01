CC      = cc
CFLAGS  = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic -Werror=implicit-function-declaration -I$(SIGL)/include
LDLIBS  = $(SIGL)/libsigl.a -lm

# sigl is the sibling library; the Makefile builds it if its archive is missing.
SIGL    ?= ../sigl

MODULES  = scene
PROGRAMS = backdrop p6png
TOOLS    = canvas_sample
OBJS     = $(MODULES:=.o)
TESTS    = $(MODULES:=_test)

.PHONY: all test sanitize clean

all: $(PROGRAMS)

$(SIGL)/libsigl.a:
	$(MAKE) -C $(SIGL) libsigl.a

scene.o:    scene.c scene.h $(SIGL)/include/sigl.h
backdrop.o: backdrop.c scene.h $(SIGL)/include/sigl.h
canvas_sample.o: canvas_sample.c $(SIGL)/include/sigl.h
p6png.o:    p6png.c

%.o: %.c | $(SIGL)/libsigl.a
	$(CC) $(CFLAGS) -c -o $@ $<

backdrop: backdrop.o scene.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

p6png: p6png.o
	$(CC) $(CFLAGS) -o $@ $^ -lz

# a test tool: reads the shared canvas as a presenter does (test.sh uses it), not part of `make`
canvas_sample: canvas_sample.o
	$(CC) $(CFLAGS) -o $@ $^ $(LDLIBS)

# <module>_test compiles <module>.c with -D<MODULE>_TEST (its test block on) and links the other
# modules' plain objects: exactly one main.
%_test: %.c %.h $(OBJS) | $(SIGL)/libsigl.a
	$(CC) $(CFLAGS) -D$(shell echo $* | tr a-z A-Z)_TEST $< $(filter-out $*.o,$(OBJS)) $(LDLIBS) -o $@

test: $(TESTS) $(PROGRAMS) $(TOOLS)
	@for t in $(TESTS); do printf '%s: ' $$t; ./$$t || exit 1; done
	@sh test.sh

# The whole sheet again with every module, program and the driver's pipeline under ASan and UBSan.
# Leaves nothing sanitized behind.
sanitize:
	$(MAKE) clean
	$(MAKE) test CC='cc -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer'
	$(MAKE) clean

clean:
	rm -f $(OBJS) $(TESTS) $(PROGRAMS) $(TOOLS) backdrop.o p6png.o canvas_sample.o
