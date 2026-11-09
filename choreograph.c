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
 * --objective motif is a separate search. It does not change the overlap
 * candidate. Design note (unreviewed by Solomon): motif quality is open
 * half-step nested poses plus an outer triangle/square separation, then a
 * bounded pass that lowers between-motif pile without giving that quality back.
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
          "          [--seed N] [--objective overlap|motif]\n"
          "  Offline phase search for the 240-frame layers loop. No desktop, no file.\n"
          "  overlap defaults: -s 128 -n 60 --dense-size 192 --dense-samples 120\n"
          "            --confirm-size 256 --confirm-samples 240 --passes 2 --steps 12\n"
          "            --seed 20261108\n"
          "  motif defaults: -s 96 -n 24 --confirm-size 160 --confirm-samples 240\n"
          "            --passes 2 --steps 120 --seed 20261109\n"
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

#define MOTIF_KEEP 0.98
#define MOTIF_BEAT 0.08

static const char *motif_name[4] = {
    "nested_opposing_triangles",
    "nested_square_diamond",
    "nested_pentagon_halfstep",
    "outer_triangle_square"
};

static double grid_frame_mass(const struct grid *g, int sample)
{
    double e = 0.0;
    for (int a = 0; a < CELLS; a++)
        for (int b = a + 1; b < CELLS; b++) {
            size_t ab = ((size_t)sample * CELLS + (size_t)a) * CELLS + (size_t)b;
            e += scene_layers_pair_weight(a, b) * (g->raw[ab] / 255.0);
        }
    return e;
}

static double motif_gate(double pos, const double *fold, const double *orient)
{
    struct scene_layers_motif m;
    double gate;
    scene_layers_motif_at(pos, fold, orient, &m);
    gate = m.triangle;
    if (m.square > gate) gate = m.square;
    if (m.pentagon > gate) gate = m.pentagon;
    if (m.compound > gate) gate = m.compound;
    if (gate < 0) gate = 0;
    if (gate > 1) gate = 1;
    return gate;
}

static double grid_between(const struct grid *g, const double *fold, const double *orient)
{
    double sum = 0.0;
    for (int s = 0; s < g->samples; s++)
        sum += grid_frame_mass(g, s) * (1.0 - motif_gate(g->pos[s], fold, orient));
    return sum;
}

static void motif_means(const int *frames, int count, const double *fold, const double *orient,
                        double mean[4], double *sum_mean)
{
    double acc[4] = {0, 0, 0, 0};
    for (int i = 0; i < count; i++) {
        struct scene_layers_motif m;
        double pos = (double)frames[i] / (double)LOOP_FRAMES;
        scene_layers_motif_at(pos, fold, orient, &m);
        acc[0] += m.triangle;
        acc[1] += m.square;
        acc[2] += m.pentagon;
        acc[3] += m.compound;
    }
    for (int k = 0; k < 4; k++) mean[k] = count ? acc[k] / (double)count : 0;
    *sum_mean = mean[0] + mean[1] + mean[2] + mean[3];
}

static double even_motif(const double *fold, const double *orient)
{
    int frames[LOOP_FRAMES / 2];
    double mean[4], sum;
    for (int i = 0; i < LOOP_FRAMES / 2; i++) frames[i] = i * 2;
    motif_means(frames, LOOP_FRAMES / 2, fold, orient, mean, &sum);
    return sum;
}

/* Analytic half-step / separation score on the even frames. Raster is not used. */
static int motif_descent(int passes, int lattice, const struct knob *knobs, int nknobs,
                         const int *order, int *values, int *evaluations)
{
    double fold[CELLS], orient[CELLS];
    for (int pass = 0; pass < passes; pass++) {
        fprintf(stderr, "choreograph: motif pass %d/%d\n", pass + 1, passes);
        for (int oi = 0; oi < nknobs; oi++) {
            int k = order[oi];
            int current = values[k];
            int best = current;
            double best_score;
            pose_from_steps(knobs, nknobs, values, lattice, fold, orient);
            best_score = even_motif(fold, orient);
            (*evaluations)++;
            for (int step = 0; step < lattice; step++) {
                double score;
                if (step == current) continue;
                values[k] = step;
                pose_from_steps(knobs, nknobs, values, lattice, fold, orient);
                score = even_motif(fold, orient);
                (*evaluations)++;
                if (score > best_score) { best_score = score; best = step; }
            }
            values[k] = best;
        }
    }
    return 0;
}

