# hamlet: first-cut true-sim village (STYLE B1 to B10, C G3 and G5).
# GNU make only (B9). The binary lands in bin/, which is ignored (B7).
# There is no install target: building into bin/ is local only (B6).
.DEFAULT_GOAL := all

CC     = cc
CFLAGS = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic \
         -Werror=implicit-function-declaration

# hamlet_dump.c and hamlet_sha256.c are the CLI's own: vigil vendors
# neither, and only the dump needs libm (vigil's drift formula).
SRC = hamlet.c hamlet_world.c hamlet_view.c hamlet_defs.c hamlet_dump.c hamlet_sha256.c
HDR = hamlet_world.h hamlet_view.h hamlet_defs.h hamlet_dump.h hamlet_sha256.h
LDLIBS = -lm
EMBED = hamlet_defs_embed.h
DEFS_TXT = defs/categories.txt defs/kinds.txt defs/flags.txt \
           defs/materials.txt defs/tiles.txt defs/feats.txt defs/callings.txt

all: bin/hamlet

bin:
	mkdir -p bin

$(EMBED): $(DEFS_TXT) scripts/embed_defs.py
	python3 scripts/embed_defs.py defs $@

bin/hamlet: $(SRC) $(HDR) $(EMBED) | bin
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

test: all
	sh test.sh

# Optional; not part of make test. Memory-handling review under ASan (STYLE T6).
sanitize: bin $(EMBED)
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic \
		-Werror=implicit-function-declaration \
		-fsanitize=address,undefined -fno-omit-frame-pointer \
		-o bin/hamlet-sanitize $(SRC) $(LDLIBS)
	BIN=bin/hamlet-sanitize sh test.sh

check:
	@command -v $(CC) >/dev/null || { echo "make: no C compiler ($(CC))" >&2; exit 1; }
	@echo "make: dependencies present"

clean:
	rm -f bin/hamlet bin/hamlet-sanitize $(EMBED)

.PHONY: all test sanitize check clean
