/* backdrop.c -- print one frame of the animated sacred-geometry backdrop as a binary PPM (P6).
 *
 * A source (CONTRACT 12): flags only, nothing on stdin, one picture on stdout. The frame is a
 * function of the seed, the frame number and the loop length alone (scene.h), so the same flags
 * print the same bytes on any day, in any order. Drawing is sigl's; the PPM is sigl's "ppm:-"
 * surface. Writing the picture to a file, and telling the desktop about it, is the shell's job
 * (backdrop.sh). */
#include "scene.h"
#include "sigl.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROG "backdrop"
#define SIZE_MIN 16
#define SIZE_MAX_PX 8192

static void usage(FILE *to)
{
    fprintf(to, "usage: " PROG " [-S SEED] [-n FRAME] [-p PERIOD] [-s WxH]\n"
                "       " PROG " --help\n");
}

static int refuse(const char *what, const char *got)
{
    fprintf(stderr, PROG ": %s: '%s'\n", what, got);
    return 1;
}

/* A whole non-negative decimal number, or refuses. No sign, no spaces, no trailing text, no overflow. */
static int parse_count(const char *s, unsigned long long max, unsigned long long *out)
{
    if (!*s || *s < '0' || *s > '9') return 0;
    errno = 0;
    char *end;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno || *end || v > max) return 0;
    *out = v;
    return 1;
}

static int parse_size(const char *s, int *w, int *h)
{
    char *x = strchr(s, 'x');
    if (!x) return 0;
    char left[16];
    size_t n = (size_t)(x - s);
    if (n == 0 || n >= sizeof left) return 0;
    memcpy(left, s, n);
    left[n] = '\0';
    unsigned long long a, b;
    if (!parse_count(left, SIZE_MAX_PX, &a) || !parse_count(x + 1, SIZE_MAX_PX, &b)) return 0;
    if (a < SIZE_MIN || b < SIZE_MIN) return 0;
    *w = (int)a;
    *h = (int)b;
    return 1;
}

int main(int argc, char **argv)
{
    unsigned long long seed = 0, frame_no = 0, period = (unsigned long long)SCENE_PERIOD;
    int w = 1920, h = 1200;

    int i = 1;
    for (; i < argc && argv[i][0] == '-' && !(argv[i][1] >= '0' && argv[i][1] <= '9') && argv[i][1] != '.'; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(stdout); return 0; }
        if (strlen(a) != 2 || !strchr("Snps", a[1])) { fprintf(stderr, PROG ": unknown flag '%s'\n", a); usage(stderr); return 1; }
        if (i + 1 >= argc) { fprintf(stderr, PROG ": %s needs a value\n", a); usage(stderr); return 1; }
        const char *v = argv[++i];
        switch (a[1]) {
        case 'S': if (!parse_count(v, ULLONG_MAX, &seed)) return refuse("seed is not a whole number", v); break;
        case 'n': if (!parse_count(v, LONG_MAX / 2, &frame_no)) return refuse("frame is not a whole number", v); break;
        case 'p': if (!parse_count(v, 1000000000ULL, &period) || period == 0) return refuse("period is not a whole number of frames, 1 or more", v); break;
        default:  if (!parse_size(v, &w, &h)) return refuse("size is not WxH, each 16 to 8192", v); break;
        }
    }
    if (i < argc) { fprintf(stderr, PROG ": takes no operands, got '%s'\n", argv[i]); usage(stderr); return 1; }

    sigl_surface *s = sigl_open(w, h, "ppm:-");
    if (!s) { fprintf(stderr, PROG ": cannot open the canvas: %s\n", strerror(errno)); return 1; }
    scene_draw_frame(sigl_canvas(s), (uint64_t)seed, (long)frame_no, (long)period);
    if (sigl_present(s) != 0) { fprintf(stderr, PROG ": cannot write the picture: %s\n", strerror(errno)); sigl_close(s); return 1; }
    sigl_close(s);
    return 0;
}
