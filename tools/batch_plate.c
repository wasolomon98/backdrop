/*
 * tools/batch_plate.c -- hamlet-batch --mode plate: many seeds of the
 * plate, with no window, and their numbers (request E1-01, design
 * H.6).
 *
 * Provides: batch_plate. For each seed a plate is made and run for a
 * number of days; a row holds its final state hash, the pieces
 * stockpiled by form, the nodes spent and come up, the share of
 * creature-time spent waiting, and the jobs dropped because a step
 * failed. Three counts must be 0: breaks of the ledger (counted when
 * --ledger asks); choices to wait while a plainer search found a job
 * the creature could take; and creatures a detector caught standing
 * with a job and getting nowhere, stepping between two tiles with
 * nothing done, or no longer looking for work while a job was open.
 * The summary sets the rows side by side.
 *
 * Assumptions: ISO C99, the plate, and POSIX for the workers of -j
 * (fork, pipe, waitpid) and the clock of the timing line. Not one of
 * the files vigil links. Everything on stdout and in the rows file is
 * worked out in whole numbers from the plates alone, so two runs give
 * the same bytes whatever -j is; the one line with a clock in it goes
 * to stderr.
 */

/* Local Headers */
#include "batch_plate.h"
#include "hamlet_plate.h"
#include "plate_check.h"

/* Standard Headers */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static const char *prog = "hamlet-batch";

enum {
    JOBS_MAX = 64,
    SEEDS_MAX = 1000000,        /* seeds in one run */
    DAYS_MAX = 100000
};

typedef struct {
    int seed_lo, seed_hi;
    long long days;
    int jobs;
    int ledger;
    int stuck_k, osc_m;
    const char *rows_path;
    const char *edition;
} config;

/* One seed's numbers. A worker writes it down its pipe whole. */
typedef struct {
    int seed;
    int err;                    /* HAMLET_PERR_, or 0 */
    long long end_tick;
    char hash[65];
    long long in[HAMLET_TAB_MAX];       /* things in the stockpile, by
                                         * form */
    long long out[HAMLET_TAB_MAX];      /* things anywhere else */
    long long spent, sprouted, events, drops;
    long long creature_ticks, idle_ticks, searches;
    long long chunks, bytes;    /* what athanor held at the end */
    long long ledger_breaks, missed, stuck;
} row;

static int refuse(const char *why, const char *what)
{
    if (what != NULL)
        fprintf(stderr, "%s: %s: %s\n", prog, why, what);
    else
        fprintf(stderr, "%s: %s\n", prog, why);
    return 1;
}

/* A whole number from lo to hi, and nothing after it. */
static int parse_num(const char *s, long long lo, long long hi,
                     long long *out)
{
    char *end;
    long long v;

    if (s[0] < '0' || s[0] > '9')
        return 0;
    errno = 0;
    v = strtoll(s, &end, 10);
    if (errno != 0 || *end != '\0' || v < lo || v > hi)
        return 0;
    *out = v;
    return 1;
}

static int parse_seeds(const char *s, config *c)
{
    const char *dots = strstr(s, "..");
    char head[32];
    long long a, b;

    if (dots == NULL) {
        if (!parse_num(s, 0, 2147483647LL, &a))
            return 0;
        b = a;
    } else {
        if (dots == s || (size_t)(dots - s) >= sizeof head)
            return 0;
        memcpy(head, s, (size_t)(dots - s));
        head[dots - s] = '\0';
        if (!parse_num(head, 0, 2147483647LL, &a) ||
            !parse_num(dots + 2, 0, 2147483647LL, &b) || b < a)
            return 0;
    }
    c->seed_lo = (int)a;
    c->seed_hi = (int)b;
    return 1;
}

/* What the probe is told: the plate chose to wait. */
typedef struct {
    row *r;
    plate_watch *watch;
} probing;

static void on_wait(const hamlet_plate *p, int id, void *arg)
{
    probing *pr = arg;

    plate_watch_looked(&pr->watch[id - 1], p->tick);
    if (plate_job_open(p, id) != 0)
        pr->r->missed++;
}

