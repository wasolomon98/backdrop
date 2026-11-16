/*
 * hamlet_view.h -- Graphite frame of the pinned village, with cycle reroll.
 * Working name.
 *
 * Provides: a clocked view over hamlet_world that rerolls the village
 * every cycle (HAMLET_CYCLE_TICKS ticks unless it is tuned, or sooner
 * if the village is empty), and draws a 1920x1080 Graphite frame.
 * Chrome (title, cycle, seed, tick, log) sits outside the Super+Enter
 * write-panel box at (480, 280) 960x520. ISO C99 plus POSIX open for
 * the seed file; the same seed and time yield the same pixels.
 */
#ifndef HAMLET_VIEW_H
#define HAMLET_VIEW_H

#include "hamlet_world.h"
#include <stdint.h>

enum {
    HAMLET_FRAME_W = 1920,
    HAMLET_FRAME_H = 1080,
    HAMLET_TICK_HZ = 4,          /* ticks per second on the display clock */
    HAMLET_CELL = 48,
    HAMLET_GRID_X = 696,         /* (1920-11*48)/2, 8-grid */
    HAMLET_GRID_Y = 176,         /* 8-grid; under the 64 px header */
    HAMLET_HEADER_X = 32,
    HAMLET_HEADER_Y = 16,
    HAMLET_HEADER_H = 48,
    HAMLET_LOG_X = 32,
    HAMLET_LOG_Y = 816,          /* below the write-panel (y=800) */
    HAMLET_LOG_LH = 20,          /* 4-grid line height */
    HAMLET_LOG_MAX = 12
};

/* Graphite roles (VISUAL.md), 0xRRGGBB. */
#define HAMLET_COL_BG      0xFAFAFAu
#define HAMLET_COL_BG_ALT  0xEEEEEFu
#define HAMLET_COL_FG      0x202124u
#define HAMLET_COL_FG_DIM  0x5F6368u
#define HAMLET_COL_BORDER  0xD0D0D4u
#define HAMLET_COL_ACCENT  0xC8102Eu
#define HAMLET_COL_OK      0x2E6E32u
#define HAMLET_COL_INFO    0x0055C3u

#define HAMLET_SEED_FILE "hamlet.seed"

/* 8 hours of display clock, for --cycle-stats. */
#define HAMLET_STATS_TICKS (8LL * 3600 * HAMLET_TICK_HZ)

typedef struct {
    int base_seed;
    int cycle;
    long long total_ticks;
    long long cycle_start;      /* total_ticks when this cycle began */
    int ready;
    int seed_from_file;         /* re-read HAMLET_SEED_FILE at cycle start */
    hamlet_world w;
    hamlet_tuning tune;         /* what every cycle's world plays by */
} hamlet_view;

int hamlet_cycle_seed(int base, int cycle);

/* Open with a pinned seed (ignore hamlet.seed). */
void hamlet_view_open(hamlet_view *v, int seed);
/* Open from hamlet.seed in the cwd, or 1 if the file is missing. */
void hamlet_view_open_default(hamlet_view *v);
/* Play every cycle by *t from here on; NULL is the defaults, which an
 * open sets. Each cycle's world is made with hamlet_world_init_tuned,
 * and t->cycle_ticks is the cycle's length. The view begins again at
 * its first cycle and tick 0, as after a backward seek. 0; or -1,
 * with v as it was, if a value of *t is out of range
 * (hamlet_tuning_check). */
int hamlet_view_tune(hamlet_view *v, const hamlet_tuning *t);
/* Advance the display clock to total_ticks. If the world stops on an
 * error (hamlet_world_error), the clock keeps counting, the frame is
 * the title alone, and the cycle is rerolled when its cycle_ticks are
 * up. If the tables did not load (!ready), the clock keeps counting
 * and the load is retried at most once per seek, and only when a
 * cycle boundary has passed: at most once per cycle_ticks, so a
 * failed load is logged once per cycle. */
void hamlet_view_seek(hamlet_view *v, long long total_ticks);
void hamlet_view_seek_time(hamlet_view *v, double t_sec);

/* Run `ticks` display ticks from a pinned seed and count cycle lengths.
 * short10 is the number of cycles that ended within 10 ticks. Returns
 * 0, or -1 with nothing counted if the tables do not load. */
int hamlet_view_cycle_stats(int seed, long long ticks,
                            int *cycles, int *short10, int *full);
void hamlet_view_draw(const hamlet_view *v, uint32_t *px, int w, int h,
                     int stride_bytes, double drift_x, double drift_y);
int hamlet_view_write_ppm(const hamlet_view *v, const char *path,
                          double drift_x, double drift_y);

#endif
