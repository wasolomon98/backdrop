/* pfp.c -- arbitrary canvas write to an infinitely looping GIF89a.
 * This is not the backdrop program. It draws one panel onto a sigl canvas
 * and encodes it. A later move can take this file out on its own.
 * Provides: a small C99 CLI and bounded, fixed-nine-bit GIF LZW encoder.
 * Units: size in pixels, delay in centiseconds, frames per symmetry period.
 * Owns one sigl canvas, no display/surface/processes, no external runtime codecs.
 * The panel is requested with --pfp MODE. -m MODE is the same switch.
 * Design note (unreviewed by Solomon): palette and encoder stay private here.
 */
#include "scene.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PALETTE_SIZE 256
#define HASH_SIZE 1024
#define GIF_CLEAR 256
#define GIF_END 257

static void usage(FILE *out)
{
    fputs("usage: pfp --pfp MODE [-s SIZE] [-n FRAMES] [-d DELAY_CS] [-g white]\n"
          "          -o OUTPUT.gif\n"
          "       pfp -m MODE ...   (same switch as --pfp)\n"
          "  -s 16..16384 (default 128); -n 1..10000\n"
          "  default frames: rings/depth/squares and the heart modes 120,\n"
          "                  layers/phases/motifs 240\n"
          "  -d 1..65535 centiseconds (default 5); infinite loop, no breathing\n"
          "  -m rings (default, offwhite), layers, phases, motifs,\n"
          "     depth (quieter inner rings on white),\n"
          "     squares (white ground, Y-folding square copies),\n"
          "     squares-legible (optional heavier comparison),\n"
          "     heart (three circles, inner square folds, white),\n"
          "     heart-z (heart, outer squares turn in the plane),\n"
          "     heart-soft (heart-z plus quiet squares and pentagrams),\n"
          "     heart-tone (softer inner inks, hairline fixed squares),\n"
          "     heart-back (heart-tone, outer rear ring #41E341),\n"
          "     heart-gem (second inner diamond, light links, small L),\n"
          "     heart-midy (heart-gem, middle ring folds about Y),\n"
          "     heart-sphere (outer ring follows its own depth),\n"
          "     heart-hoop (heart-sphere plus a perpendicular outer ring),\n"
          "     heart-eye (heart-midy, wider L, faint half-height diamond),\n"
          "     heart-tri (heart-eye, lighter inner triangle, static upright one),\n"
          "     heart-pyramid (heart-tri, darker still triangle and eye),\n"
          "     heart-body (fitted still triangle behind, inner triangle folds),\n"
          "     heart-nested (hemisphere stack, one stroke scale),\n"
          "     heart-final (heart-nested, pyramid one ink step darker)\n"
          "  -g white  rings output on #FFFFFF; refused for other modes\n"
          "  OUTPUT is created or overwritten; parent directory must exist.\n", out);
}

/* External values are quoted as one safe diagnostic record, including control bytes. */
static void complaint(const char *value)
{
    fputs("pfp: invalid argument: ", stderr);
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        if (*p < 32 || *p == 127 || *p == '\\') fprintf(stderr, "\\%03o", *p);
        else fputc(*p, stderr);
    }
    fputc('\n', stderr);
}

static int mode_code(const char *name)
{
    if (!strcmp(name, "rings")) return 0;
    if (!strcmp(name, "layers")) return 1;
    if (!strcmp(name, "phases")) return 2;
    if (!strcmp(name, "motifs")) return 3;
    if (!strcmp(name, "depth")) return 4;
    if (!strcmp(name, "squares")) return 5;
    if (!strcmp(name, "squares-legible")) return 6;
    if (!strcmp(name, "heart")) return 7;
    if (!strcmp(name, "heart-z")) return 8;
    if (!strcmp(name, "heart-soft")) return 9;
    if (!strcmp(name, "heart-tone")) return 10;
    if (!strcmp(name, "heart-back")) return 11;
    if (!strcmp(name, "heart-gem")) return 12;
    if (!strcmp(name, "heart-midy")) return 13;
    if (!strcmp(name, "heart-sphere")) return 14;
    if (!strcmp(name, "heart-hoop")) return 15;
    if (!strcmp(name, "heart-eye")) return 16;
    if (!strcmp(name, "heart-tri")) return 17;
    if (!strcmp(name, "heart-pyramid")) return 18;
    if (!strcmp(name, "heart-body")) return 19;
    if (!strcmp(name, "heart-nested")) return 20;
    if (!strcmp(name, "heart-final")) return 21;
    return -1;
}