/* One seed, played and measured. */
static void play(const config *c, int seed, row *r)
{
    const hamlet_tab_time *tm = hamlet_tab_time_get();
    hamlet_plate p;
    plate_ledger ledger;
    plate_watch watch[HAMLET_PLATE_CREATURES];
    probing pr;
    long long ticks = c->days * tm->ticks_per_day, i;
    int j, wait_ticks = hamlet_tab_verb(HAMLET_DO_WAIT)->time_ticks;

    memset(r, 0, sizeof *r);
    r->seed = seed;
    if (hamlet_plate_open(&p, (uint32_t)seed, c->edition, &r->err) != 0)
        return;
    memset(watch, 0, sizeof watch);
    pr.r = r;
    pr.watch = watch;
    hamlet_plate_probing(&p, on_wait, &pr);
    if (c->ledger)
        plate_ledger_begin(&ledger, &p);
    for (i = 0; i < ticks; i++) {
        if (hamlet_plate_tick(&p) != 0)
            break;
        if (c->ledger)
            r->ledger_breaks += plate_ledger_step(&ledger, &p);
        for (j = 0; j < p.ncreature; j++) {
            const hamlet_creature *cr = &p.creature[j];
            int stuck, osc, asleep;

            plate_watch_step(&watch[j], cr, p.tick, c->stuck_k, c->osc_m,
                             wait_ticks, &stuck, &osc, &asleep);
            if (stuck || osc || (asleep && plate_job_open(&p, cr->id) != 0))
                r->stuck++;
        }
    }
    r->err = hamlet_plate_error(&p, NULL);
    r->end_tick = p.tick;
    hamlet_plate_hash(&p, r->hash);
    for (j = 0; j < p.nthing; j++) {
        const hamlet_thing *t = &p.thing[j];

        if (t->id == 0 || t->form < 0 || t->form >= HAMLET_TAB_MAX)
            continue;
        if (t->holder == 0 && t->owner != 0)
            r->in[t->form] += t->count;
        else
            r->out[t->form] += t->count;
    }
    r->spent = p.spent;
    r->sprouted = p.sprouts;
    r->events = p.nevent;
    r->drops = p.drops;
    r->creature_ticks = p.tick * p.ncreature;
    r->idle_ticks = hamlet_plate_idle_ticks(&p);
    r->searches = p.searches;
    r->chunks = (long long)p.ground.box.held;
    r->bytes = (long long)chunk_box_bytes(&p.ground.box);
    hamlet_plate_close(&p);
}

/* Reads exactly n bytes; 0, 1 at the end of the pipe before any, or
 * -1 for a row cut short. */
static int read_whole(int fd, void *buf, size_t n)
{
    size_t got = 0;

    while (got < n) {
        ssize_t k = read(fd, (char *)buf + got, n - got);

        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0)
            return -1;
        if (k == 0)
            return got == 0 ? 1 : -1;
        got += (size_t)k;
    }
    return 0;
}

static int write_whole(int fd, const void *buf, size_t n)
{
    size_t put = 0;

    while (put < n) {
        ssize_t k = write(fd, (const char *)buf + put, n - put);

        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0)
            return -1;
        put += (size_t)k;
    }
    return 0;
}

/* Every seed's row, in order of seed, into rows[]. With one job the
 * seeds are played here; with more, each worker plays every jobs-th
 * seed and writes its rows down a pipe. 0, or -1. */
static int run_all(const config *c, row *rows, int n)
{
    int fds[JOBS_MAX], pids[JOBS_MAX], jobs = c->jobs, k, i, rc = 0;

    if (jobs > n)
        jobs = n;
    if (jobs <= 1) {
        for (i = 0; i < n; i++)
            play(c, c->seed_lo + i, &rows[i]);
        return 0;
    }
    fflush(stdout);
    fflush(stderr);
    for (k = 0; k < jobs; k++) {
        int pipefd[2];

        if (pipe(pipefd) != 0)
            return -1;
        pids[k] = (int)fork();
        if (pids[k] < 0)
            return -1;
        if (pids[k] == 0) {
            row r;
            int bad = 0;

            close(pipefd[0]);
            for (i = k; i < n && !bad; i += jobs) {
                play(c, c->seed_lo + i, &r);
                bad = write_whole(pipefd[1], &r, sizeof r) != 0;
            }
            close(pipefd[1]);
            _exit(bad ? 2 : 0);
        }
        close(pipefd[1]);
        fds[k] = pipefd[0];
    }
    for (k = 0; k < jobs; k++) {
        row r;
        int got, status;

        for (i = k; i < n; i += jobs) {
            got = read_whole(fds[k], &r, sizeof r);
            if (got != 0 || r.seed != c->seed_lo + i) {
                rc = -1;
                break;
            }
            rows[i] = r;
        }
        close(fds[k]);
        if (waitpid(pids[k], &status, 0) < 0 || !WIFEXITED(status) ||
            WEXITSTATUS(status) != 0)
            rc = -1;
    }
    return rc;
}

static int cmp_ll(const void *a, const void *b)
{
    long long x = *(const long long *)a, y = *(const long long *)b;

    return (x > y) - (x < y);
}

