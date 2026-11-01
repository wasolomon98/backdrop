/* backdrop.c -- print one frame of the animated sacred-geometry backdrop as a binary PPM (P6),
 * or run the animation into a surface at a rate.
 *
 * A source (CONTRACT 12): flags only, nothing on stdin, one picture on stdout. The frame is a
 * function of the seed, the frame number and the loop length alone (scene.h), so the same flags
 * print the same bytes on any day, in any order. Drawing is sigl's; the picture goes to a sigl
 * surface, "ppm:-" (stdout) unless -o names another. With -r RATE it keeps going: frame, frame+1,
 * ... at RATE a second, until -c COUNT frames are drawn or it is told to stop (SIGINT, SIGTERM).
 *
 * The desktop route is -o shm: (sigl's shared canvas, which `frame` shows): no file, no PNG, no
 * gsettings, no process per frame; the cost of a frame is the drawing. A canvas that is there is
 * adopted at ITS size (frame makes it the screen's size), and if frame replaces the canvas file
 * under us (a new size) the next frame notices and reopens it, so the two may start in either
 * order. A frame is drawn off to the side, in a canvas of our own, and copied into the surface in
 * one go: the surface's pixels are what a presenter reads at any moment, and drawing in place would
 * show it the ground alone (the ground goes down first, the shapes after) whenever it came between.
 * Writing a picture to a wallpaper file, and telling the desktop about it, is still the
 * shell's job (backdrop.sh). */
#include "scene.h"
#include "sigl.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define PROG "backdrop"
#define SIZE_MIN 16
#define SIZE_MAX_PX 8192
#define RATE_MAX 240