static long number(const char *s, long lo, long hi)
{
    char *end;
    long n;
    if (!*s) return -1;
    for (const char *p = s; *p; p++) if (*p < '0' || *p > '9') return -1;
    errno = 0;
    n = strtol(s, &end, 10);
    return errno || *end || n < lo || n > hi ? -1 : n;
}

static void word(FILE *out, unsigned n)
{
    fputc((int)(n & 255), out);
    fputc((int)((n >> 8) & 255), out);
}

/* Every byte in the global table has an exact, deterministic index. The cube
 * preserves chromatic strokes; the gray ramp preserves fine AA on paper. */
static void palette(unsigned char rgb[PALETTE_SIZE][3])
{
    for (int i = 0; i < 216; i++) {
        rgb[i][0] = (unsigned char)((i / 36) * 51);
        rgb[i][1] = (unsigned char)(((i / 6) % 6) * 51);
        rgb[i][2] = (unsigned char)((i % 6) * 51);
    }
    for (int i = 0; i < 40; i++)
        for (int c = 0; c < 3; c++) rgb[216 + i][c] = (unsigned char)((i * 250 + 19) / 39);
}

/* Depth frames only. The 6x6x6 cube leaves pale ink nearer a gray step or
 * white, so a thin green stroke breaks into green and gray specks. These
 * ramps stay on the line from white to each ink. Unreviewed. */
static void palette_depth(unsigned char rgb[PALETTE_SIZE][3])
{
    int n = 0;
    for (int r = 0; r < 4; r++)
        for (int g = 0; g < 4; g++)
            for (int b = 0; b < 4; b++) {
                rgb[n][0] = (unsigned char)(r * 85);
                rgb[n][1] = (unsigned char)(g * 85);
                rgb[n][2] = (unsigned char)(b * 85);
                n++;
            }
    for (int i = 0; i < 24; i++) {
        int v = 255 - i * 6;
        rgb[n][0] = rgb[n][1] = rgb[n][2] = (unsigned char)v;
        n++;
    }
    static const int ink[4][3] = {
        { 0x18, 0xff, 0x18 }, { 0x38, 0x38, 0xd6 },
        { 0xff, 0x30, 0x30 }, { 0x30, 0x30, 0x30 }
    };
    static const int steps[4] = { 48, 40, 40, 40 };
    for (int k = 0; k < 4; k++)
        for (int i = 1; i <= steps[k]; i++) {
            for (int c = 0; c < 3; c++)
                rgb[n][c] = (unsigned char)(255 + (ink[k][c] - 255) * i / steps[k]);
            n++;
        }
    while (n < PALETTE_SIZE) {
        rgb[n][0] = rgb[n][1] = rgb[n][2] = 255;
        n++;
    }
}

/* Square-fold frames. Index 0 is exact white. Each ramp leaves white and
 * ends on an ink, so antialiased fringe stays on the ink instead of a gap. */
