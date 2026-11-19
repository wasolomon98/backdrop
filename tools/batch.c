/*
 * tools/batch.c -- hamlet-batch: play many seeds with no window and
 * report numbers (working name).
 *
 * Provides: the batch runner. It plays display cycles as the monitor
 * does, or a bare world for a number of ticks, over a range of seeds;
 * it writes one row of counts for each cycle, a summary of the rows,
 * and a report for each creature its two detectors catch standing
 * still or stepping between two tiles. --set runs it with one of the
 * world's tunables changed, and --compare sets two files of rows side
 * by side. --mode plate is the plate's runner, tools/batch_plate.c,
 * which reads its own flags.
 *
 * Assumptions: ISO C99, the hamlet library, and POSIX for the workers
 * of -j (fork, pipe, poll, waitpid) and the clock of the timing line.
 * Not one of the files vigil links. A source in the spellbook's sense:
 * flags only, nothing read from stdin. Everything it prints on stdout
 * and into its files is worked out in whole numbers from the worlds
 * alone, so two runs give the same bytes whatever -j is; the one line
 * with a clock in it goes to stderr.
 */

/* Local Headers */
#include "batch_plate.h"
#include "hamlet_defs.h"
#include "hamlet_view.h"
#include "hamlet_world.h"

/* Standard Headers */
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static const char *prog = "hamlet-batch";

enum {
    MODE_DISPLAY = 0,
    MODE_WORLD,
    OSC_MIN = 4,                /* fewer positions than A B A B say nothing */
    OSC_MAX = 64,
    JOBS_MAX = 64,
    ROWS_MAX = 1000000,         /* cycles in one run; a row is 328 bytes */
    NAME_CAP = 40
};

/* The most a count may be, in a row that is read or in a column's
 * sum. The summary multiplies a sum by a million at most (events per
 * 1,000 ticks, in thousandths), and this times that still fits. A run
 * at the limit of rows comes nowhere near it. */
#define COUNT_MAX 9000000000000LL

/* How a cycle ended. */
enum {
    OUT_BOTH = 0,               /* both factions have someone alive */
    OUT_F0,                     /* only faction 0 has */
    OUT_F1,
    OUT_NONE,                   /* the village is empty */
    OUT_ERROR,                  /* the world stopped (hamlet_world_error) */
    OUT_N
};
static const char *const OUTCOME[OUT_N] = {
    "both", "f0", "f1", "none", "error"
};

enum {
    DET_STUCK = 0,
    DET_OSC,
    DET_N
};
static const char *const DETECTOR[DET_N] = { "stuck", "osc" };

/* The columns of a row, in the order they are written. Three groups
 * have one column for each name of a table of the library, so a new
 * verb, choice or block brings its column with it. */
enum {
    C_SEED = 0,
    C_CYCLE,
    C_CYCLE_SEED,
    C_END_TICK,
    C_OUTCOME,                  /* written as its word */
    C_FIRST_ZERO,               /* a tick, or -1: written as "-" */
    C_GONE,                     /* likewise */
    C_PEAK_POP,
    C_FINAL_F0,
    C_FINAL_F1,
    C_LEAD_CHANGES,
    C_VERB,                     /* n_<verb>, HAMLET_NVERB of them */
    C_VERBS_SEEN = C_VERB + HAMLET_NVERB,
    C_LOST,
    C_CREATURES,
    C_CREATURE_TICKS,
    C_F0_TICKS,
    C_F1_TICKS,
    C_STUCK,
    C_STUCK_LONGEST,
    C_STUCK_TICKS,
    C_STUCK_ACT,                /* stuck_act_<choice>, HAMLET_NCHOSE */
    C_STUCK_BY = C_STUCK_ACT + HAMLET_NCHOSE,   /* stuck_by_<block> */
    C_OSC = C_STUCK_BY + HAMLET_NBLOCK,
    NCOL
};

/* One cycle's numbers. */
typedef struct {
    long long v[NCOL];
} row;

/* One creature a detector caught. */
typedef struct {
    int seed;
    int cycle;
    long long tick;
    int det;                    /* DET_ */
    int id;
    int kind;
    int x;
    int y;
    int chose;                  /* its last_act */
    int block;                  /* its last_block */
} report;

/* What a run was asked for. */
typedef struct {
    int mode;
    int seed_lo;
    int seed_hi;
    int cycles;                 /* display mode: cycles for each seed */
    long long ticks;            /* world mode: ticks for each seed */
    int jobs;
    int stuck_k;
    int osc_m;
    hamlet_tuning tune;
    const char *rows_path;
    const char *reports_path;
    int want_reports;           /* keep each report, not only count it */
} config;

/* What is known of one creature from tick to tick. */
typedef struct {
    int id;                     /* 0: nobody is followed in this slot */
    int x;
    int y;
    int acted;                  /* an event of this tick was its own */
    long long idle;             /* ticks since it moved or acted */
    int npos;                   /* positions kept, OSC_MAX at most */
    int head;                   /* where the next one goes */
    int px[OSC_MAX];
    int py[OSC_MAX];
    int osc_on;                 /* inside an oscillation already told */
} track;

/* One cycle while it is being measured. */
typedef struct {
    row r;
    track t[HAMLET_MAX_ACTORS];
    long long next_seq;         /* the event reader's place */
    int leader;                 /* -1 until a faction has led */
    long long zero_since[2];    /* the tick faction f emptied; -1 if not */
    int seen[HAMLET_NVERB];
} meter;

/* Where rows and reports go as they are made: kept here, or written
 * down a pipe to the process that keeps them. */
typedef struct {
    FILE *pipe;                 /* NULL: keep */
    row *rows;
    size_t nrows;
    size_t cap_rows;
    report *reps;
    size_t nreps;
    size_t cap_reps;
    int failed;                 /* out of memory, or the pipe broke */
} sink;

static char COLNAME[NCOL][NAME_CAP];
static int names_cut;           /* a name did not fit NAME_CAP */

/* --------------------------------------------------------------------------- */
/* Small things.                                                                */
/* --------------------------------------------------------------------------- */

/* A string from outside is escaped when it is printed (CONTRACT 14). */
static void put_escaped(FILE *out, const char *s)
{
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;

        if (c < 0x20 || c == 0x7f || c == '\\')
            fprintf(out, "\\%03o", (unsigned)c);
        else
            putc(c, out);
    }
}

/* A refusal that names what it will not take. Returns 1, the exit. */
static int refuse(const char *why, const char *what)
{
    fprintf(stderr, "%s: %s", prog, why);
    if (what != NULL) {
        fputs(": ", stderr);
        put_escaped(stderr, what);
    }
    putc('\n', stderr);
    return 1;
}

/* The len bytes at s as a whole number in lo..hi: digits and nothing
 * else. 1, or 0 if they are not one. */
static int parse_num(const char *s, size_t len, long long lo, long long hi,
                     long long *out)
{
    long long v = 0;
    size_t i;

    if (len == 0)
        return 0;
    for (i = 0; i < len; i++) {
        if (s[i] < '0' || s[i] > '9')
            return 0;
        v = v * 10 + (s[i] - '0');
        if (v > hi)
            return 0;
    }
    if (v < lo)
        return 0;
    *out = v;
    return 1;
}

/* The name a b c into dst, which holds NAME_CAP bytes. A name that
 * does not fit is a mistake in this file or a longer word in one of
 * the library's tables: it is remembered, and nothing is printed under
 * a cut name (STYLE P9). */
static void name3(char *dst, const char *a, const char *b, const char *c)
{
    int n = snprintf(dst, NAME_CAP, "%s%s%s", a, b, c);

    if (n < 0 || n >= NAME_CAP)
        names_cut = 1;
}

