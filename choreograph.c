/* choreograph.c -- deterministic offline phase search for the layers avatar.
 *
 * Scores painted stroke overlap of the approved four-depth layers pose.
 * It does not simulate bodies, change sigl, or replace the layers default.
 * Design note (unreviewed by Solomon): the objective is
 *   sum_i E(i)^2 + sum_i E(i)*E(next i)
 * over samples of the 240-frame loop, where E is the weighted min-coverage
 * overlap mass from scene_layers_overlap_mass. A lower score is a less piled,
 * less persistent coincidence. It is not a collision-free constant.
 * Search samples choose the pose. Denser disjoint samples, then a second grid,
 * decide whether that pose beat the zero-phase baseline by more than a margin.
 */
#include "scene.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LOOP_FRAMES 240
#define CELLS 16
#define MAX_KNOBS 24
#define MAX_FINALISTS 4
#define MARGIN 0.005

struct knob {
    int cell;
    int orient;                         // 0 spin/fold phase, 1 in-plane orient
};

struct pose {
    int values[MAX_KNOBS];
    double search_score, search_mass;
    double dense_score, dense_mass;
    double confirm_score, confirm_mass;
};

static void usage(FILE *out)
{
    fputs("usage: choreograph [-s SIZE] [-n SAMPLES] [--dense-size N] [--dense-samples N]\n"
          "          [--confirm-size N] [--confirm-samples N] [--passes N] [--steps N]\n"
          "          [--seed N]\n"
          "  Offline phase search for the 240-frame layers loop. No desktop, no file.\n"
          "  Defaults: -s 128 -n 60 --dense-size 192 --dense-samples 120\n"
          "            --confirm-size 256 --confirm-samples 240 --passes 2 --steps 12\n"
          "            --seed 20261108\n"
          "  stdout is the measured report. A bad argument or a failed score exits 1.\n",
          out);
}

static void complaint(const char *value)
{
    fputs("choreograph: invalid argument: ", stderr);
    for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
        if (*p < 32 || *p == 127 || *p == '\\') fprintf(stderr, "\\%03o", *p);
        else fputc(*p, stderr);
    }
    fputc('\n', stderr);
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