static void palette_squares(unsigned char rgb[PALETTE_SIZE][3])
{
    int bg[3] = {
        (int)((SCENE_SQUARES_BG >> 16) & 255),
        (int)((SCENE_SQUARES_BG >> 8) & 255),
        (int)(SCENE_SQUARES_BG & 255)
    };
    static const int ink[][3] = {
        { 0x18, 0xff, 0x18 }, { 0x38, 0x38, 0xd6 },
        { 0xff, 0x30, 0x30 }, { 0x30, 0x30, 0x30 },
        { 0x73, 0x76, 0x7e }, { 0xb0, 0xb0, 0xb8 },
        { 0xf6, 0xf6, 0xf6 }, { 0x96, 0x96, 0x98 }
    };
    static const int steps[] = { 36, 32, 28, 28, 16, 12, 12, 12 };
    int n = 0;
    rgb[n][0] = (unsigned char)bg[0];
    rgb[n][1] = (unsigned char)bg[1];
    rgb[n][2] = (unsigned char)bg[2];
    n++;
    for (int k = 0; k < 8; k++)
        for (int i = 1; i <= steps[k]; i++) {
            for (int c = 0; c < 3; c++)
                rgb[n][c] = (unsigned char)((bg[c] * (steps[k] - i) + ink[k][c] * i) / steps[k]);
            n++;
        }
    for (int r = 0; r < 4; r++)
        for (int g = 0; g < 4; g++)
            for (int b = 0; b < 4; b++) {
                rgb[n][0] = (unsigned char)(r * 85);
                rgb[n][1] = (unsigned char)(g * 85);
                rgb[n][2] = (unsigned char)(b * 85);
                n++;
            }
    while (n < PALETTE_SIZE) {
        rgb[n][0] = (unsigned char)bg[0];
        rgb[n][1] = (unsigned char)bg[1];
        rgb[n][2] = (unsigned char)bg[2];
        n++;
    }
}

/* heart-tone only. Ramps from white to the full inks and to the two softened
 * sets, so a paler inner green is not pulled back onto the neon ramp. */
static void palette_tone(unsigned char rgb[PALETTE_SIZE][3])
{
    static const int ink[][3] = {
        { 0x18, 0xff, 0x18 }, { 0x38, 0x38, 0xd6 }, { 0xff, 0x30, 0x30 }, { 0x30, 0x30, 0x30 },
        { 0x41, 0xe3, 0x41 }, { 0x57, 0x57, 0xc6 }, { 0xe3, 0x52, 0x52 }, { 0x57, 0x57, 0x57 },
        { 0x5e, 0xdd, 0x5e }, { 0x70, 0x70, 0xc7 }, { 0xdd, 0x6b, 0x6b }, { 0x6b, 0x6b, 0x6b }
    };
    static const int steps[] = { 20, 18, 16, 14, 14, 14, 12, 12, 12, 12, 10, 10 };
    int n = 0;
    rgb[0][0] = rgb[0][1] = rgb[0][2] = 255;
    n = 1;
    for (int k = 0; k < 12; k++)
        for (int i = 1; i <= steps[k]; i++) {
            for (int c = 0; c < 3; c++)
                rgb[n][c] = (unsigned char)((255 * (steps[k] - i) + ink[k][c] * i) / steps[k]);
            n++;
        }
    for (int i = 0; i < 24 && n < PALETTE_SIZE; i++) {
        int v = 250 - i * 8;
        if (v < 0) v = 0;
        rgb[n][0] = rgb[n][1] = rgb[n][2] = (unsigned char)v;
        n++;
    }
    while (n < PALETTE_SIZE) {
        rgb[n][0] = rgb[n][1] = rgb[n][2] = 255;
        n++;
    }
}

static unsigned nearest(uint32_t pixel, unsigned char rgb[PALETTE_SIZE][3],
                        int start, int stop)
{
    int r = (int)((pixel >> 16) & 255), g = (int)((pixel >> 8) & 255);
    int b = (int)(pixel & 255);
    unsigned best = (unsigned)start;
    int best_d = 1 << 30;
    for (int i = start; i < stop; i++) {
        int dr = r - rgb[i][0], dg = g - rgb[i][1], db = b - rgb[i][2];
        int d = dr * dr + dg * dg + db * db;
        if (d < best_d) { best_d = d; best = (unsigned)i; }
    }
    return best;
}

