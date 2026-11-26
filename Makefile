# hamlet: first-cut true-sim village (STYLE B1 to B10, C G3 and G5).
# GNU make only (B9). The binary lands in bin/, which is ignored (B7).
# There is no install target: building into bin/ is local only (B6).
.DEFAULT_GOAL := all

CC     = cc
CFLAGS = -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic \
         -Werror=implicit-function-declaration

# hamlet_dump.c and hamlet_sha256.c are the CLI's own: vigil vendors
# neither, and only the dump needs libm (vigil's drift formula).
# The plate (request E1-01) is a second world beside the old one:
# hamlet_tables.c and what follows it on the line. Its ground is
# athanor's box of chunks, vendored unchanged as vendor/athanor/chunk.c
# (see SOURCE.md there). The sheet reads this line as it is written,
# so it names every file and uses no other variable.
SRC = hamlet.c hamlet_world.c hamlet_roll.c hamlet_view.c hamlet_defs.c hamlet_dump.c hamlet_sha256.c hamlet_tables.c hamlet_ground.c hamlet_path.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c hamlet_plate_cli.c vendor/athanor/chunk.c
HDR = hamlet_world.h hamlet_roll.h hamlet_view.h hamlet_defs.h hamlet_dump.h hamlet_sha256.h hamlet_tables.h hamlet_ground.h hamlet_path.h hamlet_plate.h hamlet_matter.h hamlet_fell.h hamlet_hinge.h hamlet_skill.h hamlet_plate_in.h hamlet_plate_cli.h vendor/athanor/chunk.h
LDLIBS = -lm
# hamlet's own sources hold no assert, and the sheet checks that, so
# NDEBUG reaches only athanor's chunk.c: its five asserts guard
# arguments that hamlet's caller checks itself, and library code may
# not end the process.
VENDOR_FLAGS = -DNDEBUG
# The batch runner: one file of its own over the library. Not vendored.
BATCH_SRC = tools/batch.c tools/batch_plate.c hamlet_world.c hamlet_roll.c hamlet_view.c hamlet_defs.c hamlet_sha256.c hamlet_tables.c hamlet_ground.c hamlet_path.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c vendor/athanor/chunk.c
BATCH_HDR = tools/batch_plate.h tools/plate_check.h
EMBED = hamlet_defs_embed.h
TEMBED = hamlet_tables_embed.h
DEFS_TXT = defs/categories.txt defs/kinds.txt defs/flags.txt \
           defs/materials.txt defs/tiles.txt defs/feats.txt defs/callings.txt
PLATE_TXT = defs/world.txt defs/time.txt defs/forms.txt defs/nodes.txt \
            defs/verbs.txt defs/editions.txt defs/marks.txt

all: bin/hamlet bin/hamlet-batch

bin:
	mkdir -p bin

# One run of the script writes both headers; each names the other's
# tables as well, so a change to any table makes both again.
$(EMBED) $(TEMBED): $(DEFS_TXT) $(PLATE_TXT) scripts/embed_defs.py
	python3 scripts/embed_defs.py defs $(EMBED) $(TEMBED)

bin/hamlet: $(SRC) $(HDR) $(EMBED) $(TEMBED) | bin
	$(CC) $(CFLAGS) $(VENDOR_FLAGS) -o $@ $(SRC) $(LDLIBS)

bin/hamlet-batch: $(BATCH_SRC) $(BATCH_HDR) $(HDR) $(EMBED) $(TEMBED) | bin
	$(CC) $(CFLAGS) $(VENDOR_FLAGS) -I. -Itools -o $@ $(BATCH_SRC) $(LDLIBS)

test: all
	sh test.sh

# Optional; not part of make. The plate in the round (request E1-01a):
# tools/plate_draw.c draws it through sigl, a sibling house library,
# and hamlet-view sends the frames where sigl can reach. Needs sigl
# built beside this repository (make -C ../sigl libsigl.a), or where
# SIGL says (make view SIGL=$$HOME/code/sigl, as from a worktree);
# nothing else here needs it, and vigil links none of this.
SIGL ?= ../sigl
VIEW_SRC = tools/plate_view.c tools/plate_draw.c hamlet_roll.c hamlet_defs.c hamlet_sha256.c hamlet_tables.c hamlet_ground.c hamlet_path.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c vendor/athanor/chunk.c
view: bin/hamlet-view

