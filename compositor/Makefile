# Nested compositor core. C99. Does not open a display.
# Not the backdrop program, and not linked into it.
CC      ?= gcc
CFLAGS  ?= -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration -O2 -D_POSIX_C_SOURCE=200809L
CPPFLAGS += -Iinclude -I../prims/include
SRC = src/comp.c src/backend_headless.c src/backend_wayland.c src/slice1.c

.PHONY: test sanitize clean

test: test_comp
	./test_comp

test_comp: test/test.c $(SRC) include/comp.h include/comp_backend.h include/comp_slice1.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ test/test.c $(SRC) ../prims/src/png.c -lz

sanitize:
	$(CC) -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration \
	  -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
	  -D_POSIX_C_SOURCE=200809L $(CPPFLAGS) -o test_comp_san test/test.c $(SRC) ../prims/src/png.c -lz
	./test_comp_san

clean:
	rm -f test_comp test_comp_san