/* The settings, as the summary and the rows file both begin. */
static void put_settings(FILE *out, const char *lead, const config *c)
{
    const hamlet_edition *e =
        hamlet_tab_edition(c->edition == NULL
                               ? 0 : hamlet_tab_edition_id(c->edition));

    fprintf(out, "%smode\tplate\n", lead);
    fprintf(out, "%sseeds\t%d..%d\n", lead, c->seed_lo, c->seed_hi);
    fprintf(out, "%sdays_per_seed\t%lld\n", lead, c->days);
    fprintf(out, "%sedition\t%s\n", lead, e->name);
    fprintf(out, "%sstuck_k\t%d\n", lead, c->stuck_k);
    fprintf(out, "%sosc_m\t%d\n", lead, c->osc_m);
    fprintf(out, "%sledger\t%s\n", lead, c->ledger ? "on" : "off");
}

/* 1 if a form is one a thing can be: it has matter of its own.
 * A stump is a fixture and still a thing (it is chopped). */
static int is_piece(int form)
{
    const hamlet_form *f = hamlet_tab_form(form);

    return f != NULL && f->ml > 0;
}

static int write_rows(const config *c, const row *rows, int n)
{
    FILE *out = fopen(c->rows_path, "w");
    int i, j, bad;

    if (out == NULL)
        return -1;
    fprintf(out, "# hamlet-batch rows, one line for each seed\n");
    put_settings(out, "# ", c);
    fprintf(out, "seed\tend_tick\tstate\terror");
    for (j = 0; j < hamlet_tab_form_count(); j++) {
        if (is_piece(j))
            fprintf(out, "\tstockpiled_%s\telsewhere_%s",
                    hamlet_tab_form(j)->name, hamlet_tab_form(j)->name);
    }
    fprintf(out, "\tspent\tsprouted\tevents\tdrops\tcreature_ticks\t"
            "idle_ticks\tsearches\tground_chunks\tground_bytes\t"
            "ledger_breaks\tmissed_jobs\tstuck_with_job\n");
    for (i = 0; i < n; i++) {
        const row *r = &rows[i];

        fprintf(out, "%d\t%lld\t%s\t%d", r->seed, r->end_tick,
                r->hash[0] != '\0' ? r->hash : "-", r->err);
        for (j = 0; j < hamlet_tab_form_count(); j++) {
            if (is_piece(j))
                fprintf(out, "\t%lld\t%lld", r->in[j], r->out[j]);
        }
        fprintf(out, "\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t%lld\t",
                r->spent, r->sprouted, r->events, r->drops, r->creature_ticks,
                r->idle_ticks, r->searches, r->chunks, r->bytes);
        if (c->ledger)
            fprintf(out, "%lld", r->ledger_breaks);
        else
            putc('-', out);
        fprintf(out, "\t%lld\t%lld\n", r->missed, r->stuck);
    }
    bad = ferror(out);
    if (fclose(out) != 0)
        bad = 1;
    return bad ? -1 : 0;
}

/* The least, the middle and the most of one number over the rows.
 * The middle of an even count is the lower of its two. */
static void put_spread(const char *stem, const char *name, long long *vals,
                       int n)
{
    qsort(vals, (size_t)n, sizeof *vals, cmp_ll);
    printf("%s%s_min\t%lld\n", stem, name, vals[0]);
    printf("%s%s_median\t%lld\n", stem, name, vals[(n - 1) / 2]);
    printf("%s%s_max\t%lld\n", stem, name, vals[n - 1]);
}

