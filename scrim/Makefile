# Scrim, the nested compositor. C99. `make test` does not open a display.
# `make host` builds the wayland client. Do not run it from a test.
CC      ?= gcc
CFLAGS  ?= -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration -O2 -D_POSIX_C_SOURCE=200809L
SIGL    ?= ../../sigl
CPPFLAGS += -Iinclude -I../prims/include -I../tiller/include -I$(SIGL)/include -I..
SIGL_A  ?= $(SIGL)/libsigl.a
SRC = src/comp.c src/backend_headless.c src/backend_wayland.c src/slice1.c src/slice2.c ../tiller/src/tiller.c
DRAW = ../scene.c ../prims/src/prims.c ../prims/src/grid.c ../prims/src/png.c

.PHONY: test sanitize host clean house-gif

test: test_route test_comp
	./test_route
	./test_comp

test_route: test/route.c src/comp.c ../tiller/src/tiller.c ../prims/src/prims.c ../prims/src/grid.c \
	include/comp.h include/comp_route.h ../tiller/include/tiller.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ test/route.c src/comp.c ../tiller/src/tiller.c \
	  ../prims/src/prims.c ../prims/src/grid.c -lm

test_comp: test/test.c $(SRC) $(DRAW) include/comp.h include/comp_route.h include/comp_slice2.h \
	../tiller/include/tiller.h $(SIGL_A)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ test/test.c $(SRC) $(DRAW) $(SIGL_A) -lm -lz

$(SIGL_A):
	$(MAKE) -C $(SIGL) libsigl.a

sanitize:
	$(CC) -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration \
	  -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
	  -D_POSIX_C_SOURCE=200809L $(CPPFLAGS) -o test_comp_san test/test.c $(SRC) $(DRAW) $(SIGL_A) -lm -lz
	./test_comp_san

# Explicit only. Never a dependency of `test`.
PROTO = gen/xdg-shell-protocol.c gen/xdg-decoration-protocol.c
host: comp_host

gen/xdg-shell-protocol.c gen/xdg-shell-client-protocol.h:
	mkdir -p gen
	wayland-scanner client-header /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml gen/xdg-shell-client-protocol.h
	wayland-scanner private-code /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml gen/xdg-shell-protocol.c

gen/xdg-decoration-protocol.c gen/xdg-decoration-client-protocol.h:
	mkdir -p gen
	wayland-scanner client-header /usr/share/wayland-protocols/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml gen/xdg-decoration-client-protocol.h
	wayland-scanner private-code /usr/share/wayland-protocols/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml gen/xdg-decoration-protocol.c

comp_host: src/host.c $(PROTO) $(SRC) $(DRAW) $(SIGL_A)
	$(CC) -std=c99 -Wall -Wextra -Wno-unused-parameter -O2 -D_POSIX_C_SOURCE=200809L \
	  -Iinclude -I../prims/include -I../tiller/include -I$(SIGL)/include -I.. -Igen \
	  -o $@ src/host.c $(PROTO) $(SRC) $(DRAW) $(SIGL_A) -lm -lz -lwayland-client

# Raw frames, then a 256-colour GIF with the house grays reserved. Not part of test.
HOUSE_DRAW = src/comp.c ../tiller/src/tiller.c ../scene.c ../prims/src/prims.c ../prims/src/grid.c
house-gif: tools/house_gif

tools/house_gif: tools/house_gif.c $(HOUSE_DRAW) $(SIGL_A)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ tools/house_gif.c $(HOUSE_DRAW) $(SIGL_A) -lm

clean:
	rm -f test_comp test_comp_san test_route comp_host tools/house_gif