static uint64_t mix(uint64_t *state)
{
    uint64_t z = (*state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

static int build_knobs(struct knob *knobs)
{
    int n = 0;
    for (int cell = 0; cell < CELLS; cell++) {
        int shape = cell % 4;
        int folds = scene_layers_cell_folds(cell);
        if (shape == 0 && !folds) continue;
        knobs[n].cell = cell;
        knobs[n].orient = 0;
        n++;
        if (shape != 0 && folds) {
            knobs[n].cell = cell;
            knobs[n].orient = 1;
            n++;
        }
    }
    return n;
}

static void pose_from_steps(const struct knob *knobs, int nknobs, const int *values,
                            int lattice, double *fold, double *orient)
{
    for (int i = 0; i < CELLS; i++) { fold[i] = 0.0; orient[i] = 0.0; }
    for (int i = 0; i < nknobs; i++) {
        double turn = (double)values[i] / (double)lattice;
        if (knobs[i].orient) orient[knobs[i].cell] = turn;
        else fold[knobs[i].cell] = turn;
    }
}

/* Frame centres of the 240-frame loop, then chronological order so the
 * neighbor term is the next sample in time, including across the seam. */
static void frames_of(int *frames, int samples, int offset)
{
    for (int i = 0; i < samples; i++)
        frames[i] = ((i * LOOP_FRAMES) / samples + offset) % LOOP_FRAMES;
    for (int i = 1; i < samples; i++) {
        int v = frames[i], j = i;
        while (j > 0 && frames[j - 1] > v) {
            frames[j] = frames[j - 1];
            j--;
        }
        frames[j] = v;
    }
}

static int score_pose(int size, const int *frames, int count, const double *fold,
                      const double *orient, double *score, double *mass_sum)
{
    double energy[LOOP_FRAMES];
    double mass = 0.0;
    for (int i = 0; i < count; i++) {
        double pos = (double)frames[i] / (double)LOOP_FRAMES;
        double m = 0.0;
        if (scene_layers_overlap_mass(size, pos, fold, orient, &m) < 0) return -1;
        energy[i] = m;
        mass += m;
    }
    double acc = 0.0;
    for (int i = 0; i < count; i++) {
        double next = energy[(i + 1) % count];
        acc += energy[i] * energy[i] + energy[i] * next;
    }
    *score = acc;
    *mass_sum = mass;
    return 0;
}

/* One cell's coverage per sample, reused while a single phase knob moves. */
struct grid {
    int samples;
    double pos[LOOP_FRAMES];
    size_t n;
    unsigned char *plane;
    double *raw;
    sigl_canvas *canvas;
};

static void grid_close(struct grid *g)
{
    free(g->plane);
    free(g->raw);
    sigl_canvas_free(g->canvas);
    g->plane = NULL;
    g->raw = NULL;
    g->canvas = NULL;
}

static unsigned char *grid_cell(struct grid *g, int sample, int cell)
{
    return g->plane + ((size_t)sample * CELLS + (size_t)cell) * g->n;
}

static int grid_open(struct grid *g, int size, const int *frames, int samples)
{
    memset(g, 0, sizeof *g);
    g->samples = samples;
    g->n = (size_t)size * (size_t)size;
    for (int i = 0; i < samples; i++) g->pos[i] = (double)frames[i] / (double)LOOP_FRAMES;
    g->plane = calloc((size_t)samples * CELLS, g->n);
    g->raw = calloc((size_t)samples * CELLS * CELLS, sizeof(double));
    g->canvas = sigl_canvas_alloc(size, size);
    if (!g->plane || !g->raw || !g->canvas) { grid_close(g); return -1; }
    return 0;
}

static double raw_overlap(const unsigned char *a, const unsigned char *b, size_t n)
{
    double sum = 0.0;
    for (size_t i = 0; i < n; i++) {
        unsigned char m = a[i] < b[i] ? a[i] : b[i];
        sum += (double)m;
    }
    return sum;
}

static int grid_retouch(struct grid *g, int cell, const double *fold, const double *orient)
{
    for (int s = 0; s < g->samples; s++) {
        unsigned char *dst = grid_cell(g, s, cell);
        if (scene_layers_paint_cell(g->canvas, cell, g->pos[s], fold, orient, dst) < 0)
            return -1;
        for (int other = 0; other < CELLS; other++) {
            if (other == cell) continue;
            double raw = raw_overlap(dst, grid_cell(g, s, other), g->n);
            size_t ab = ((size_t)s * CELLS + (size_t)cell) * CELLS + (size_t)other;
            size_t ba = ((size_t)s * CELLS + (size_t)other) * CELLS + (size_t)cell;
            g->raw[ab] = raw;
            g->raw[ba] = raw;
        }
    }
    return 0;
}

static int grid_fill(struct grid *g, const double *fold, const double *orient)
{
    for (int cell = 0; cell < CELLS; cell++)
        if (grid_retouch(g, cell, fold, orient) < 0) return -1;
    return 0;
}

static void grid_score(const struct grid *g, double *score, double *mass_sum)
{
    double energy[LOOP_FRAMES];
    double mass = 0.0;
    for (int s = 0; s < g->samples; s++) {
        double e = 0.0;
        for (int a = 0; a < CELLS; a++)
            for (int b = a + 1; b < CELLS; b++) {
                size_t ab = ((size_t)s * CELLS + (size_t)a) * CELLS + (size_t)b;
                e += scene_layers_pair_weight(a, b) * (g->raw[ab] / 255.0);
            }
        energy[s] = e;
        mass += e;
    }
    double acc = 0.0;
    for (int s = 0; s < g->samples; s++) {
        double next = energy[(s + 1) % g->samples];
        acc += energy[s] * energy[s] + energy[s] * next;
    }
    *score = acc;
    *mass_sum = mass;
}

static int descent(int size, const int *frames, int count, int passes, int lattice,
                   const struct knob *knobs, int nknobs, const int *order, int *values,
                   int *evaluations)
{
    struct grid g;
    double fold[CELLS], orient[CELLS];
    if (grid_open(&g, size, frames, count) < 0) return -1;
    pose_from_steps(knobs, nknobs, values, lattice, fold, orient);
    if (grid_fill(&g, fold, orient) < 0) { grid_close(&g); return -1; }
    {
        double cache_score = 0.0, cache_mass = 0.0, one_score = 0.0, one_mass = 0.0;
        grid_score(&g, &cache_score, &cache_mass);
        if (score_pose(size, frames, count, fold, orient, &one_score, &one_mass) < 0) {
            grid_close(&g);
            return -1;
        }
        if (cache_score != one_score || cache_mass != one_mass) {
            fprintf(stderr, "choreograph: cache mismatch %.17g vs %.17g\n",
                    cache_score, one_score);
            grid_close(&g);
            return -1;
        }
    }
    for (int pass = 0; pass < passes; pass++) {
        fprintf(stderr, "choreograph: pass %d/%d\n", pass + 1, passes);
        for (int oi = 0; oi < nknobs; oi++) {
            int k = order[oi];
            int current = values[k];
            int best = current;
            int painted = current;
            double best_score = 0.0, mass = 0.0, score = 0.0;
            grid_score(&g, &best_score, &mass);
            (*evaluations)++;
            for (int step = 0; step < lattice; step++) {
                if (step == current) continue;
                values[k] = step;
                pose_from_steps(knobs, nknobs, values, lattice, fold, orient);
                if (grid_retouch(&g, knobs[k].cell, fold, orient) < 0) {
                    grid_close(&g);
                    return -1;
                }
                painted = step;
                grid_score(&g, &score, &mass);
                (*evaluations)++;
                if (score < best_score) {
                    best_score = score;
                    best = step;
                }
            }
            values[k] = best;
            if (painted != best) {
                pose_from_steps(knobs, nknobs, values, lattice, fold, orient);
                if (grid_retouch(&g, knobs[k].cell, fold, orient) < 0) {
                    grid_close(&g);
                    return -1;
                }
            }
        }
    }
    grid_close(&g);
    return 0;
}

static void shuffle(int *order, int n, uint64_t *state)
{
    for (int i = n - 1; i > 0; i--) {
        int j = (int)(mix(state) % (uint64_t)(i + 1));
        int tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
    }
}

static int same_values(const int *a, const int *b, int n)
{
    for (int i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static void print_steps(const char *key, const struct knob *knobs, int nknobs,
                        const int *values, int orient)
{
    int cell_steps[CELLS] = {0};
    for (int i = 0; i < nknobs; i++)
        if (knobs[i].orient == orient) cell_steps[knobs[i].cell] = values[i];
    fputs(key, stdout);
    for (int c = 0; c < CELLS; c++) printf(" %d", cell_steps[c]);
    fputc('\n', stdout);
}

static int take_flag(int argc, char **argv, int *i, long *dest, long lo, long hi,
                     const char **bad)
{
    if (++(*i) == argc) return -1;
    *bad = argv[*i];
    long value = number(argv[*i], lo, hi);
    if (value < 0) return -1;
    *dest = value;
    return 0;
}

int main(int argc, char **argv)
{
    long size = 128, samples = 60, dense_size = 192, dense_samples = 120;
    long confirm_size = 256, confirm_samples = 240, passes = 2, steps = 12;
    long seed = 20261108;
    const char *bad = "missing value";
    for (int i = 1; i < argc; i++) {
        const char *flag = argv[i];
        bad = flag;
        long *dest = NULL, lo = 0, hi = 0;
        if (!strcmp(flag, "-h") || !strcmp(flag, "--help")) { usage(stdout); return 0; }
        if (!strcmp(flag, "-s")) { dest = &size; lo = 16; hi = 512; }
        else if (!strcmp(flag, "-n")) { dest = &samples; lo = 2; hi = LOOP_FRAMES; }
        else if (!strcmp(flag, "--dense-size")) { dest = &dense_size; lo = 16; hi = 512; }
        else if (!strcmp(flag, "--dense-samples")) {
            dest = &dense_samples; lo = 2; hi = LOOP_FRAMES;
        } else if (!strcmp(flag, "--confirm-size")) {
            dest = &confirm_size; lo = 16; hi = 512;
        } else if (!strcmp(flag, "--confirm-samples")) {
            dest = &confirm_samples; lo = 2; hi = LOOP_FRAMES;
        } else if (!strcmp(flag, "--passes")) { dest = &passes; lo = 1; hi = 4; }
        else if (!strcmp(flag, "--steps")) { dest = &steps; lo = 2; hi = 24; }
        else if (!strcmp(flag, "--seed")) { dest = &seed; lo = 0; hi = 2147483647L; }
        else goto misuse;
        if (take_flag(argc, argv, &i, dest, lo, hi, &bad) < 0) goto misuse;
    }

    struct knob knobs[MAX_KNOBS];
    int nknobs = build_knobs(knobs);
    int order[MAX_KNOBS];
    for (int i = 0; i < nknobs; i++) order[i] = i;
    uint64_t state = (uint64_t)seed;
    shuffle(order, nknobs, &state);

    int search_frames[LOOP_FRAMES], dense_frames[LOOP_FRAMES], confirm_frames[LOOP_FRAMES];
    frames_of(search_frames, (int)samples, 0);
    frames_of(dense_frames, (int)dense_samples, 2);
    frames_of(confirm_frames, (int)confirm_samples, 1);

    int zeros[MAX_KNOBS] = {0};
    int stagger[MAX_KNOBS];
    for (int i = 0; i < nknobs; i++) stagger[i] = (int)(mix(&state) % (uint64_t)steps);

    clock_t t0 = clock();
    int evaluations = 0;
    fprintf(stderr, "choreograph: start 1/2\n");
    if (descent((int)size, search_frames, (int)samples, (int)passes, (int)steps,
                knobs, nknobs, order, zeros, &evaluations) < 0) goto score_failed;
    fprintf(stderr, "choreograph: start 2/2\n");
    if (descent((int)size, search_frames, (int)samples, (int)passes, (int)steps,
                knobs, nknobs, order, stagger, &evaluations) < 0) goto score_failed;

    struct pose finals[MAX_FINALISTS];
    int nfinal = 0;
    const int *found[3];
    int zero_steps[MAX_KNOBS] = {0};
    found[0] = zero_steps;
    found[1] = zeros;
    found[2] = stagger;
    for (int i = 0; i < 3 && nfinal < MAX_FINALISTS; i++) {
        int seen = 0;
        for (int j = 0; j < nfinal; j++)
            if (same_values(finals[j].values, found[i], nknobs)) seen = 1;
        if (seen) continue;
        memcpy(finals[nfinal].values, found[i], sizeof(int) * (size_t)nknobs);
        nfinal++;
    }

    double fold[CELLS], orient[CELLS];
    int dense_evaluations = 0, confirm_evaluations = 0;
    for (int i = 0; i < nfinal; i++) {
        pose_from_steps(knobs, nknobs, finals[i].values, (int)steps, fold, orient);
        if (score_pose((int)size, search_frames, (int)samples, fold, orient,
                       &finals[i].search_score, &finals[i].search_mass) < 0)
            goto score_failed;
        if (score_pose((int)dense_size, dense_frames, (int)dense_samples, fold, orient,
                       &finals[i].dense_score, &finals[i].dense_mass) < 0)
            goto score_failed;
        dense_evaluations++;
        if (score_pose((int)confirm_size, confirm_frames, (int)confirm_samples, fold, orient,
                       &finals[i].confirm_score, &finals[i].confirm_mass) < 0)
            goto score_failed;
        confirm_evaluations++;
    }

    int best = 0;
    for (int i = 1; i < nfinal; i++)
        if (finals[i].dense_score < finals[best].dense_score) best = i;
    int improved = best != 0
        && finals[best].dense_score < finals[0].dense_score * (1.0 - MARGIN)
        && finals[best].confirm_score < finals[0].confirm_score * (1.0 - MARGIN);
    double cpu = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;

    printf("seed %ld\n", seed);
    printf("loop_frames %d\n", LOOP_FRAMES);
    printf("lattice %ld\n", steps);
    printf("passes %ld\n", passes);
    printf("search_size %ld\n", size);
    printf("search_samples %ld\n", samples);
    printf("dense_size %ld\n", dense_size);
    printf("dense_samples %ld\n", dense_samples);
    printf("confirm_size %ld\n", confirm_size);
    printf("confirm_samples %ld\n", confirm_samples);
    printf("evaluations %d\n", evaluations);
    printf("dense_evaluations %d\n", dense_evaluations);
    printf("confirm_evaluations %d\n", confirm_evaluations);
    printf("cpu_s %.3f\n", cpu);
    printf("margin %.3f\n", MARGIN);
    printf("objective pile_square_plus_neighbor\n");
    printf("weights 4 2 1\n");
    printf("finalists %d\n", nfinal);
    for (int i = 0; i < nfinal; i++) {
        printf("finalist %d search_score %.17g\n", i, finals[i].search_score);
        printf("finalist %d search_mass %.17g\n", i, finals[i].search_mass);
        printf("finalist %d dense_score %.17g\n", i, finals[i].dense_score);
        printf("finalist %d dense_mass %.17g\n", i, finals[i].dense_mass);
        printf("finalist %d confirm_score %.17g\n", i, finals[i].confirm_score);
        printf("finalist %d confirm_mass %.17g\n", i, finals[i].confirm_mass);
        char key[64];
        snprintf(key, sizeof key, "finalist %d fold_steps", i);
        print_steps(key, knobs, nknobs, finals[i].values, 0);
        snprintf(key, sizeof key, "finalist %d orient_steps", i);
        print_steps(key, knobs, nknobs, finals[i].values, 1);
    }
    printf("baseline_search_score %.17g\n", finals[0].search_score);
    printf("baseline_search_mass %.17g\n", finals[0].search_mass);
    printf("baseline_dense_score %.17g\n", finals[0].dense_score);
    printf("baseline_dense_mass %.17g\n", finals[0].dense_mass);
    printf("baseline_confirm_score %.17g\n", finals[0].confirm_score);
    printf("baseline_confirm_mass %.17g\n", finals[0].confirm_mass);
    printf("candidate_search_score %.17g\n", finals[best].search_score);
    printf("candidate_search_mass %.17g\n", finals[best].search_mass);
    printf("candidate_dense_score %.17g\n", finals[best].dense_score);
    printf("candidate_dense_mass %.17g\n", finals[best].dense_mass);
    printf("candidate_confirm_score %.17g\n", finals[best].confirm_score);
    printf("candidate_confirm_mass %.17g\n", finals[best].confirm_mass);
    print_steps("candidate_fold_steps", knobs, nknobs, finals[best].values, 0);
    print_steps("candidate_orient_steps", knobs, nknobs, finals[best].values, 1);
    printf("improved %s\n", improved ? "yes" : "no");
    return 0;
score_failed:
    fputs("choreograph: overlap scoring failed\n", stderr);
    return 1;
misuse:
    complaint(bad);
    usage(stderr);
    return 1;
}