static double seconds_now(void)
{
    struct timespec ts;

    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0.0;
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static int run(const config *c)
{
    double t0 = seconds_now(), took;
    long long n64 = (long long)c->seed_hi - c->seed_lo + 1;
    long long ticks = 0, spent = 0, sprouted = 0, events = 0, drops = 0;
    long long with = 0, idle = 0, ledger = 0, missed = 0, stuck = 0;
    long long *vals;
    row *rows;
    int n = (int)n64, i, j, rc = 0, stopped = 0;

    if (hamlet_tables_load() != 0)
        return refuse("failed to load defs", NULL);
    if (c->edition != NULL && hamlet_tab_edition_id(c->edition) < 0)
        return refuse("no such edition", c->edition);
    rows = calloc((size_t)n, sizeof *rows);
    vals = calloc((size_t)n, sizeof *vals);
    if (rows == NULL || vals == NULL || run_all(c, rows, n) != 0) {
        free(rows);
        free(vals);
        return refuse("the run failed: a worker stopped or memory ran out",
                      NULL);
    }
    if (c->rows_path != NULL && write_rows(c, rows, n) != 0)
        rc = refuse("cannot write", c->rows_path);
    for (i = 0; i < n; i++) {
        const row *r = &rows[i];

        stopped += r->err != 0;
        ticks += r->end_tick;
        spent += r->spent;
        sprouted += r->sprouted;
        events += r->events;
        drops += r->drops;
        with += r->creature_ticks;
        idle += r->idle_ticks;
        ledger += r->ledger_breaks;
        missed += r->missed;
        stuck += r->stuck;
    }
    if (rc == 0) {
        put_settings(stdout, "", c);
        printf("rows\t%d\n", n);
        printf("stopped\t%d\n", stopped);
        printf("ticks\t%lld\n", ticks);
        for (j = 0; j < hamlet_tab_form_count(); j++) {
            if (!is_piece(j))
                continue;
            for (i = 0; i < n; i++)
                vals[i] = rows[i].in[j];
            put_spread("stockpiled_", hamlet_tab_form(j)->name, vals, n);
        }
        printf("spent\t%lld\n", spent);
        printf("sprouted\t%lld\n", sprouted);
        printf("events\t%lld\n", events);
        printf("drops\t%lld\n", drops);
        /* A share, in thousandths, worked in whole numbers. */
        printf("idle_share\t%lld.%03lld\n",
               with > 0 ? idle / with : 0,
               with > 0 ? idle % with * 1000 / with : 0);
        for (i = 0; i < n; i++)
            vals[i] = rows[i].bytes;
        put_spread("ground_", "bytes", vals, n);
        if (c->ledger)
            printf("ledger_breaks\t%lld\n", ledger);
        else
            printf("ledger_breaks\t-\n");
        printf("missed_jobs\t%lld\n", missed);
        printf("stuck_with_job\t%lld\n", stuck);
        if (fflush(stdout) != 0 || ferror(stdout))
            rc = refuse("cannot write the summary", NULL);
    }
    if (rc == 0 && stopped > 0)
        rc = refuse("a plate stopped, or could not be made; its row says "
                    "why", NULL);
    if (rc == 0 && (ledger != 0 || missed != 0 || stuck != 0))
        rc = refuse("a count that must be 0 is not", NULL);
    took = seconds_now() - t0;
    fprintf(stderr, "%s: %lld ticks in %.2f s, %.0f ticks a second\n", prog,
            ticks, took, took > 0.0 ? (double)ticks / took : 0.0);
    free(rows);
    free(vals);
    return rc;
}

int batch_plate(int argc, char **argv, void (*usage)(FILE *))
{
    config c;
    long long v;
    int i;

    memset(&c, 0, sizeof c);
    c.seed_lo = 1;
    c.seed_hi = 100;
    c.days = 2;
    c.jobs = 1;
    c.stuck_k = 100;
    c.osc_m = 8;
    for (i = 1; i < argc; i++) {
        const char *flag = argv[i], *val;

        if (strcmp(flag, "--ledger") == 0) {
            c.ledger = 1;
            continue;
        }
        if (strcmp(flag, "--cycles") == 0 || strcmp(flag, "--ticks") == 0 ||
            strcmp(flag, "--reports") == 0 || strcmp(flag, "--set") == 0 ||
            strcmp(flag, "--compare") == 0)
            return refuse("not a flag of --mode plate", flag);
        if (strcmp(flag, "--mode") != 0 && strcmp(flag, "--seeds") != 0 &&
            strcmp(flag, "--days") != 0 && strcmp(flag, "-j") != 0 &&
            strcmp(flag, "--rows") != 0 && strcmp(flag, "--stuck") != 0 &&
            strcmp(flag, "--osc") != 0 && strcmp(flag, "--edition") != 0) {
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
        if (strcmp(flag, "--mode") == 0) {
            if (strcmp(val, "plate") != 0)
                return refuse("--mode was given twice", val);
        } else if (strcmp(flag, "--seeds") == 0) {
            if (!parse_seeds(val, &c))
                return refuse("bad seeds, want A..B", val);
        } else if (strcmp(flag, "--days") == 0) {
            if (!parse_num(val, 1, DAYS_MAX, &v))
                return refuse("bad days", val);
            c.days = v;
        } else if (strcmp(flag, "-j") == 0) {
            if (!parse_num(val, 1, JOBS_MAX, &v))
                return refuse("bad -j, want 1 to 64", val);
            c.jobs = (int)v;
        } else if (strcmp(flag, "--rows") == 0) {
            c.rows_path = val;
        } else if (strcmp(flag, "--stuck") == 0) {
            if (!parse_num(val, 1, 1000000000LL, &v))
                return refuse("bad --stuck", val);
            c.stuck_k = (int)v;
        } else if (strcmp(flag, "--osc") == 0) {
            if (!parse_num(val, 4, PLATE_OSC_MAX, &v))
                return refuse("bad --osc, want 4 to 64", val);
            c.osc_m = (int)v;
        } else {
            c.edition = val;
        }
    }
    if ((long long)c.seed_hi - c.seed_lo + 1 > SEEDS_MAX) {
        fprintf(stderr, "%s: %lld seeds is over the limit of %d\n", prog,
                (long long)c.seed_hi - c.seed_lo + 1, SEEDS_MAX);
        return 1;
    }
    return run(&c);
}