/* 64 cube, 24 gray, then green, blue, red, dark. */
static unsigned index_depth(uint32_t pixel, unsigned char rgb[PALETTE_SIZE][3])
{
    int r = (int)((pixel >> 16) & 255), g = (int)((pixel >> 8) & 255);
    int b = (int)(pixel & 255);
    int start = 64, stop = 88;
    if (g > r + 1 && g > b + 1) { start = 88; stop = 136; }
    else if (b > r + 1 && b > g + 1) { start = 136; stop = 176; }
    else if (r > g + 1 && r > b + 1) { start = 176; stop = 216; }
    else if (r != g || g != b) { start = 216; stop = 256; }
    {
        unsigned ramp = nearest(pixel, rgb, start, stop);
        unsigned cube = nearest(pixel, rgb, 0, 64);
        int dr = r - rgb[ramp][0], dg = g - rgb[ramp][1], db = b - rgb[ramp][2];
        int cr = r - rgb[cube][0], cg = g - rgb[cube][1], cb = b - rgb[cube][2];
        return dr * dr + dg * dg + db * db <= cr * cr + cg * cg + cb * cb ? ramp : cube;
    }
}

static unsigned index_squares(uint32_t pixel, unsigned char rgb[PALETTE_SIZE][3])
{
    if (pixel == SCENE_SQUARES_BG) return 0;
    return nearest(pixel, rgb, 0, PALETTE_SIZE);
}

static unsigned index_of(uint32_t pixel, unsigned char rgb[PALETTE_SIZE][3])
{
    int r = (int)((pixel >> 16) & 255), g = (int)((pixel >> 8) & 255);
    int b = (int)(pixel & 255);
    unsigned cube = (unsigned)((r + 25) / 51 * 36 + (g + 25) / 51 * 6 + (b + 25) / 51);
    int mean = (r + g + b + 1) / 3;
    int gray = (mean * 39 + 125) / 250;
    if (gray > 39) gray = 39;
    unsigned ramp = (unsigned)(216 + gray);
    int cr = r - rgb[cube][0], cg = g - rgb[cube][1], cb = b - rgb[cube][2];
    int gr = r - rgb[ramp][0], gg = g - rgb[ramp][1], gb = b - rgb[ramp][2];
    return gr * gr + gg * gg + gb * gb < cr * cr + cg * cg + cb * cb ? ramp : cube;
}

typedef struct {
    FILE *out;                         // borrowed, caller closes
    unsigned bits, count, used;
    int failed;                       // sticky: no more encoding after a stream failure
    unsigned char block[255];
} bitstream;

static void block_byte(bitstream *s, unsigned byte)
{
    if (s->failed) return;
    s->block[s->used++] = (unsigned char)byte;
    if (s->used == sizeof s->block) {
        if (fputc((int)s->used, s->out) == EOF
            || fwrite(s->block, 1, s->used, s->out) != s->used) s->failed = 1;
        s->used = 0;
    }
}

static void code(bitstream *s, unsigned value)
{
    if (s->failed) return;
    s->bits |= value << s->count;
    s->count += 9;
    while (s->count >= 8) {
        block_byte(s, s->bits & 255);
        if (s->failed) return;
        s->bits >>= 8;
        s->count -= 8;
    }
}

/* Reset at code 510, before either decoder or encoder reaches the ten-bit
 * threshold. This is true dictionary LZW with bounded compression; it trades
 * compression ratio for a small encoder with no variable-width boundary cases.
 * Hash slots hold (prefix, next byte) => dictionary code, never pixel pointers. */