static void dwell_of(const double *q, int n, double thresh, int *nruns, int *longest, int *mid)
{
    int runs = 0, best = 0, at = 0, i = 0;
    while (i < n) {
        int start, len;
        if (q[i] <= thresh) { i++; continue; }
        start = i;
        len = 0;
        while (i < n && q[i] > thresh) { len++; i++; }
        runs++;
        if (len > best) { best = len; at = start + len / 2; }
    }
    if (n > 1 && q[0] > thresh && q[n - 1] > thresh) {
        int head = 0, tail = 0, j = n - 1, len;
        while (head < n && q[head] > thresh) head++;
        while (j >= 0 && q[j] > thresh) { tail++; j--; }
        if (head + tail < n) {
            runs--;
            len = head + tail;
            if (len > best) { best = len; at = (n - tail + len / 2) % n; }
        }
    }
    *nruns = runs;
    *longest = best;
    *mid = at;
}

static int motif_search(int size, int samples, int confirm_size, int confirm_samples,
                        int passes, int steps, long seed)
{
    struct knob knobs[MAX_KNOBS];
    int nknobs = build_knobs(knobs);
    int order[MAX_KNOBS], zeros[MAX_KNOBS] = {0}, stagger[MAX_KNOBS];
    int chosen[MAX_KNOBS], raw[MAX_KNOBS];
    uint64_t state = (uint64_t)seed;
    clock_t t0 = clock();
    int evaluations = 0, refine_evaluations = 0;
    double fold[CELLS], orient[CELLS];
    double raw_motif, chosen_motif, keep;
    struct grid pile, confirm;
    int pile_frames[LOOP_FRAMES], confirm_frames[LOOP_FRAMES];
    double base_between, phases_fold[CELLS], phases_orient[CELLS];
    const char *use_name;
    int use_steps_arr[MAX_KNOBS];
    int improved = 0, tradeoff = 0, dwell_ok = 1;
    double cpu;

    for (int i = 0; i < nknobs; i++) order[i] = i;
    shuffle(order, nknobs, &state);
    for (int i = 0; i < nknobs; i++) stagger[i] = (int)(mix(&state) % (uint64_t)steps);
    fprintf(stderr, "choreograph: motif start 1/2\n");
    motif_descent(passes, steps, knobs, nknobs, order, zeros, &evaluations);
    fprintf(stderr, "choreograph: motif start 2/2\n");
    motif_descent(passes, steps, knobs, nknobs, order, stagger, &evaluations);
    pose_from_steps(knobs, nknobs, zeros, steps, fold, orient);
    raw_motif = even_motif(fold, orient);
    pose_from_steps(knobs, nknobs, stagger, steps, fold, orient);
    chosen_motif = even_motif(fold, orient);
    {
        int take_raw = raw_motif > chosen_motif || raw_motif == chosen_motif;
        if (raw_motif == chosen_motif)
            for (int i = 0; i < nknobs; i++) {
                if (zeros[i] == stagger[i]) continue;
                take_raw = zeros[i] < stagger[i];
                break;
            }
        if (take_raw) {
            memcpy(raw, zeros, sizeof(int) * (size_t)nknobs);
            chosen_motif = raw_motif;
        } else memcpy(raw, stagger, sizeof(int) * (size_t)nknobs);
    }
    memcpy(chosen, raw, sizeof(int) * (size_t)nknobs);

    frames_of(pile_frames, samples, 0);
    if (grid_open(&pile, size, pile_frames, samples) < 0) return -1;
    pose_from_steps(knobs, nknobs, chosen, steps, fold, orient);
    if (grid_fill(&pile, fold, orient) < 0) { grid_close(&pile); return -1; }
    keep = chosen_motif * MOTIF_KEEP;
    fprintf(stderr, "choreograph: pile refinement\n");
    for (int oi = 0; oi < nknobs; oi++) {
        int k = order[oi];
        int current = chosen[k];
        int best = current;
        int painted = current;
        double best_between;
        pose_from_steps(knobs, nknobs, chosen, steps, fold, orient);
        best_between = grid_between(&pile, fold, orient);
        for (int step = 0; step < steps; step++) {
            double score, between;
            if (step == current) continue;
            chosen[k] = step;
            pose_from_steps(knobs, nknobs, chosen, steps, fold, orient);
            if (grid_retouch(&pile, knobs[k].cell, fold, orient) < 0) {
                grid_close(&pile); return -1;
            }
            painted = step;
            refine_evaluations++;
            score = even_motif(fold, orient);
            if (score < keep) continue;
            between = grid_between(&pile, fold, orient);
            if (between < best_between) { best_between = between; best = step; }
        }
        chosen[k] = best;
        if (painted != best) {
            pose_from_steps(knobs, nknobs, chosen, steps, fold, orient);
            if (grid_retouch(&pile, knobs[k].cell, fold, orient) < 0) {
                grid_close(&pile); return -1;
            }
        }
    }
    grid_close(&pile);

    if (confirm_samples == LOOP_FRAMES) {
        for (int i = 0; i < LOOP_FRAMES; i++) confirm_frames[i] = i;
    } else frames_of(confirm_frames, confirm_samples, 1);
    if (grid_open(&confirm, confirm_size, confirm_frames, confirm_samples) < 0) return -1;

    {
        int even[LOOP_FRAMES / 2], odd[LOOP_FRAMES / 2];
        double zero_fold[CELLS] = {0}, zero_orient[CELLS] = {0};
        const char *names[3] = { "baseline", "phases", "candidate" };
        double folds[3][CELLS], orients[3][CELLS];
        int cand_ok_dwell = 1;
        double base_sum = 0, phase_sum = 0, cand_sum = 0;
        double pose_mass[3] = {0, 0, 0};
        scene_layers_phases_offsets(phases_fold, phases_orient);
        pose_from_steps(knobs, nknobs, chosen, steps, fold, orient);
        memcpy(folds[0], zero_fold, sizeof zero_fold);
        memcpy(orients[0], zero_orient, sizeof zero_orient);
        memcpy(folds[1], phases_fold, sizeof phases_fold);
        memcpy(orients[1], phases_orient, sizeof phases_orient);
        memcpy(folds[2], fold, sizeof fold);
        memcpy(orients[2], orient, sizeof orient);
        for (int i = 0; i < LOOP_FRAMES / 2; i++) { even[i] = i * 2; odd[i] = i * 2 + 1; }
        printf("seed %ld\n", seed);
        printf("loop_frames %d\n", LOOP_FRAMES);
        printf("lattice %d\n", steps);
        printf("passes %d\n", passes);
        printf("search_size %d\n", size);
        printf("search_samples %d\n", samples);
        printf("confirm_size %d\n", confirm_size);
        printf("confirm_samples %d\n", confirm_samples);
        printf("evaluations %d\n", evaluations);
        printf("refine_evaluations %d\n", refine_evaluations);
        printf("objective motif_then_between_pile\n");
        printf("motif_keep %.2f\n", MOTIF_KEEP);
        printf("exact_hexagram no\n");
        printf("exact_octagram no\n");
        printf("exact_pentagram no\n");
        printf("exact_vesica no\n");
        printf("exact_golden_ratio no\n");
        printf("circle_radii 1 0.5 0.25 0.125\n");
        printf("circle_centers 0\n");
        printf("radius_ratio 2\n");
        for (int p = 0; p < 3; p++) {
            double mean_even[4], mean_odd[4], mean_all[4], sum_even, sum_odd;
            double mass = 0, coincidence = 0, between;
            double series[4][LOOP_FRAMES];
            motif_means(even, LOOP_FRAMES / 2, folds[p], orients[p], mean_even, &sum_even);
            motif_means(odd, LOOP_FRAMES / 2, folds[p], orients[p], mean_odd, &sum_odd);
            if (grid_fill(&confirm, folds[p], orients[p]) < 0) {
                grid_close(&confirm); return -1;
            }
            grid_score(&confirm, &coincidence, &mass);
            between = grid_between(&confirm, folds[p], orients[p]);
            pose_mass[p] = mass;
            printf("pose %s even_motif %.17g\n", names[p], sum_even);
            printf("pose %s odd_motif %.17g\n", names[p], sum_odd);
            printf("pose %s confirm_mass %.17g\n", names[p], mass);
            printf("pose %s confirm_score %.17g\n", names[p], coincidence);
            printf("pose %s between_mass %.17g\n", names[p], between);
            for (int term = 0; term < 4; term++) {
                int runs = 0, longest = 0, mid = 0;
                for (int f = 0; f < confirm_samples; f++) {
                    struct scene_layers_motif m;
                    double pos = (double)confirm_frames[f] / (double)LOOP_FRAMES;
                    scene_layers_motif_at(pos, folds[p], orients[p], &m);
                    series[term][f] = term == 0 ? m.triangle : term == 1 ? m.square
                                    : term == 2 ? m.pentagon : m.compound;
                }
                dwell_of(series[term], confirm_samples, 0.50, &runs, &longest, &mid);
                {
                    double acc = 0;
                    for (int f = 0; f < confirm_samples; f++) acc += series[term][f];
                    mean_all[term] = acc / (double)confirm_samples;
                }
                printf("pose %s %s_mean %.17g\n", names[p], motif_name[term], mean_all[term]);
                printf("pose %s %s_runs %d\n", names[p], motif_name[term], runs);
                printf("pose %s %s_longest %d\n", names[p], motif_name[term], longest);
            }
            if (p == 0) base_sum = sum_odd;
            if (p == 1) phase_sum = sum_odd;
            if (p == 2) {
                cand_sum = sum_odd;
                base_between = 0; /* set below from printed baseline; recompute */
                for (int term = 0; term < 3; term++) {
                    int runs = 0, longest = 0, mid = 0;
                    dwell_of(series[term], confirm_samples, 0.50, &runs, &longest, &mid);
                    /* One solid dwell can be the whole recurrence: the mirrored
                     * face-on later in the turn need not repeat the pointing.
                     * The loop brings that dwell back. A spike under 6 frames
                     * does not count. */
                    if (runs < 1 || longest < 6 || mean_all[term] < 0.025) cand_ok_dwell = 0;
                    if (mean_even[term] > 0.02 && mean_odd[term] < 0.5 * mean_even[term])
                        cand_ok_dwell = 0;
                }
            }
        }
        /* Recompute baseline between for the tradeoff flag. */
        if (grid_fill(&confirm, folds[0], orients[0]) < 0) {
            grid_close(&confirm); return -1;
        }
        base_between = grid_between(&confirm, folds[0], orients[0]);
        if (grid_fill(&confirm, folds[2], orients[2]) < 0) {
            grid_close(&confirm); return -1;
        }
        {
            double cand_between = grid_between(&confirm, folds[2], orients[2]);
            tradeoff = cand_between > base_between * 1.02;
            printf("compete_with_phases %s\n", pose_mass[2] > pose_mass[1] ? "yes" : "no");
            improved = cand_ok_dwell
                && cand_sum > base_sum + MOTIF_BEAT
                && cand_sum > phase_sum + MOTIF_BEAT;
            dwell_ok = cand_ok_dwell;
        }
        use_name = "candidate";
        memcpy(use_steps_arr, chosen, sizeof(int) * (size_t)nknobs);
        for (int term = 0; term < 4; term++) {
            int runs = 0, longest = 0, mid = 0;
            double series[LOOP_FRAMES];
            double q, fa, fb, off, target;
            int cross, contained;
            int frame;
            for (int f = 0; f < confirm_samples; f++) {
                struct scene_layers_motif m;
                double pos = (double)confirm_frames[f] / (double)LOOP_FRAMES;
                scene_layers_motif_at(pos, folds[2], orients[2], &m);
                series[f] = term == 0 ? m.triangle : term == 1 ? m.square
                          : term == 2 ? m.pentagon : m.compound;
            }
            dwell_of(series, confirm_samples, 0.50, &runs, &longest, &mid);
            frame = confirm_frames[mid];
            scene_layers_motif_term(term, (double)frame / (double)LOOP_FRAMES,
                                    folds[2], orients[2], &q, &fa, &fb, &off, &target,
                                    &cross, &contained);
            printf("moment %s frame %d time_s %.4f quality %.17g\n",
                   motif_name[term], frame, frame / 20.0, q);
            printf("moment %s face_a %.17g face_b %.17g offset_deg %.17g target_deg %.17g\n",
                   motif_name[term], fa, fb, off, target);
            printf("moment %s crossings %d contained %d\n", motif_name[term], cross, contained);
        }
        (void)use_name;
        print_steps("candidate_fold_steps", knobs, nknobs, use_steps_arr, 0);
        print_steps("candidate_orient_steps", knobs, nknobs, use_steps_arr, 1);
        printf("dwell_ok %s\n", dwell_ok ? "yes" : "no");
        printf("tradeoff %s\n", tradeoff ? "yes" : "no");
        cpu = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;
        printf("cpu_s %.3f\n", cpu);
        printf("improved %s\n", improved ? "yes" : "no");
    }
    grid_close(&confirm);
    return 0;
}