static void columns_init(void)
{
    int i;

    name3(COLNAME[C_SEED], "seed", "", "");
    name3(COLNAME[C_CYCLE], "cycle", "", "");
    name3(COLNAME[C_CYCLE_SEED], "cycle_seed", "", "");
    name3(COLNAME[C_END_TICK], "end_tick", "", "");
    name3(COLNAME[C_OUTCOME], "outcome", "", "");
    name3(COLNAME[C_FIRST_ZERO], "first_zero_tick", "", "");
    name3(COLNAME[C_GONE], "gone_tick", "", "");
    name3(COLNAME[C_PEAK_POP], "peak_pop", "", "");
    name3(COLNAME[C_FINAL_F0], "final_f0", "", "");
    name3(COLNAME[C_FINAL_F1], "final_f1", "", "");
    name3(COLNAME[C_LEAD_CHANGES], "lead_changes", "", "");
    for (i = 0; i < HAMLET_NVERB; i++)
        name3(COLNAME[C_VERB + i], "n_", hamlet_log_verb_name(i), "");
    name3(COLNAME[C_VERBS_SEEN], "verbs_seen", "", "");
    name3(COLNAME[C_LOST], "lost", "", "");
    name3(COLNAME[C_CREATURES], "creatures", "", "");
    name3(COLNAME[C_CREATURE_TICKS], "creature_ticks", "", "");
    name3(COLNAME[C_F0_TICKS], "f0_ticks", "", "");
    name3(COLNAME[C_F1_TICKS], "f1_ticks", "", "");
    name3(COLNAME[C_STUCK], "stuck", "", "");
    name3(COLNAME[C_STUCK_LONGEST], "stuck_longest", "", "");
    name3(COLNAME[C_STUCK_TICKS], "stuck_ticks", "", "");
    for (i = 0; i < HAMLET_NCHOSE; i++)
        name3(COLNAME[C_STUCK_ACT + i], "stuck_act_", hamlet_choice_name(i),
              "");
    for (i = 0; i < HAMLET_NBLOCK; i++)
        name3(COLNAME[C_STUCK_BY + i], "stuck_by_", hamlet_block_name(i),
              "");
    name3(COLNAME[C_OSC], "osc", "", "");
}

/* --------------------------------------------------------------------------- */
/* The sink.                                                                    */
/* --------------------------------------------------------------------------- */

static void sink_row(sink *s, const row *r)
{
    int tag = 0;

    if (s->pipe != NULL) {
        if (fwrite(&tag, sizeof tag, 1, s->pipe) != 1 ||
            fwrite(r, sizeof *r, 1, s->pipe) != 1)
            s->failed = 1;
        return;
    }
    if (s->nrows == s->cap_rows) {
        size_t cap = s->cap_rows > 0 ? s->cap_rows * 2 : 1024;
        row *grown = realloc(s->rows, cap * sizeof *grown);

        if (grown == NULL) {
            s->failed = 1;
            return;
        }
        s->rows = grown;
        s->cap_rows = cap;
    }
    s->rows[s->nrows++] = *r;
}

static void sink_report(sink *s, const report *p)
{
    int tag = 1;

    if (s->pipe != NULL) {
        if (fwrite(&tag, sizeof tag, 1, s->pipe) != 1 ||
            fwrite(p, sizeof *p, 1, s->pipe) != 1)
            s->failed = 1;
        return;
    }
    if (s->nreps == s->cap_reps) {
        size_t cap = s->cap_reps > 0 ? s->cap_reps * 2 : 4096;
        report *grown = realloc(s->reps, cap * sizeof *grown);

        if (grown == NULL) {
            s->failed = 1;
            return;
        }
        s->reps = grown;
        s->cap_reps = cap;
    }
    s->reps[s->nreps++] = *p;
}

/* --------------------------------------------------------------------------- */
/* Measuring one cycle.                                                         */
/* --------------------------------------------------------------------------- */

static void meter_begin(meter *m, int seed, int cycle, int cycle_seed)
{
    memset(m, 0, sizeof *m);
    m->r.v[C_SEED] = seed;
    m->r.v[C_CYCLE] = cycle;
    m->r.v[C_CYCLE_SEED] = cycle_seed;
    m->r.v[C_FIRST_ZERO] = -1;
    m->r.v[C_GONE] = -1;
    m->leader = -1;
    m->zero_since[0] = -1;
    m->zero_since[1] = -1;
}

/* The slot that follows the creature with this id, or NULL. */
static track *track_of(meter *m, int id)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (id != 0 && m->t[i].id == id)
            return &m->t[i];
    }
    return NULL;
}

/* Take every event the world has logged since the last look, by the
 * reader's rule of hamlet_world.h. An event the ring dropped before
 * it was read is counted as lost, not guessed. Eating, sleeping,
 * fleeing and fighting are a creature's own doing, and so is being
 * fought: they end a stuck run. Growing, spawning and being created
 * are not. */
static void meter_events(meter *m, const hamlet_world *w)
{
    hamlet_log_event e;
    long long first = hamlet_log_seq_first(w);
    int len = hamlet_log_len(w), i;
    track *t;

    if (first + len < m->next_seq)
        m->next_seq = 0;
    if (first > m->next_seq) {
        m->r.v[C_LOST] += first - m->next_seq;
        m->next_seq = first;
    }
    for (i = (int)(m->next_seq - first); i < len; i++) {
        if (hamlet_log_event_at(w, i, &e) != 0)
            continue;
        if (e.verb < 0 || e.verb >= HAMLET_NVERB)
            continue;
        m->r.v[C_VERB + e.verb]++;
        if (!m->seen[e.verb]) {
            m->seen[e.verb] = 1;
            m->r.v[C_VERBS_SEEN]++;
        }
        if (e.verb != HAMLET_VERB_EAT && e.verb != HAMLET_VERB_SLEEP &&
            e.verb != HAMLET_VERB_FLEE && e.verb != HAMLET_VERB_FIGHT)
            continue;
        t = track_of(m, e.subj);
        if (t != NULL)
            t->acted = 1;
        if (e.verb == HAMLET_VERB_FIGHT) {
            t = track_of(m, e.obj);
            if (t != NULL)
                t->acted = 1;
        }
    }
    m->next_seq = first + len;
}

/* The leader after one more look at the two populations: the faction
 * with more living members. A tie is nobody's lead and leaves the last
 * leader standing; the first lead is not a change. Returns 1 if the
 * lead changed hands. */
static int lead_step(int *leader, int n0, int n1)
{
    int now = n0 > n1 ? 0 : n1 > n0 ? 1 : -1;
    int changed;

    if (now < 0)
        return 0;
    changed = *leader >= 0 && *leader != now;
    *leader = now;
    return changed;
}

/* 1 if the last m positions of t step between two tiles and no
 * others, turn and turn about: A B A B ... */
static int alternates(const track *t, int m)
{
    int j, a, b;

    if (t->npos < m)
        return 0;
    for (j = 0; j < m; j++) {
        a = (t->head - m + j + 2 * OSC_MAX) % OSC_MAX;
        if (j >= 2) {
            b = (a - 2 + OSC_MAX) % OSC_MAX;
            if (t->px[a] != t->px[b] || t->py[a] != t->py[b])
                return 0;
        } else if (j == 1) {
            b = (a - 1 + OSC_MAX) % OSC_MAX;
            if (t->px[a] == t->px[b] && t->py[a] == t->py[b])
                return 0;
        }
    }
    return 1;
}

static void tell(sink *out, const config *c, const meter *m,
                 const hamlet_world *w, const hamlet_actor *a, int det)
{
    report p;

    if (!c->want_reports)
        return;                 /* the row counts it all the same */
    memset(&p, 0, sizeof p);
    p.seed = (int)m->r.v[C_SEED];
    p.cycle = (int)m->r.v[C_CYCLE];
    p.tick = w->tick;
    p.det = det;
    p.id = a->id;
    p.kind = a->kind;
    p.x = a->x;
    p.y = a->y;
    p.chose = a->last_act;
    p.block = a->last_block;
    sink_report(out, &p);
}