/* kind 0: paper cube. kind 1: white depth ramps. kind 2: white square ramps. */
static void image(FILE *out, const sigl_canvas *canvas, unsigned delay,
                  unsigned char rgb[PALETTE_SIZE][3], int kind)
{
    int keys[HASH_SIZE], values[HASH_SIZE];
    unsigned next = 258, prefix = 0;
    int have_prefix = 0;
    bitstream s = { .out = out };
    for (int i = 0; i < HASH_SIZE; i++) keys[i] = -1;
    fputs("\x21\xf9\x04\x04", out);   // keep full opaque frame until next replaces it
    word(out, delay);
    fputc(0, out); fputc(0, out);
    fputc(0x2c, out);
    word(out, 0); word(out, 0);
    word(out, (unsigned)canvas->w); word(out, (unsigned)canvas->h);
    fputc(0, out); fputc(8, out);       // global table, LZW minimum code size
    if (ferror(out)) return;
    code(&s, GIF_CLEAR);
    for (int y = 0; y < canvas->h; y++) {
        const uint32_t *row = sigl_px(canvas, 0, y);
        for (int x = 0; x < canvas->w; x++) {
            unsigned pixel = kind == 2 ? index_squares(row[x], rgb)
                            : kind == 1 ? index_depth(row[x], rgb)
                            : index_of(row[x], rgb);
            if (!have_prefix) { prefix = pixel; have_prefix = 1; continue; }
            int key = (int)(prefix * 256 + pixel);
            unsigned slot = ((unsigned)key * 2654435761u) & (HASH_SIZE - 1);
            while (keys[slot] >= 0 && keys[slot] != key) slot = (slot + 1) & (HASH_SIZE - 1);
            if (keys[slot] == key) { prefix = (unsigned)values[slot]; continue; }
            code(&s, prefix);
            if (s.failed) return;
            keys[slot] = key; values[slot] = (int)next++;
            prefix = pixel;
            if (next == 510) {
                code(&s, GIF_CLEAR);
                if (s.failed) return;
                for (int i = 0; i < HASH_SIZE; i++) keys[i] = -1;
                next = 258;
            }
        }
    }
    if (have_prefix) code(&s, prefix);
    if (s.failed) return;
    code(&s, GIF_END);
    if (s.failed) return;
    if (s.count) block_byte(&s, s.bits & 255);
    if (s.failed) return;
    if (s.used) {
        if (fputc((int)s.used, out) == EOF
            || fwrite(s.block, 1, s.used, out) != s.used) return;
    }
    fputc(0, out);
}

