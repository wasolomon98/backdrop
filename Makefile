# hamlet: first-cut true-sim village (STYLE B1 to B10, C G3 and G5).
# GNU make only (B9). The binary lands in bin/, which is ignored (B7).
# There is no install target: building into bin/ is local only (B6).
.DEFAULT_GOAL := all

CC     = cc
CFLAGS = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic \
         -Werror=implicit-function-declaration

# hamlet_dump.c and hamlet_sha256.c are the CLI's own: vigil vendors
# neither, and only the dump needs libm (vigil's drift formula).
SRC = hamlet.c hamlet_world.c hamlet_roll.c hamlet_view.c hamlet_defs.c hamlet_dump.c hamlet_sha256.c
HDR = hamlet_world.h hamlet_roll.h hamlet_view.h hamlet_defs.h hamlet_dump.h hamlet_sha256.h
LDLIBS = -lm
# The batch runner: one file of its own over the library. Not vendored.
BATCH_SRC = tools/batch.c hamlet_world.c hamlet_roll.c hamlet_view.c hamlet_defs.c
EMBED = hamlet_defs_embed.h
DEFS_TXT = defs/categories.txt defs/kinds.txt defs/flags.txt \
           defs/materials.txt defs/tiles.txt defs/feats.txt defs/callings.txt

all: bin/hamlet bin/hamlet-batch

bin:
	mkdir -p bin

$(EMBED): $(DEFS_TXT) scripts/embed_defs.py
	python3 scripts/embed_defs.py defs $@

bin/hamlet: $(SRC) $(HDR) $(EMBED) | bin
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)

bin/hamlet-batch: $(BATCH_SRC) $(HDR) $(EMBED) | bin
	$(CC) $(CFLAGS) -I. -o $@ $(BATCH_SRC)

test: all
	sh test.sh

# Optional; not part of make test. The numbers of the first 200 seeds,
# into out/batch/, which is ignored.
batch: bin/hamlet-batch
	mkdir -p out/batch
	bin/hamlet-batch --seeds 1..200 -j 4 --rows out/batch/rows.tsv \
		--reports out/batch/reports.tsv > out/batch/summary.txt
	cat out/batch/summary.txt

# Optional; not part of make test. Memory-handling review under ASan (STYLE T6).
sanitize: bin $(EMBED)
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic \
		-Werror=implicit-function-declaration \
		-fsanitize=address,undefined -fno-omit-frame-pointer \
		-o bin/hamlet-sanitize $(SRC) $(LDLIBS)
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic \
		-Werror=implicit-function-declaration \
		-fsanitize=address,undefined -fno-omit-frame-pointer \
		-I. -o bin/hamlet-batch-sanitize $(BATCH_SRC)
	BIN=bin/hamlet-sanitize BATCH=bin/hamlet-batch-sanitize sh test.sh

check:
	@command -v $(CC) >/dev/null || { echo "make: no C compiler ($(CC))" >&2; exit 1; }
	@echo "make: dependencies present"

clean:
	rm -f bin/hamlet bin/hamlet-sanitize bin/hamlet-batch \
		bin/hamlet-batch-sanitize $(EMBED)

.PHONY: all test batch sanitize check clean