bin/hamlet-view: $(VIEW_SRC) tools/plate_draw.h $(HDR) $(EMBED) $(TEMBED) $(SIGL)/libsigl.a | bin
	$(CC) $(CFLAGS) $(VENDOR_FLAGS) -I. -Itools -I$(SIGL)/include -o $@ $(VIEW_SRC) $(SIGL)/libsigl.a $(LDLIBS)

# Optional; not part of make test. A linkable plate plus plate_draw,
# including plate_draw_rect, for a host that draws the plate into a
# sub-rectangle. SIGL as for view. Not vendored, not part of make test.
PLATE_LIB_SRC = tools/plate_draw.c hamlet_roll.c hamlet_defs.c hamlet_sha256.c \
	hamlet_tables.c hamlet_ground.c hamlet_path.c hamlet_plate_matter.c \
	hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c \
	hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c \
	hamlet_plate_text.c vendor/athanor/chunk.c
PLATE_LIB_OBJ = $(PLATE_LIB_SRC:%.c=bin/lib/%.o)

bin/lib/%.o: %.c $(HDR) tools/plate_draw.h $(EMBED) $(TEMBED) | bin
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(VENDOR_FLAGS) -I. -Itools -I$(SIGL)/include -c -o $@ $<

bin/libhamlet_plate.a: $(PLATE_LIB_OBJ)
	ar rcs $@ $(PLATE_LIB_OBJ)

# Optional; not part of make test. plate_draw_rect on a canvas with a
# sentinel surround, against the sibling sigl archive.
bin/plate_draw_rect_test: test/plate_draw_rect.c bin/libhamlet_plate.a \
		tools/plate_draw.h $(HDR) $(EMBED) $(TEMBED) $(SIGL)/libsigl.a
	$(CC) $(CFLAGS) $(VENDOR_FLAGS) -I. -Itools -I$(SIGL)/include \
		-o $@ test/plate_draw_rect.c bin/libhamlet_plate.a \
		$(SIGL)/libsigl.a $(LDLIBS)

draw-rect-check: bin/plate_draw_rect_test
	bin/plate_draw_rect_test

# Optional; not part of make test. Gradient terrain, against a sigl that
# provides sigl_tri_grad_fx (tree 2ea15c14). The default view stays on SIGL.
SIGL_GRAD ?= ../sigl-trigrad
view-grad: bin/hamlet-view-grad
bin/hamlet-view-grad: $(VIEW_SRC) tools/plate_draw.h $(HDR) $(EMBED) $(TEMBED) $(SIGL_GRAD)/libsigl.a | bin
	$(CC) $(CFLAGS) $(VENDOR_FLAGS) -DHAMLET_TRI_GRAD -I. -Itools -I$(SIGL_GRAD)/include 		-o $@ $(VIEW_SRC) $(SIGL_GRAD)/libsigl.a $(LDLIBS)

# Optional; not part of make test. The numbers of the first 200 seeds,
# into out/batch/, which is ignored.
batch: bin/hamlet-batch
	mkdir -p out/batch
	bin/hamlet-batch --seeds 1..200 -j 4 --rows out/batch/rows.tsv \
		--reports out/batch/reports.tsv > out/batch/summary.txt
	cat out/batch/summary.txt

# Optional; not part of make test. Memory-handling review under ASan (STYLE T6).
sanitize: bin $(EMBED) $(TEMBED)
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic \
		-Werror=implicit-function-declaration $(VENDOR_FLAGS) \
		-fsanitize=address,undefined -fno-omit-frame-pointer \
		-o bin/hamlet-sanitize $(SRC) $(LDLIBS)
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic \
		-Werror=implicit-function-declaration \
		$(VENDOR_FLAGS) -fsanitize=address,undefined \
		-fno-omit-frame-pointer \
		-I. -Itools -o bin/hamlet-batch-sanitize $(BATCH_SRC) $(LDLIBS)
	BIN=bin/hamlet-sanitize BATCH=bin/hamlet-batch-sanitize sh test.sh

check:
	@command -v $(CC) >/dev/null || { echo "make: no C compiler ($(CC))" >&2; exit 1; }
	@echo "make: dependencies present"

clean:
	rm -f bin/hamlet bin/hamlet-sanitize bin/hamlet-batch \
		bin/hamlet-batch-sanitize bin/hamlet-view $(EMBED) $(TEMBED) \
		bin/libhamlet_plate.a bin/plate_draw_rect_test
	rm -rf bin/lib

.PHONY: all test view batch sanitize check clean draw-rect-check