static void usage(FILE *to)
{
    fprintf(to, "usage: " PROG " [-S SEED] [-n FRAME] [-p PERIOD] [-s WxH] [-o HINT] [-r RATE] [-c COUNT]\n"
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

static volatile sig_atomic_t stop;            /* SIGINT or SIGTERM: finish the frame, then leave */
static void on_stop(int sig) { (void)sig; stop = 1; }

/* The inode behind the canvas file, 0 for no file (or no canvas: path NULL). frame replaces the
 * canvas by rename, so a changed inode means our mapping is the orphan and the screen shows another file. */
static ino_t canvas_inode(const char *path)
{
    struct stat st;
    return path && stat(path, &st) == 0 ? st.st_ino : 0;
}

/* Copies the finished picture into the surface's canvas, row by row: the one step a reader of the
 * surface can catch half done, and then it sees two whole pictures, a frame apart, never a bare ground. */
static void publish(sigl_fb *canvas, const sigl_fb *picture)
{
    for (int y = 0; y < canvas->h; y++)
        memcpy(sigl_px(canvas, 0, y), sigl_px(picture, 0, y), (size_t)canvas->w * 4);
}

static int cannot(const char *what)
{
    fprintf(stderr, PROG ": cannot %s: %s\n", what, strerror(errno));
    return 1;
}

int main(int argc, char **argv)
{
    unsigned long long seed = 0, frame_no = 0, period = (unsigned long long)SCENE_PERIOD;
    unsigned long long rate = 0, count = 0;   /* 0: one frame; 0: no bound */
    const char *hint = "ppm:-";
    int w = 1920, h = 1200;

    int i = 1;
    for (; i < argc && argv[i][0] == '-' && !(argv[i][1] >= '0' && argv[i][1] <= '9') && argv[i][1] != '.'; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(stdout); return 0; }
        if (strlen(a) != 2 || !strchr("Snpsorc", a[1])) { fprintf(stderr, PROG ": unknown flag '%s'\n", a); usage(stderr); return 1; }
        if (i + 1 >= argc) { fprintf(stderr, PROG ": %s needs a value\n", a); usage(stderr); return 1; }
        const char *v = argv[++i];
        switch (a[1]) {
        case 'S': if (!parse_count(v, ULLONG_MAX, &seed)) return refuse("seed is not a whole number", v); break;
        case 'n': if (!parse_count(v, LONG_MAX / 2, &frame_no)) return refuse("frame is not a whole number", v); break;
        case 'p': if (!parse_count(v, 1000000000ULL, &period) || period == 0) return refuse("period is not a whole number of frames, 1 or more", v); break;
        case 's': if (!parse_size(v, &w, &h)) return refuse("size is not WxH, each 16 to 8192", v); break;
        case 'o': if (strncmp(v, "ppm:", 4) && strncmp(v, "shm:", 4)) return refuse("surface is not ppm:PATH, ppm:- or shm:[PATH]", v);
                  hint = v; break;
        case 'r': if (!parse_count(v, RATE_MAX, &rate) || rate == 0) return refuse("rate is not a whole number of frames a second, 1 to 240", v); break;
        case 'c': if (!parse_count(v, LONG_MAX / 2, &count) || count == 0) return refuse("count is not a whole number of frames, 1 or more", v); break;
        }
    }
    if (i < argc) { fprintf(stderr, PROG ": takes no operands, got '%s'\n", argv[i]); usage(stderr); return 1; }
    if (count && !rate) { fprintf(stderr, PROG ": -c needs -r\n"); usage(stderr); return 1; }

    sigl_surface *s = sigl_open(w, h, hint);
    if (!s) return cannot("open the surface");
    /* the canvas file to watch, resolved once (sigl's default lives in a static buffer) */
    char *path = strncmp(hint, "shm:", 4) == 0 && sigl_shm_path(hint + 4) ? strdup(sigl_shm_path(hint + 4)) : NULL;
    ino_t ino = canvas_inode(path);

    if (!rate) {                                       /* one frame, as before */
        scene_draw_frame(sigl_canvas(s), (uint64_t)seed, (long)frame_no, (long)period);
        int rc = sigl_present(s) != 0 ? cannot("write the picture") : 0;
        sigl_close(s);
        return rc;
    }

    /* The run: a fixed step on the monotonic clock. A frame that comes late is drawn at once and
     * the clock restarts from it, so a stall is skipped frames, never a burst to catch up. */
    sigl_fb *work = NULL;                              /* the frame in progress; the surface's size */
    signal(SIGINT, on_stop);
    signal(SIGTERM, on_stop);
    struct timespec next, step = { .tv_sec = (time_t)(1 / rate), .tv_nsec = (long)(1000000000ULL / rate % 1000000000ULL) };
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (unsigned long long done = 0; !stop;) {
        ino_t now_ino = canvas_inode(path);
        if (now_ino != ino) {                          /* frame made a new canvas: follow it */
            sigl_close(s);
            if (!(s = sigl_open(w, h, hint))) return cannot("reopen the surface");
            ino = now_ino;
        }
        sigl_fb *canvas = sigl_canvas(s);
        if (!work || work->w != canvas->w || work->h != canvas->h) {   /* first frame, or a canvas of a new size */
            sigl_fb_free(work);
            if (!(work = sigl_fb_alloc(canvas->w, canvas->h))) { sigl_close(s); return cannot("allocate a frame"); }
        }
        scene_draw_frame(work, (uint64_t)seed, (long)frame_no, (long)period);
        publish(canvas, work);
        if (sigl_present(s) != 0) { int rc = cannot("write the picture"); sigl_close(s); sigl_fb_free(work); return rc; }
        frame_no = (frame_no + 1) % period;            /* stays small forever */
        if (count && ++done == count) break;           /* the last frame is not followed by a wait */
        next.tv_nsec += step.tv_nsec; next.tv_sec += step.tv_sec;
        if (next.tv_nsec >= 1000000000L) { next.tv_nsec -= 1000000000L; next.tv_sec++; }
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec > next.tv_sec || (now.tv_sec == next.tv_sec && now.tv_nsec > next.tv_nsec)) next = now;
        else while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR && !stop) ;
    }
    sigl_close(s);
    sigl_fb_free(work);
    free(path);
    return 0;
}
