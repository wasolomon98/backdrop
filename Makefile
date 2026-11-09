CC      = cc
CFLAGS  = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic -Werror=implicit-function-declaration -I$(SIGL)/include
LDLIBS  = $(SIGL)/libsigl.a -lm

# sigl is the sibling library; the Makefile builds it if its archive is missing.
SIGL    ?= ../sigl

MODULES  = scene
PROGRAMS = backdrop p6png
TOOLS    = canvas_sample choreograph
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

test: $(TESTS) $(PROGRAMS) $(TOOLS) pfp-test choreograph-test
	@for t in $(TESTS); do printf '%s: ' $$t; ./$$t || exit 1; done
	@sh test.sh

# The whole sheet again with every module, program and the driver's pipeline under ASan and UBSan.
# Leaves nothing sanitized behind.
sanitize:
	$(MAKE) clean
	$(MAKE) test CC='cc -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer'
	$(MAKE) clean

clean:
	rm -f $(OBJS) $(TESTS) $(PROGRAMS) $(TOOLS) backdrop.o p6png.o canvas_sample.o pfp pfp_sanitize_test

# Offline canvas write for a profile panel. Not the backdrop program:
# `make pfp-panel` builds ./pfp, then `./pfp --pfp MODE -o PANEL.gif`.
pfp: pfp.c scene.o $(SIGL)/libsigl.a scene.h
	$(CC) $(CFLAGS) -o $@ pfp.c scene.o $(LDLIBS)

.PHONY: pfp-panel
pfp-panel: pfp

choreograph: choreograph.c scene.o $(SIGL)/libsigl.a scene.h
	$(CC) $(CFLAGS) -o $@ choreograph.c scene.o $(LDLIBS)

.PHONY: choreograph-test
choreograph-test: choreograph
	sh choreograph_test.sh

.PHONY: pfp-test
pfp-test: pfp
	sh pfp_test.sh

# Compile the whole export path, including sigl, under ASan/UBSan without
# replacing ordinary build products. Pillow remains a test-only dependency.
PFP_SAN = -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer
pfp_sanitize_test: pfp.c scene.c scene.h $(wildcard $(SIGL)/src/*.c) $(wildcard $(SIGL)/src/*.h) $(SIGL)/include/sigl.h
	$(CC) $(CFLAGS) -g $(PFP_SAN) -o $@ pfp.c scene.c $(wildcard $(SIGL)/src/*.c) -lm

.PHONY: pfp-sanitize-test
pfp-sanitize-test: pfp_sanitize_test
	PFP=./pfp_sanitize_test sh pfp_test.sh
