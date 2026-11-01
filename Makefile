CC      = cc
CFLAGS  = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic -Werror=implicit-function-declaration -I$(SIGL)/include
LDLIBS  = $(SIGL)/libsigl.a -lm

# sigl is the sibling library; the Makefile builds it if its archive is missing.
SIGL    ?= ../sigl

MODULES  = aa scene
OBJS     = $(MODULES:=.o)
TESTS    = $(MODULES:=_test)

.PHONY: test clean

$(SIGL)/libsigl.a:
	$(MAKE) -C $(SIGL) libsigl.a

aa.o:    aa.c aa.h $(SIGL)/include/sigl.h
scene.o: scene.c scene.h aa.h $(SIGL)/include/sigl.h

%.o: %.c | $(SIGL)/libsigl.a
	$(CC) $(CFLAGS) -c -o $@ $<

# <module>_test compiles <module>.c with -D<MODULE>_TEST (its test block on) and links the other
# modules' plain objects: exactly one main.
%_test: %.c %.h $(OBJS) | $(SIGL)/libsigl.a
	$(CC) $(CFLAGS) -D$(shell echo $* | tr a-z A-Z)_TEST $< $(filter-out $*.o,$(OBJS)) $(LDLIBS) -o $@

test: $(TESTS)
	@for t in $(TESTS); do printf '%s: ' $$t; ./$$t || exit 1; done

clean:
	rm -f $(OBJS) $(TESTS)
