# Tiller. Input routing. C99. The tests do not open a display or a seat.
CC      ?= gcc
CFLAGS  ?= -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration -O2 -D_POSIX_C_SOURCE=200809L
CPPFLAGS += -Iinclude

.PHONY: test sanitize clean

test: test_tiller
	./test_tiller

test_tiller: test/test.c src/tiller.c src/libinput_stub.c include/tiller.h include/tiller_libinput.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ test/test.c src/tiller.c src/libinput_stub.c

sanitize:
	$(CC) -std=c99 -pedantic -Wall -Wextra -Werror=implicit-function-declaration \
	  -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer \
	  -D_POSIX_C_SOURCE=200809L $(CPPFLAGS) -o test_tiller_san test/test.c src/tiller.c src/libinput_stub.c
	./test_tiller_san

clean:
	rm -f test_tiller test_tiller_san
