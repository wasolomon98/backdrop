/* canvas_sample.c -- watch a shared canvas the way a presenter does, and count the torn pictures.
 *
 * usage: canvas_sample PATH LAST_SEQ
 *
 * A test tool for the sheet, not a program of the book. It maps the sigl canvas at PATH and reads
 * the whole picture again and again, with no regard for the writer, until the canvas's seq reaches
 * LAST_SEQ (or 20 seconds pass). A picture is torn if it holds less than half the ink (pixels with
 * a red channel under 200: every shape's strong line, never the ground) of the fullest picture
 * seen. A writer that draws in place shows the bare ground to a reader that comes between the
 * ground and the shapes; one that publishes whole pictures never does. The first frame published is
 * where counting starts: a canvas that is still zeros is not torn, just not started.
 *
 * Prints "samples N torn M" on stdout. Exit 0 if it ran, 1 if it could not open the canvas.
 * Assumes: sigl (sigl_shm_open, sigl_shm_seq); the canvas is the XRGB the shared canvas always
 * is. */
#include "sigl.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define SAMPLE_MAX 4000000L     /* samples kept: the run ends well before this */
#define RUN_SECONDS 20

static long ink(const sigl_canvas *f)
{
    long n = 0;
    for (int y = 0; y < f->h; y++) {
        const uint32_t *row = sigl_px(f, 0, y);
        for (int x = 0; x < f->w; x++) n += ((row[x] >> 16) & 0xff) < 200;
    }
    return n;
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: canvas_sample PATH LAST_SEQ\n"); return 1; }
    char *end;
    unsigned long last = strtoul(argv[2], &end, 10);
    if (*argv[2] == '\0' || *end) {
        fprintf(stderr, "canvas_sample: LAST_SEQ is not a number: '%s'\n", argv[2]);
        return 1;
    }
    sigl_shm *c = sigl_shm_open(argv[1]);
    if (!c) { perror("canvas_sample: cannot open the canvas"); return 1; }

    long *seen = malloc(SAMPLE_MAX * sizeof *seen), n = 0, most = 0;
    if (!seen) { perror("canvas_sample"); return 1; }
    time_t stop = time(NULL) + RUN_SECONDS;
    while (n < SAMPLE_MAX && time(NULL) < stop) {
        uint32_t seq = sigl_shm_seq(c);
        if (seq >= last) break;
        if (seq == 0) continue;                             /* nothing published yet */
        seen[n] = ink(&c->fb);
        if (seen[n] > most) most = seen[n];
        n++;
    }
    long torn = 0;
    for (long i = 0; i < n; i++) if (seen[i] * 2 < most) torn++;
    printf("samples %ld torn %ld\n", n, torn);
    free(seen);
    sigl_shm_close(c);
    return 0;
}