/* One creature, one tick on: has it moved or acted, and where has it
 * been? first is 1 when it is seen for the first time, which starts
 * its count and is not a tick of standing still. */
static void track_step(meter *m, const config *c, const hamlet_world *w,
                       const hamlet_actor *a, track *t, int first, sink *out)
{
    int chose = a->last_act, block = a->last_block;

    if (first) {
        memset(t, 0, sizeof *t);
        t->id = a->id;
        m->r.v[C_CREATURES]++;
    } else if (a->x != t->x || a->y != t->y || t->acted) {
        t->idle = 0;
    } else {
        t->idle++;
        if (t->idle == c->stuck_k) {
            m->r.v[C_STUCK]++;
            m->r.v[C_STUCK_TICKS] += t->idle;
            if (chose >= 0 && chose < HAMLET_NCHOSE)
                m->r.v[C_STUCK_ACT + chose]++;
            if (block >= 0 && block < HAMLET_NBLOCK)
                m->r.v[C_STUCK_BY + block]++;
            tell(out, c, m, w, a, DET_STUCK);
        } else if (t->idle > c->stuck_k) {
            m->r.v[C_STUCK_TICKS]++;
        }
        if (t->idle > m->r.v[C_STUCK_LONGEST])
            m->r.v[C_STUCK_LONGEST] = t->idle;
    }
    t->acted = 0;
    t->x = a->x;
    t->y = a->y;
    t->px[t->head] = a->x;
    t->py[t->head] = a->y;
    t->head = (t->head + 1) % OSC_MAX;
    if (t->npos < OSC_MAX)
        t->npos++;
    if (!alternates(t, c->osc_m)) {
        t->osc_on = 0;
    } else if (!t->osc_on) {
        t->osc_on = 1;
        m->r.v[C_OSC]++;
        tell(out, c, m, w, a, DET_OSC);
    }
}

/* Look at the village as it stands after a tick (or before the first,
 * when lived is 0 and nobody has yet lived a tick). Only the village
 * is looked at: with no player there is no other scene. */
static void meter_sample(meter *m, const config *c, const hamlet_world *w,
                         int lived, sink *out)
{
    int n[2] = { 0, 0 }, i, f;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        const hamlet_actor *a = &w->actors[i];
        track *t = &m->t[i];

        if (!a->alive || a->sx != 0 || a->sy != 0) {
            t->id = 0;
            continue;
        }
        if (a->faction == 0 || a->faction == 1)
            n[a->faction]++;
        if (a->id == w->player) {
            t->id = 0;          /* the player's steps are not a mind's */
            continue;
        }
        track_step(m, c, w, a, t, t->id != a->id, out);
    }
    if (n[0] + n[1] > m->r.v[C_PEAK_POP])
        m->r.v[C_PEAK_POP] = n[0] + n[1];
    if (lived) {
        m->r.v[C_CREATURE_TICKS] += n[0] + n[1];
        m->r.v[C_F0_TICKS] += n[0];
        m->r.v[C_F1_TICKS] += n[1];
    }
    if (lead_step(&m->leader, n[0], n[1]))
        m->r.v[C_LEAD_CHANGES]++;
    if (m->r.v[C_FIRST_ZERO] < 0 && (n[0] == 0 || n[1] == 0))
        m->r.v[C_FIRST_ZERO] = w->tick;
    for (f = 0; f < 2; f++) {
        if (n[f] > 0)
            m->zero_since[f] = -1;
        else if (m->zero_since[f] < 0)
            m->zero_since[f] = w->tick;
    }
    m->r.v[C_FINAL_F0] = n[0];
    m->r.v[C_FINAL_F1] = n[1];
}

/* The cycle is over: how did it end? gone_tick is the tick from which
 * the faction that is absent at the end stayed absent; with both
 * absent, the first of the two to go. */
static void meter_end(meter *m, const hamlet_world *w, sink *out)
{
    long long z0 = m->zero_since[0], z1 = m->zero_since[1];

    m->r.v[C_END_TICK] = w->tick;
    if (hamlet_world_error(w, NULL) != 0) {
        m->r.v[C_OUTCOME] = OUT_ERROR;
    } else if (z0 < 0 && z1 < 0) {
        m->r.v[C_OUTCOME] = OUT_BOTH;
    } else if (z1 >= 0 && z0 < 0) {
        m->r.v[C_OUTCOME] = OUT_F0;
        m->r.v[C_GONE] = z1;
    } else if (z0 >= 0 && z1 < 0) {
        m->r.v[C_OUTCOME] = OUT_F1;
        m->r.v[C_GONE] = z0;
    } else {
        m->r.v[C_OUTCOME] = OUT_NONE;
        m->r.v[C_GONE] = z0 < z1 ? z0 : z1;
    }
    sink_row(out, &m->r);
}

/* Measure a world that is ready to be ticked: look at it as it
 * stands, then after every tick until its tick reaches end, or (in
 * display mode) its village is empty, or it stops; then write its
 * row. It is ticked once at least, as a hamlet_view ticks a cycle. */
static void measure(const config *c, int seed, int cycle, hamlet_world *w,
                    meter *m, sink *out, long long end)
{
    meter_begin(m, seed, cycle, w->seed);
    meter_events(m, w);
    meter_sample(m, c, w, 0, out);
    while (hamlet_world_error(w, NULL) == 0) {
        hamlet_world_tick(w);
        if (hamlet_world_error(w, NULL) != 0)
            break;
        meter_events(m, w);
        meter_sample(m, c, w, 1, out);
        if (w->tick >= end ||
            (c->mode == MODE_DISPLAY && !hamlet_village_alive(w)))
            break;
    }
    meter_end(m, w, out);
}

/* Play one cycle and measure it. In display mode this is the
 * monitor's cycle from the library's own pieces: the world of the
 * cycle's seed with its founders spaced, ticked until the cycle's
 * ticks are up or the village is empty. The world is looked at after
 * every tick, the last one too, which a reader of a hamlet_view
 * cannot do. In world mode it is a bare world for c->ticks ticks.
 * Returns 0, or -1 if the tables did not load. */
static int run_cycle(const config *c, int seed, int cycle, hamlet_world *w,
                     meter *m, sink *out)
{
    int display = c->mode == MODE_DISPLAY;

    if (hamlet_world_init_tuned(w, display ? hamlet_cycle_seed(seed, cycle) :
                                seed, &c->tune) != 0)
        return -1;
    if (display)
        hamlet_world_space_village(w);
    measure(c, seed, cycle, w, m, out,
            display ? (long long)c->tune.cycle_ticks : c->ticks);
    return 0;
}