int main(int argc, char **argv)
{
    long size = 128, samples = 60, dense_size = 192, dense_samples = 120;
    long confirm_size = 256, confirm_samples = 240, passes = 2, steps = 12;
    long seed = 20261108;
    int objective = 0, setf = 0;
    const char *bad = "missing value";
    for (int i = 1; i < argc; i++) {
        const char *flag = argv[i];
        bad = flag;
        long *dest = NULL, lo = 0, hi = 0;
        if (!strcmp(flag, "-h") || !strcmp(flag, "--help")) { usage(stdout); return 0; }
        if (!strcmp(flag, "--objective")) {
            if (++i == argc) goto misuse;
            bad = argv[i];
            if (!strcmp(argv[i], "overlap")) objective = 0;
            else if (!strcmp(argv[i], "motif")) objective = 1;
            else goto misuse;
            continue;
        }
        if (!strcmp(flag, "-s")) { dest = &size; lo = 16; hi = 512; setf |= 1; }
        else if (!strcmp(flag, "-n")) { dest = &samples; lo = 2; hi = LOOP_FRAMES; setf |= 2; }
        else if (!strcmp(flag, "--dense-size")) { dest = &dense_size; lo = 16; hi = 512; }
        else if (!strcmp(flag, "--dense-samples")) {
            dest = &dense_samples; lo = 2; hi = LOOP_FRAMES;
        } else if (!strcmp(flag, "--confirm-size")) {
            dest = &confirm_size; lo = 16; hi = 512; setf |= 4;
        } else if (!strcmp(flag, "--confirm-samples")) {
            dest = &confirm_samples; lo = 2; hi = LOOP_FRAMES; setf |= 8;
        } else if (!strcmp(flag, "--passes")) { dest = &passes; lo = 1; hi = 4; setf |= 16; }
        else if (!strcmp(flag, "--steps")) { dest = &steps; lo = 2; hi = 120; setf |= 32; }
        else if (!strcmp(flag, "--seed")) { dest = &seed; lo = 0; hi = 2147483647L; setf |= 64; }
        else goto misuse;
        if (take_flag(argc, argv, &i, dest, lo, hi, &bad) < 0) goto misuse;
    }
    if (objective == 1) {
        if (!(setf & 1)) size = 96;
        if (!(setf & 2)) samples = 24;
        if (!(setf & 4)) confirm_size = 160;
        if (!(setf & 8)) confirm_samples = 240;
        if (!(setf & 16)) passes = 2;
        if (!(setf & 32)) steps = 120;
        if (!(setf & 64)) seed = 20261109;
        if (motif_search((int)size, (int)samples, (int)confirm_size, (int)confirm_samples,
                         (int)passes, (int)steps, seed) < 0)
            goto score_failed;
        return 0;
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