int main(int argc, char **argv)
{
    long size = 128, frames = 120, delay = 5;
    const char *path = NULL;
    int mode = 0, frames_explicit = 0, white = 0;
    unsigned char rgb[PALETTE_SIZE][3];
    FILE *out;
    sigl_canvas *canvas;
    int failed, render_failed = 0;
    const char *bad = "missing -o OUTPUT.gif";
    for (int i = 1; i < argc; i++) {
        const char *flag = argv[i];
        bad = flag;
        long *target = NULL, lo = 1, hi = 0;
        if (!strcmp(flag, "-h") || !strcmp(flag, "--help")) { usage(stdout); return 0; }
        if (!strcmp(flag, "-s")) { target = &size; lo = 16; hi = SIGL_SIDE_MAX; }
        else if (!strcmp(flag, "-n")) { target = &frames; hi = 10000; }
        else if (!strcmp(flag, "-d")) { target = &delay; hi = 65535; }
        else if (strcmp(flag, "-o") && strcmp(flag, "-m") && strcmp(flag, "--pfp")
                 && strcmp(flag, "-g")) goto misuse;
        if (++i == argc) goto misuse;
        bad = argv[i];
        if (target) {
            long value = number(argv[i], lo, hi);
            if (value < 0) goto misuse;
            *target = value;
            if (target == &frames) frames_explicit = 1;
        } else if (!strcmp(flag, "-m") || !strcmp(flag, "--pfp")) {
            int code = mode_code(argv[i]);
            if (code < 0) goto misuse;
            mode = code;
        } else if (!strcmp(flag, "-g")) {
            if (!strcmp(argv[i], "white")) white = 1;
            else goto misuse;
        } else {
            if (!*argv[i]) goto misuse;
            path = argv[i];
        }
    }
    if (!path) { bad = "missing -o OUTPUT.gif"; goto misuse; }
    if (white && mode != 0) { bad = "white"; goto misuse; }
    if (mode >= 1 && mode <= 3 && !frames_explicit) frames = 240;
    canvas = sigl_canvas_alloc((int)size, (int)size);
    if (!canvas) { fputs("pfp: canvas allocation failed\n", stderr); return 1; }
    out = fopen(path, "wb");
    if (!out) {
        fputs("pfp: cannot open output\n", stderr);
        sigl_canvas_free(canvas); return 1;
    }
    if (mode >= 10 && mode <= 21) palette_tone(rgb);
    else if (mode >= 5 && mode <= 9) palette_squares(rgb);
    else if (mode == 4) palette_depth(rgb);
    else palette(rgb);
    fwrite("GIF89a", 1, 6, out);
    word(out, (unsigned)size); word(out, (unsigned)size);
    fputc(0xf7, out); fputc(255, out); fputc(0, out);
    fwrite(rgb, 1, sizeof rgb, out);
    fwrite("\x21\xff\x0bNETSCAPE2.0\x03\x01\x00\x00\x00", 1, 19, out);
    for (long frame = 0; frame < frames && !ferror(out); frame++) {
        int kind = (mode >= 5 && mode <= 21) ? 2 : mode == 4 ? 1 : 0;
        int rc = mode == 21 ? scene_draw_avatar_heart_final(canvas, frame, frames)
               : mode == 20 ? scene_draw_avatar_heart_nested(canvas, frame, frames)
               : mode == 19 ? scene_draw_avatar_heart_body(canvas, frame, frames)
               : mode == 18 ? scene_draw_avatar_heart_pyramid(canvas, frame, frames)
               : mode == 17 ? scene_draw_avatar_heart_tri(canvas, frame, frames)
               : mode == 16 ? scene_draw_avatar_heart_eye(canvas, frame, frames)
               : mode == 15 ? scene_draw_avatar_heart_hoop(canvas, frame, frames)
               : mode == 14 ? scene_draw_avatar_heart_sphere(canvas, frame, frames)
               : mode == 13 ? scene_draw_avatar_heart_midy(canvas, frame, frames)
               : mode == 12 ? scene_draw_avatar_heart_gem(canvas, frame, frames)
               : mode == 11 ? scene_draw_avatar_heart_back(canvas, frame, frames)
               : mode == 10 ? scene_draw_avatar_heart_tone(canvas, frame, frames)
               : mode == 9 ? scene_draw_avatar_heart_soft(canvas, frame, frames)
               : mode == 8 ? scene_draw_avatar_heart_z(canvas, frame, frames)
               : mode == 7 ? scene_draw_avatar_heart(canvas, frame, frames)
               : mode == 6 ? scene_draw_avatar_squares_legible(canvas, frame, frames)
               : mode == 5 ? scene_draw_avatar_squares(canvas, frame, frames)
               : mode == 4 ? scene_draw_avatar_depth(canvas, frame, frames)
               : mode == 3 ? scene_draw_avatar_motifs(canvas, frame, frames)
               : mode == 2 ? scene_draw_avatar_phases(canvas, frame, frames)
               : mode == 1 ? scene_draw_avatar_layers(canvas, frame, frames)
               : white ? scene_draw_avatar_ground(canvas, frame, frames, 0xFFFFFFu)
                       : scene_draw_avatar(canvas, frame, frames);
        if (rc < 0) { render_failed = 1; break; }
        image(out, canvas, (unsigned)delay, rgb, kind);
    }
    if (!ferror(out) && !render_failed) fputc(0x3b, out);
    failed = ferror(out);
    if (fclose(out)) failed = 1;
    sigl_canvas_free(canvas);
    if (render_failed) { fputs("pfp: avatar rendering failed (file may be partial)\n", stderr); return 1; }
    if (failed) { fputs("pfp: output write failed (file may be partial)\n", stderr); return 1; }
    return 0;
misuse:
    complaint(bad);
    usage(stderr);
    return 1;
}