/* Every cycle of the seeds lo, lo + step, ... up to c->seed_hi. */
static int run_seeds(const config *c, int lo, int step, sink *out)
{
    static hamlet_world w;
    static meter m;
    long long seed;
    int cycle, cycles = c->mode == MODE_DISPLAY ? c->cycles : 1;

    for (seed = lo; seed <= c->seed_hi; seed += step) {
        for (cycle = 1; cycle <= cycles; cycle++) {
            if (run_cycle(c, (int)seed, cycle, &w, &m, out) != 0)
                return -1;
            if (out->failed)
                return -1;
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------- */
/* Workers.                                                                     */
/* --------------------------------------------------------------------------- */

/* Read what the workers write until each has closed its pipe. Records
 * are a tag and a struct, and a read may end in the middle of one.
 * 0, or -1 if a pipe held something else. */
static int collect(int *fds, int n, sink *keep)
{
    enum { CAP = 1 << 16 };
    struct pollfd pfd[JOBS_MAX];
    static unsigned char buf[JOBS_MAX][CAP];
    size_t have[JOBS_MAX];
    int open_n = n, i, bad = 0;

    for (i = 0; i < n; i++) {
        pfd[i].fd = fds[i];
        pfd[i].events = POLLIN;
        have[i] = 0;
    }
    while (open_n > 0) {
        if (poll(pfd, (nfds_t)n, -1) < 0) {
            if (errno == EINTR)
                continue;
            /* Let go of the pipes, or a worker with more to say
             * would wait on a full one for ever. */
            for (i = 0; i < n; i++) {
                if (pfd[i].fd >= 0)
                    close(pfd[i].fd);
            }
            return -1;
        }
        for (i = 0; i < n; i++) {
            ssize_t got;
            size_t at = 0, need;
            int tag;

            if (pfd[i].fd < 0 ||
                !(pfd[i].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            got = read(pfd[i].fd, buf[i] + have[i], CAP - have[i]);
            if (got < 0 && errno == EINTR)
                continue;
            if (got <= 0) {
                if (got < 0 || have[i] != 0)
                    bad = 1;
                close(pfd[i].fd);
                pfd[i].fd = -1;
                open_n--;
                continue;
            }
            have[i] += (size_t)got;
            for (;;) {
                if (have[i] - at < sizeof tag)
                    break;
                memcpy(&tag, buf[i] + at, sizeof tag);
                need = sizeof tag +
                    (tag == 0 ? sizeof(row) : sizeof(report));
                if (tag != 0 && tag != 1) {
                    bad = 1;
                    at = have[i];
                    break;
                }
                if (have[i] - at < need)
                    break;
                if (tag == 0) {
                    row r;

                    memcpy(&r, buf[i] + at + sizeof tag, sizeof r);
                    sink_row(keep, &r);
                } else {
                    report p;

                    memcpy(&p, buf[i] + at + sizeof tag, sizeof p);
                    sink_report(keep, &p);
                }
                at += need;
            }
            memmove(buf[i], buf[i] + at, have[i] - at);
            have[i] -= at;
        }
    }
    return bad || keep->failed ? -1 : 0;
}

/* Wait for the n workers. 0 if each of them ended by itself and well;
 * -1 if one could not be waited for, was stopped by a signal, or said
 * it had failed. A worker's records can end on a whole one and still
 * be short of what it was to write, so this, not the pipe, is what
 * says a worker finished. */
static int reap(const int *pids, int n)
{
    int i, status, bad = 0;

    for (i = 0; i < n; i++) {
        if (waitpid((pid_t)pids[i], &status, 0) < 0 ||
            !WIFEXITED(status) || WEXITSTATUS(status) != 0)
            bad = 1;
    }
    return bad ? -1 : 0;
}

/* Run the seeds over c->jobs processes, dealt round and round, and
 * keep what they find. 0; -1 if a worker failed or the tables did not
 * load. */
static int run_all(const config *c, sink *keep)
{
    int fds[JOBS_MAX], pids[JOBS_MAX], n = 0, i, bad = 0;
    long long span = (long long)c->seed_hi - c->seed_lo + 1;
    int jobs = c->jobs;

    if (jobs > span)
        jobs = (int)span;
    if (jobs <= 1)
        return run_seeds(c, c->seed_lo, 1, keep);
    fflush(NULL);
    for (i = 0; i < jobs; i++) {
        int p[2];
        pid_t pid;

        if (pipe(p) != 0) {
            bad = 1;
            break;
        }
        pid = fork();
        if (pid < 0) {
            close(p[0]);
            close(p[1]);
            bad = 1;
            break;
        }
        if (pid == 0) {
            sink mine;
            int j, rc;

            for (j = 0; j < n; j++)
                close(fds[j]);
            close(p[0]);
            memset(&mine, 0, sizeof mine);
            mine.pipe = fdopen(p[1], "wb");
            if (mine.pipe == NULL)
                _exit(1);
            rc = run_seeds(c, c->seed_lo + i, jobs, &mine);
            if (fflush(mine.pipe) != 0 || mine.failed)
                rc = -1;
            _exit(rc == 0 ? 0 : 1);
        }
        close(p[1]);
        fds[n] = p[0];
        pids[n] = (int)pid;
        n++;
    }
    if (collect(fds, n, keep) != 0)
        bad = 1;
    if (reap(pids, n) != 0)
        bad = 1;
    return bad ? -1 : 0;
}

/* --------------------------------------------------------------------------- */
/* Order.                                                                       */
/* --------------------------------------------------------------------------- */

static int cmp_ll(long long a, long long b)
{
    return (a > b) - (a < b);
}

static int cmp_row(const void *pa, const void *pb)
{
    const row *a = pa, *b = pb;
    int d = cmp_ll(a->v[C_SEED], b->v[C_SEED]);

    return d != 0 ? d : cmp_ll(a->v[C_CYCLE], b->v[C_CYCLE]);
}

static int cmp_report(const void *pa, const void *pb)
{
    const report *a = pa, *b = pb;
    int d = cmp_ll(a->seed, b->seed);

    if (d == 0)
        d = cmp_ll(a->cycle, b->cycle);
    if (d == 0)
        d = cmp_ll(a->tick, b->tick);
    if (d == 0)
        d = cmp_ll(a->det, b->det);
    return d != 0 ? d : cmp_ll(a->id, b->id);
}

static int cmp_value(const void *pa, const void *pb)
{
    return cmp_ll(*(const long long *)pa, *(const long long *)pb);
}

/* --------------------------------------------------------------------------- */
/* The summary.                                                                 */
/* --------------------------------------------------------------------------- */

/* One line of a summary: a name and a number. A number that is a
 * mean, a share or a rate is kept in thousandths (milli). A metric
 * that cannot be worked out, an empty median or a column a file does
 * not have, is absent and prints as "-". */
typedef struct {
    char name[NAME_CAP];
    long long value;
    int milli;
    int absent;
} metric;

enum { METRICS_MAX = 96 };

typedef struct {
    metric m[METRICS_MAX];
    int n;
} summary;

static void put(summary *s, const char *name, long long value, int milli,
                int absent)
{
    metric *m;

    if (s->n >= METRICS_MAX)
        return;
    m = &s->m[s->n++];
    name3(m->name, name, "", "");
    m->value = value;
    m->milli = milli;
    m->absent = absent;
}

/* a / b in thousandths, rounded to nearest; b is over 0. */
static long long milli(long long a, long long b)
{
    return (a * 1000 + b / 2) / b;
}

static long long col_sum(const row *rows, size_t n, int col)
{
    long long sum = 0;
    size_t i;

    for (i = 0; i < n; i++)
        sum += rows[i].v[col];
    return sum;
}

/* The pth percentile of vals, by the rule test/faction_cycle.c uses
 * for its median: sorted[n * p / 100]. vals is sorted in place. */
static long long percentile(long long *vals, size_t n, int p)
{
    qsort(vals, n, sizeof *vals, cmp_value);
    return vals[n * (size_t)p / 100];
}

/* The three percentiles of the rows' values that pick() keeps. */
static void put_percentiles(summary *s, const char *stem, const row *rows,
                            size_t n, long long *scratch,
                            long long (*pick)(const row *), int is_milli,
                            int absent)
{
    static const int ps[3] = { 10, 50, 90 };
    static const char *const tail[3] = { "p10", "median", "p90" };
    char name[NAME_CAP];
    size_t i, k = 0;
    int j;

    for (i = 0; i < n && !absent; i++) {
        long long v = pick(&rows[i]);

        if (v >= 0)
            scratch[k++] = v;
    }
    for (j = 0; j < 3; j++) {
        name3(name, stem, "_", tail[j]);
        put(s, name, k > 0 ? percentile(scratch, k, ps[j]) : 0, is_milli,
            absent || k == 0);
    }
}

static long long pick_first_zero(const row *r)
{
    return r->v[C_FIRST_ZERO];
}

static long long pick_gone(const row *r)
{
    return r->v[C_GONE];
}

static long long pick_longest(const row *r)
{
    return r->v[C_STUCK_LONGEST];
}

/* The larger faction's share of the cycle's living-member-ticks, in
 * thousandths; -1 for a cycle nobody lived in. */
static long long pick_dominance(const row *r)
{
    long long a = r->v[C_F0_TICKS], b = r->v[C_F1_TICKS];

    if (a + b <= 0)
        return -1;
    return milli(a > b ? a : b, a + b);
}

/* 1 if no count of the rows, and no column's sum, is over COUNT_MAX. */
static int sums_fit(const row *rows, size_t n)
{
    long long sum;
    size_t i;
    int j;

    for (j = 0; j < NCOL; j++) {
        sum = 0;
        for (i = 0; i < n; i++) {
            if (rows[i].v[j] > COUNT_MAX - sum)
                return 0;
            if (rows[i].v[j] > 0)
                sum += rows[i].v[j];
        }
    }
    return 1;
}

/* Work the summary out of the rows. have[col] says which columns the
 * rows really carry (all of them, for rows made in this run). 0; -1
 * if there is no memory for it; -2 if the rows' numbers are too large
 * to add up (sums_fit). */
static int summarize(const row *rows, size_t n, const unsigned char *have,
                     summary *s)
{
    long long *scratch;
    long long ticks, count[OUT_N], with, before, sum, events = 0;
    char name[NAME_CAP];
    size_t i;
    int j, none = n == 0;

    if (!sums_fit(rows, n))
        return -2;
    scratch = malloc((n > 0 ? n : 1) * sizeof *scratch);
    if (scratch == NULL)
        return -1;
    s->n = 0;
    put(s, "cycles", (long long)n, 0, 0);
    ticks = col_sum(rows, n, C_END_TICK);
    put(s, "ticks", ticks, 0, !have[C_END_TICK]);

    memset(count, 0, sizeof count);
    for (i = 0; i < n; i++) {
        if (rows[i].v[C_OUTCOME] >= 0 && rows[i].v[C_OUTCOME] < OUT_N)
            count[rows[i].v[C_OUTCOME]]++;
    }
    for (j = 0; j < OUT_N; j++) {
        name3(name, "outcome_", OUTCOME[j], "");
        put(s, name, count[j], 0, !have[C_OUTCOME]);
    }
    for (j = 0; j < OUT_N; j++) {
        name3(name, "share_", OUTCOME[j], "");
        put(s, name, none ? 0 : milli(count[j], (long long)n), 1,
            !have[C_OUTCOME] || none);
    }

    with = before = 0;
    for (i = 0; i < n; i++) {
        if (rows[i].v[C_FIRST_ZERO] >= 0) {
            with++;
            if (rows[i].v[C_FIRST_ZERO] < 100)
                before++;
        }
    }
    put(s, "first_zero_cycles", with, 0, !have[C_FIRST_ZERO]);
    put(s, "first_zero_share", none ? 0 : milli(with, (long long)n), 1,
        !have[C_FIRST_ZERO] || none);
    put_percentiles(s, "first_zero", rows, n, scratch, pick_first_zero, 0,
                    !have[C_FIRST_ZERO]);
    put(s, "first_zero_before_100", before, 0, !have[C_FIRST_ZERO]);
    put(s, "first_zero_before_100_share",
        none ? 0 : milli(before, (long long)n), 1,
        !have[C_FIRST_ZERO] || none);
    with = 0;
    for (i = 0; i < n; i++)
        with += rows[i].v[C_GONE] >= 0;
    put(s, "gone_cycles", with, 0, !have[C_GONE]);
    put_percentiles(s, "gone", rows, n, scratch, pick_gone, 0,
                    !have[C_GONE]);

    sum = col_sum(rows, n, C_LEAD_CHANGES);
    with = 0;
    for (i = 0; i < n; i++)
        with += rows[i].v[C_LEAD_CHANGES] > 0;
    put(s, "lead_changes", sum, 0, !have[C_LEAD_CHANGES]);
    put(s, "lead_changes_mean", none ? 0 : milli(sum, (long long)n), 1,
        !have[C_LEAD_CHANGES] || none);
    put(s, "lead_change_cycles", with, 0, !have[C_LEAD_CHANGES]);
    put(s, "lead_change_share", none ? 0 : milli(with, (long long)n), 1,
        !have[C_LEAD_CHANGES] || none);
    put_percentiles(s, "dominance", rows, n, scratch, pick_dominance, 1,
                    !have[C_F0_TICKS] || !have[C_F1_TICKS]);

    sum = col_sum(rows, n, C_PEAK_POP);
    put(s, "peak_pop_mean", none ? 0 : milli(sum, (long long)n), 1,
        !have[C_PEAK_POP] || none);
    sum = col_sum(rows, n, C_FINAL_F0) + col_sum(rows, n, C_FINAL_F1);
    put(s, "final_pop_mean", none ? 0 : milli(sum, (long long)n), 1,
        !have[C_FINAL_F0] || !have[C_FINAL_F1] || none);
    put(s, "creatures", col_sum(rows, n, C_CREATURES), 0,
        !have[C_CREATURES]);
    put(s, "creature_ticks", col_sum(rows, n, C_CREATURE_TICKS), 0,
        !have[C_CREATURE_TICKS]);

    for (j = 0; j < HAMLET_NVERB; j++)
        events += col_sum(rows, n, C_VERB + j);
    put(s, "events", events, 0, 0);
    put(s, "events_lost", col_sum(rows, n, C_LOST), 0, !have[C_LOST]);
    for (j = 0; j < HAMLET_NVERB; j++) {
        sum = col_sum(rows, n, C_VERB + j);
        put(s, COLNAME[C_VERB + j], sum, 0, !have[C_VERB + j]);
        name3(name, "per_1000_ticks_", hamlet_log_verb_name(j), "");
        put(s, name, ticks > 0 ? milli(sum * 1000, ticks) : 0, 1,
            !have[C_VERB + j] || !have[C_END_TICK] || ticks <= 0);
    }

    sum = col_sum(rows, n, C_STUCK);
    with = 0;
    for (i = 0; i < n; i++)
        with += rows[i].v[C_STUCK] > 0;
    put(s, "stuck", sum, 0, !have[C_STUCK]);
    put(s, "stuck_mean", none ? 0 : milli(sum, (long long)n), 1,
        !have[C_STUCK] || none);
    put(s, "stuck_cycles", with, 0, !have[C_STUCK]);
    put_percentiles(s, "stuck_longest", rows, n, scratch, pick_longest, 0,
                    !have[C_STUCK_LONGEST]);
    sum = 0;
    for (i = 0; i < n; i++) {
        if (rows[i].v[C_STUCK_LONGEST] > sum)
            sum = rows[i].v[C_STUCK_LONGEST];
    }
    put(s, "stuck_longest_max", sum, 0, !have[C_STUCK_LONGEST] || none);
    sum = col_sum(rows, n, C_STUCK_TICKS);
    put(s, "stuck_ticks", sum, 0, !have[C_STUCK_TICKS]);
    with = col_sum(rows, n, C_CREATURE_TICKS);
    put(s, "stuck_ticks_share", with > 0 ? milli(sum, with) : 0, 1,
        !have[C_STUCK_TICKS] || !have[C_CREATURE_TICKS] || with <= 0);
    for (j = 0; j < HAMLET_NCHOSE; j++)
        put(s, COLNAME[C_STUCK_ACT + j], col_sum(rows, n, C_STUCK_ACT + j),
            0, !have[C_STUCK_ACT + j]);
    for (j = 0; j < HAMLET_NBLOCK; j++)
        put(s, COLNAME[C_STUCK_BY + j], col_sum(rows, n, C_STUCK_BY + j),
            0, !have[C_STUCK_BY + j]);

    sum = col_sum(rows, n, C_OSC);
    with = 0;
    for (i = 0; i < n; i++)
        with += rows[i].v[C_OSC] > 0;
    put(s, "osc", sum, 0, !have[C_OSC]);
    put(s, "osc_mean", none ? 0 : milli(sum, (long long)n), 1,
        !have[C_OSC] || none);
    put(s, "osc_cycles", with, 0, !have[C_OSC]);
    free(scratch);
    return 0;
}

/* A metric's number as it is printed: whole, or with three decimals
 * for one kept in thousandths; "-" if it is absent. */
static void put_value(FILE *out, long long value, int is_milli, int absent)
{
    long long whole;

    if (absent) {
        fputs("-", out);
        return;
    }
    if (!is_milli) {
        fprintf(out, "%lld", value);
        return;
    }
    if (value < 0) {
        putc('-', out);
        value = -value;
    }
    whole = value / 1000;
    fprintf(out, "%lld.%03lld", whole, value % 1000);
}

/* --------------------------------------------------------------------------- */
/* Writing.                                                                     */
/* --------------------------------------------------------------------------- */

/* The lines that say what a run was. On stdout they open the summary;
 * in a rows file each has "# " before it. */
static void put_settings(FILE *out, const char *lead, const config *c)
{
    hamlet_tuning def;
    int i;

    hamlet_tuning_default(&def);
    fprintf(out, "%smode\t%s\n", lead,
            c->mode == MODE_DISPLAY ? "display" : "world");
    fprintf(out, "%sseeds\t%d..%d\n", lead, c->seed_lo, c->seed_hi);
    if (c->mode == MODE_DISPLAY)
        fprintf(out, "%scycles_per_seed\t%d\n", lead, c->cycles);
    else
        fprintf(out, "%sticks_per_seed\t%lld\n", lead, c->ticks);
    fprintf(out, "%sstuck_k\t%d\n", lead, c->stuck_k);
    fprintf(out, "%sosc_m\t%d\n", lead, c->osc_m);
    for (i = 0; i < HAMLET_NTUNE; i++) {
        if (hamlet_tuning_get(&c->tune, i) != hamlet_tuning_get(&def, i))
            fprintf(out, "%sset\t%s=%d\n", lead, hamlet_tuning_name(i),
                    hamlet_tuning_get(&c->tune, i));
    }
}

static void put_row(FILE *out, const row *r)
{
    int j;

    for (j = 0; j < NCOL; j++) {
        if (j > 0)
            putc('\t', out);
        if (j == C_OUTCOME)
            fputs(r->v[j] >= 0 && r->v[j] < OUT_N ?
                  OUTCOME[r->v[j]] : "?", out);
        else if ((j == C_FIRST_ZERO || j == C_GONE) && r->v[j] < 0)
            putc('-', out);
        else
            fprintf(out, "%lld", r->v[j]);
    }
    putc('\n', out);
}

/* 0, or -1 if the file could not be written whole. */
static int write_rows(const char *path, const config *c, const row *rows,
                      size_t n)
{
    FILE *out = fopen(path, "w");
    size_t i;
    int j, bad;

    if (out == NULL)
        return -1;
    fprintf(out, "# hamlet-batch rows, one line for each cycle\n");
    put_settings(out, "# ", c);
    for (j = 0; j < NCOL; j++)
        fprintf(out, "%s%s", j > 0 ? "\t" : "", COLNAME[j]);
    putc('\n', out);
    for (i = 0; i < n; i++)
        put_row(out, &rows[i]);
    bad = ferror(out);
    if (fclose(out) != 0)
        bad = 1;
    return bad ? -1 : 0;
}

static int write_reports(const char *path, const report *reps, size_t n)
{
    FILE *out = fopen(path, "w");
    size_t i;
    int bad;

    if (out == NULL)
        return -1;
    fprintf(out, "seed\tcycle\ttick\tdetector\tid\tkind\tx\ty\tlast_act\t"
            "blocked\n");
    for (i = 0; i < n; i++) {
        const report *p = &reps[i];
        const hamlet_kind *k = hamlet_defs_kind(p->kind);

        fprintf(out, "%d\t%d\t%lld\t%s\t%d\t", p->seed, p->cycle, p->tick,
                p->det >= 0 && p->det < DET_N ? DETECTOR[p->det] : "?",
                p->id);
        put_escaped(out, k != NULL ? k->name : "?");
        fprintf(out, "\t%d\t%d\t%s\t%s\n", p->x, p->y,
                hamlet_choice_name(p->chose), hamlet_block_name(p->block));
    }
    bad = ferror(out);
    if (fclose(out) != 0)
        bad = 1;
    return bad ? -1 : 0;
}

static void print_summary(FILE *out, const summary *s)
{
    int i;

    for (i = 0; i < s->n; i++) {
        fprintf(out, "%s\t", s->m[i].name);
        put_value(out, s->m[i].value, s->m[i].milli, s->m[i].absent);
        putc('\n', out);
    }
}

/* --------------------------------------------------------------------------- */
/* --compare.                                                                   */
/* --------------------------------------------------------------------------- */

/* Read a rows file: "#" lines are skipped, the next line names the
 * columns, and every line after it is a row. Columns are found by
 * name, so a file from an older or newer build still reads; have[]
 * says which of today's columns it carries. It must carry the four
 * every build has written: seed, cycle, end_tick and outcome, and its
 * rows must be in seed and cycle order. A line that is not a row of
 * that header is refused by its number. 0, or -1 after a complaint. */
static int read_rows(const char *path, row **rows, size_t *n,
                     unsigned char *have)
{
    enum { LINE = 8192, FIELDS = 256 };
    static char line[LINE];
    int map[FIELDS], nmap = -1, i, j;
    size_t cap = 0, lineno = 0;
    FILE *in = fopen(path, "r");

    *rows = NULL;
    *n = 0;
    memset(have, 0, NCOL);
    if (in == NULL) {
        (void)refuse("cannot read", path);
        return -1;
    }
    while (fgets(line, sizeof line, in) != NULL) {
        char *field = line, *end;
        size_t len = strlen(line);
        row r;

        lineno++;
        if (len == 0 || line[len - 1] != '\n')
            goto bad;
        line[len - 1] = '\0';
        if (line[0] == '#')
            continue;
        memset(&r, 0, sizeof r);
        for (i = 0; ; i++) {
            long long v;

            end = strchr(field, '\t');
            if (end != NULL)
                *end = '\0';
            if (nmap < 0) {
                if (i >= FIELDS)
                    goto bad;
                map[i] = -1;
                for (j = 0; j < NCOL; j++) {
                    if (strcmp(field, COLNAME[j]) == 0) {
                        if (have[j])
                            goto bad;
                        map[i] = j;
                        have[j] = 1;
                    }
                }
            } else {
                if (i >= nmap)
                    goto bad;
                j = map[i];
                if (j == C_OUTCOME) {
                    for (v = 0; v < OUT_N; v++) {
                        if (strcmp(field, OUTCOME[v]) == 0)
                            break;
                    }
                    if (v == OUT_N)
                        goto bad;
                    r.v[j] = v;
                } else if (j >= 0 && (j == C_FIRST_ZERO || j == C_GONE) &&
                           strcmp(field, "-") == 0) {
                    r.v[j] = -1;
                } else if (j >= 0) {
                    if (!parse_num(field, strlen(field), 0, COUNT_MAX, &v))
                        goto bad;
                    r.v[j] = v;
                }
            }
            if (end == NULL)
                break;
            field = end + 1;
        }
        if (nmap < 0) {
            if (!have[C_SEED] || !have[C_CYCLE] || !have[C_END_TICK] ||
                !have[C_OUTCOME])
                goto bad;
            nmap = i + 1;
            continue;
        }
        if (i + 1 != nmap)
            goto bad;
        /* Rows are in seed and cycle order, as they are written: a
         * cycle twice over would be counted twice. */
        if (*n > 0 && cmp_row(&(*rows)[*n - 1], &r) >= 0)
            goto bad;
        if (*n == cap) {
            size_t grown = cap > 0 ? cap * 2 : 1024;
            row *p = realloc(*rows, grown * sizeof *p);

            if (p == NULL) {
                fclose(in);
                (void)refuse("out of memory", NULL);
                return -1;
            }
            *rows = p;
            cap = grown;
        }
        (*rows)[(*n)++] = r;
    }
    if (ferror(in) || nmap < 0) {
        lineno++;               /* the line of names that is not there */
        goto bad;
    }
    fclose(in);
    return 0;
bad:
    fclose(in);
    fprintf(stderr, "%s: not a rows file at line %zu: ", prog, lineno);
    put_escaped(stderr, path);
    putc('\n', stderr);
    return -1;
}

/* 1 if the two paths name one file: the same words, or two names of
 * a file that is there. */
static int same_file(const char *a, const char *b)
{
    struct stat sa, sb;

    if (strcmp(a, b) == 0)
        return 1;
    return stat(a, &sa) == 0 && stat(b, &sb) == 0 &&
           sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
}

/* Each metric of the summary for two files of rows, and B less A. */
static int compare(const char *path_a, const char *path_b)
{
    static summary sa, sb;
    unsigned char have_a[NCOL], have_b[NCOL];
    row *a = NULL, *b = NULL;
    size_t na, nb;
    int i, rc = 1;

    if (read_rows(path_a, &a, &na, have_a) != 0 ||
        read_rows(path_b, &b, &nb, have_b) != 0)
        goto done;
    i = summarize(a, na, have_a, &sa);
    if (i == 0)
        i = summarize(b, nb, have_b, &sb);
    if (i != 0 || names_cut) {
        (void)refuse(i == -2 ? "the rows' numbers are too large to add up" :
                     i == -1 ? "out of memory" : "a name is too long", NULL);
        goto done;
    }
    printf("metric\ta\tb\tb_less_a\n");
    for (i = 0; i < sa.n && i < sb.n; i++) {
        int absent = sa.m[i].absent || sb.m[i].absent;

        printf("%s\t", sa.m[i].name);
        put_value(stdout, sa.m[i].value, sa.m[i].milli, sa.m[i].absent);
        putchar('\t');
        put_value(stdout, sb.m[i].value, sb.m[i].milli, sb.m[i].absent);
        putchar('\t');
        put_value(stdout, sb.m[i].value - sa.m[i].value, sa.m[i].milli,
                  absent);
        putchar('\n');
    }
    rc = 0;
    if (fflush(stdout) != 0 || ferror(stdout))
        rc = refuse("cannot write the comparison", NULL);
done:
    free(a);
    free(b);
    return rc;
}

/* --------------------------------------------------------------------------- */
/* The command line.                                                            */
/* --------------------------------------------------------------------------- */

static void usage(FILE *out)
{
    fprintf(out,
            "usage: hamlet-batch [--mode display] [--seeds A..B] "
            "[--cycles K] [-j N]\n"
            "                    [--rows PATH] [--reports PATH] "
            "[--set NAME=VALUE]...\n"
            "                    [--stuck K] [--osc M]\n"
            "       hamlet-batch --mode world [--seeds A..B] [--ticks N] "
            "[the same]\n"
            "       hamlet-batch --mode plate [--seeds A..B] [--days N] "
            "[-j N] [--rows PATH]\n"
            "                    [--ledger] [--stuck K] [--osc M] "
            "[--edition NAME]\n"
            "       hamlet-batch --compare A.tsv B.tsv\n"
            "       hamlet-batch -h | --help\n");
}

static void help(FILE *out)
{
    hamlet_tuning def;
    int i, lo, hi;

    usage(out);
    fprintf(out,
            "Plays seeds A to B (or the one seed A) with no window and "
            "prints a\n"
            "summary. Display mode\n"
            "(the default) plays K cycles of each seed as the monitor "
            "does; world\n"
            "mode plays one bare world for N ticks. Defaults: seeds "
            "1..1000, 8\n"
            "cycles, 5000 ticks, one process.\n"
            "  --rows PATH      one line of counts for each cycle, "
            "tab-separated\n"
            "  --reports PATH   one line for each creature a detector "
            "caught\n"
            "  --stuck K        ticks without moving or acting that make "
            "a creature\n"
            "                   stuck (100; 1 or more)\n"
            "  --osc M          positions that must step between two "
            "tiles to make an\n"
            "                   oscillation (8; 4 to 64)\n"
            "  -j N             up to N processes; what is printed does "
            "not depend\n"
            "                   on N\n"
            "  --compare A.tsv B.tsv\n"
            "                   the summaries of two rows files, and the "
            "second less\n"
            "                   the first\n"
            "  --set NAME=VALUE one of the world's numbers, for this "
            "run:\n");
    hamlet_tuning_default(&def);
    for (i = 0; i < HAMLET_NTUNE; i++) {
        (void)hamlet_tuning_range(i, &lo, &hi);
        fprintf(out, "                     %-12s %d to %d (%d)\n",
                hamlet_tuning_name(i), lo, hi, hamlet_tuning_get(&def, i));
    }
    fprintf(out,
            "Plate mode plays the plate of each seed for N days of the "
            "calendar\n"
            "(seeds 1..100, 2 days): a row a seed, with its state hash, "
            "the pieces\n"
            "stockpiled, and three counts that must be 0.\n"
            "  --ledger         count the plate's matter over again after "
            "every tick\n"
            "  --edition NAME   the edition whose plate it is (the "
            "first)\n"
            "The summary is on stdout; the time taken is on stderr. "
            "The exit is 1\n"
            "for a refusal, a file that cannot be written, a world that "
            "stopped, or\n"
            "in plate mode a count that must be 0 and is not.\n");
}

/* "A..B" or "A": the seeds, 0 to INT_MAX, A no greater than B. */
static int parse_seeds(const char *s, config *c)
{
    const char *dots = strstr(s, "..");
    long long a, b;

    if (dots == NULL) {
        if (!parse_num(s, strlen(s), 0, INT_MAX, &a))
            return 0;
        b = a;
    } else if (!parse_num(s, (size_t)(dots - s), 0, INT_MAX, &a) ||
               !parse_num(dots + 2, strlen(dots + 2), 0, INT_MAX, &b) ||
               a > b) {
        return 0;
    }
    c->seed_lo = (int)a;
    c->seed_hi = (int)b;
    return 1;
}

/* "NAME=VALUE": one tunable, by its name, within its range. 0, or 1
 * after a complaint that names what was wrong. */
static int parse_set(const char *s, hamlet_tuning *t)
{
    char name[NAME_CAP];
    const char *eq = strchr(s, '=');
    long long v;
    int i, lo, hi;

    if (eq == NULL || eq == s || (size_t)(eq - s) >= sizeof name)
        return refuse("bad --set, want NAME=VALUE", s);
    memcpy(name, s, (size_t)(eq - s));
    name[eq - s] = '\0';
    i = hamlet_tuning_find(name);
    if (i < 0)
        return refuse("unknown name in --set", s);
    (void)hamlet_tuning_range(i, &lo, &hi);
    if (!parse_num(eq + 1, strlen(eq + 1), lo, hi, &v) ||
        hamlet_tuning_set(t, i, v) != 0) {
        fprintf(stderr, "%s: %s must be a whole number from %d to %d: ",
                prog, name, lo, hi);
        put_escaped(stderr, s);
        putc('\n', stderr);
        return 1;
    }
    return 0;
}

/* How many rows a run will make: a row for each cycle of each seed
 * in display mode, and one for each seed in world mode, whatever
 * --cycles says. */
static long long rows_asked(const config *c)
{
    return ((long long)c->seed_hi - c->seed_lo + 1) *
           (c->mode == MODE_DISPLAY ? c->cycles : 1);
}

/* 1 if a run of that many rows is more than one run may be. */
static int over_limit(long long rows)
{
    return rows > ROWS_MAX;
}

/* 1 if a world stopped in one of the cycles: the run then exits 1,
 * with everything printed as usual. */
static int rows_have_error(const row *rows, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (rows[i].v[C_OUTCOME] == OUT_ERROR)
            return 1;
    }
    return 0;
}

static double seconds_now(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Run what c asks and print it. The exit code. */
static int run(const config *c)
{
    static summary s;
    unsigned char have[NCOL];
    sink keep;
    double t0 = seconds_now(), took;
    long long ticks;
    size_t i;
    int rc = 0, made;

    /* The tables are loaded here, before any worker is made: a report
     * names a creature's kind, and it is this process that writes it. */
    if (hamlet_defs_load(NULL) != 0)
        return refuse("failed to load defs", NULL);
    memset(&keep, 0, sizeof keep);
    memset(have, 1, sizeof have);
    if (run_all(c, &keep) != 0) {
        free(keep.rows);
        free(keep.reps);
        return refuse("the run failed: a worker stopped or memory ran "
                      "out", NULL);
    }
    /* (An empty list is NULL, which qsort may not be handed.) */
    if (keep.nrows > 0)
        qsort(keep.rows, keep.nrows, sizeof *keep.rows, cmp_row);
    if (keep.nreps > 0)
        qsort(keep.reps, keep.nreps, sizeof *keep.reps, cmp_report);
    made = summarize(keep.rows, keep.nrows, have, &s);
    if (made != 0 || names_cut)
        rc = refuse(made == -2 ? "the rows' numbers are too large to add up" :
                    made == -1 ? "out of memory" : "a name is too long",
                    NULL);
    if (rc == 0 && c->rows_path != NULL &&
        write_rows(c->rows_path, c, keep.rows, keep.nrows) != 0)
        rc = refuse("cannot write", c->rows_path);
    /* Asked again now that the rows are there: a second name of that
     * file would be written over it. */
    if (rc == 0 && c->rows_path != NULL && c->reports_path != NULL &&
        same_file(c->rows_path, c->reports_path))
        rc = refuse("--rows and --reports name the same file",
                    c->reports_path);
    if (rc == 0 && c->reports_path != NULL &&
        write_reports(c->reports_path, keep.reps, keep.nreps) != 0)
        rc = refuse("cannot write", c->reports_path);
    if (rc == 0) {
        put_settings(stdout, "", c);
        print_summary(stdout, &s);
        if (fflush(stdout) != 0 || ferror(stdout))
            rc = refuse("cannot write the summary", NULL);
    }
    ticks = 0;
    for (i = 0; i < keep.nrows; i++)
        ticks += keep.rows[i].v[C_END_TICK];
    if (rows_have_error(keep.rows, keep.nrows) && rc == 0)
        rc = refuse("a world stopped; its cycle's outcome is error", NULL);
    took = seconds_now() - t0;
    fprintf(stderr, "%s: %lld ticks in %.2f s, %.0f ticks a second\n", prog,
            ticks, took, took > 0.0 ? (double)ticks / took : 0.0);
    free(keep.rows);
    free(keep.reps);
    return rc;
}

int main(int argc, char **argv)
{
    static config c;
    const char *cmp_a = NULL, *cmp_b = NULL;
    long long v, rows;
    int i, have_cycles = 0, have_ticks = 0, have_run = 0;

    /* The plate's runs are a runner of their own: its flags are not
     * these. */
    for (i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--mode") == 0 &&
            strcmp(argv[i + 1], "plate") == 0)
            return batch_plate(argc, argv, usage);
    }
    columns_init();
    c.mode = MODE_DISPLAY;
    c.seed_lo = 1;
    c.seed_hi = 1000;
    c.cycles = 8;
    c.ticks = 5000;
    c.jobs = 1;
    c.stuck_k = 100;
    c.osc_m = 8;
    hamlet_tuning_default(&c.tune);

    for (i = 1; i < argc; i++) {
        const char *flag = argv[i], *val;

        if (strcmp(flag, "-h") == 0 || strcmp(flag, "--help") == 0) {
            help(stdout);
            if (fflush(stdout) != 0 || ferror(stdout))
                return refuse("cannot write the help", NULL);
            return 0;
        }
        if (strcmp(flag, "--compare") == 0) {
            if (i + 2 >= argc)
                return refuse("--compare takes two rows files", NULL);
            cmp_a = argv[++i];
            cmp_b = argv[++i];
            continue;
        }
        if (strcmp(flag, "--mode") != 0 && strcmp(flag, "--seeds") != 0 &&
            strcmp(flag, "--cycles") != 0 && strcmp(flag, "--ticks") != 0 &&
            strcmp(flag, "-j") != 0 && strcmp(flag, "--rows") != 0 &&
            strcmp(flag, "--reports") != 0 && strcmp(flag, "--set") != 0 &&
            strcmp(flag, "--stuck") != 0 && strcmp(flag, "--osc") != 0) {
            if (flag[0] == '-' && flag[1] != '\0')
                (void)refuse("unknown flag", flag);
            else
                (void)refuse("unexpected operand", flag);
            usage(stderr);
            return 1;
        }
        if (i + 1 >= argc)
            return refuse("missing value for", flag);
        val = argv[++i];
        have_run = 1;
        if (strcmp(flag, "--mode") == 0) {
            if (strcmp(val, "display") != 0 && strcmp(val, "world") != 0)
                return refuse("bad mode, want display, world or plate", val);
            c.mode = strcmp(val, "world") == 0 ? MODE_WORLD : MODE_DISPLAY;
        } else if (strcmp(flag, "--seeds") == 0) {
            if (!parse_seeds(val, &c))
                return refuse("bad seeds, want A..B", val);
        } else if (strcmp(flag, "--cycles") == 0) {
            if (!parse_num(val, strlen(val), 1, ROWS_MAX, &v))
                return refuse("bad cycles", val);
            c.cycles = (int)v;
            have_cycles = 1;
        } else if (strcmp(flag, "--ticks") == 0) {
            if (!parse_num(val, strlen(val), 1, HAMLET_TICKS_MAX, &v))
                return refuse("bad ticks", val);
            c.ticks = v;
            have_ticks = 1;
        } else if (strcmp(flag, "-j") == 0) {
            if (!parse_num(val, strlen(val), 1, JOBS_MAX, &v))
                return refuse("bad -j, want 1 to 64", val);
            c.jobs = (int)v;
        } else if (strcmp(flag, "--rows") == 0) {
            c.rows_path = val;
        } else if (strcmp(flag, "--reports") == 0) {
            c.reports_path = val;
            c.want_reports = 1;
        } else if (strcmp(flag, "--stuck") == 0) {
            if (!parse_num(val, strlen(val), 1, HAMLET_TICKS_MAX, &v))
                return refuse("bad --stuck", val);
            c.stuck_k = (int)v;
        } else if (strcmp(flag, "--osc") == 0) {
            if (!parse_num(val, strlen(val), OSC_MIN, OSC_MAX, &v))
                return refuse("bad --osc, want 4 to 64", val);
            c.osc_m = (int)v;
        } else if (parse_set(val, &c.tune) != 0) {
            return 1;
        }
    }
    if (cmp_a != NULL) {
        if (have_run)
            return refuse("--compare goes with no other flag", NULL);
        return compare(cmp_a, cmp_b);
    }
    if (have_cycles && c.mode == MODE_WORLD)
        return refuse("--cycles is for --mode display; world mode takes "
                      "--ticks", NULL);
    if (have_ticks && c.mode == MODE_DISPLAY)
        return refuse("--ticks is for --mode world; display mode takes "
                      "--cycles", NULL);
    if (c.mode == MODE_WORLD && c.tune.cycle_ticks != HAMLET_CYCLE_TICKS)
        return refuse("cycle_ticks is for --mode display; a bare world has "
                      "no cycle", NULL);
    if (c.rows_path != NULL && c.reports_path != NULL &&
        same_file(c.rows_path, c.reports_path))
        return refuse("--rows and --reports name the same file",
                      c.reports_path);
    if (names_cut)
        return refuse("a name is too long", NULL);
    rows = rows_asked(&c);
    if (over_limit(rows)) {
        fprintf(stderr, "%s: %lld cycles is over the limit of %d\n", prog,
                rows, ROWS_MAX);
        return 1;
    }
    return run(&c);
}
