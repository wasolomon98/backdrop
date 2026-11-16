# hamlet: first-cut true-sim village (STYLE B1 to B10, C G3 and G5).
# GNU make only (B9). The binary lands in bin/, which is ignored (B7).
# There is no install target: building into bin/ is local only (B6).
.DEFAULT_GOAL := all

CC     = cc
CFLAGS = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic \
         -Werror=implicit-function-declaration

SRC = hamlet.c hamlet_world.c hamlet_view.c hamlet_defs.c
HDR = hamlet_world.h hamlet_view.h hamlet_defs.h

all: bin/hamlet

bin:
	mkdir -p bin

bin/hamlet: $(SRC) $(HDR) | bin
	$(CC) $(CFLAGS) -o $@ $(SRC)

test: all
	sh test.sh

# Optional; not part of make test. Memory-handling review under ASan (STYLE T6).
sanitize: bin
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic \
		-Werror=implicit-function-declaration \
		-fsanitize=address,undefined -fno-omit-frame-pointer \
		-o bin/hamlet-sanitize $(SRC)
	BIN=bin/hamlet-sanitize sh test.sh

check:
	@command -v $(CC) >/dev/null || { echo "make: no C compiler ($(CC))" >&2; exit 1; }
	@echo "make: dependencies present"

clean:
	rm -f bin/hamlet bin/hamlet-sanitize

.PHONY: all test sanitize check clean
