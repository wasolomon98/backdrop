/*
 * hamlet.c -- batch CLI for the village sim (working name).
 * Provides: flag parsing, stdin commands, an optional display-frame
 * PPM, and the state dump on stdout, with the log's records after it
 * on request.
 * Assumptions: ISO C99 and libc only; the same seed and the same
 * stdin commands yield byte-identical stdout (when no --ppm/--time).
 */

/* Standard Headers */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "hamlet_world.h"
#include "hamlet_view.h"

static const char *prog = "hamlet";

/* The CLI may end the process; the library files never do. */
static void die(const char *msg)
{
    fprintf(stderr, "%s: %s\n", prog, msg);
    exit(1);
}

static void usage(FILE *out)
{
    fprintf(out,
            "usage: hamlet [--seed N] [--ticks N] [--events] [--time SEC] "
            "[--ppm PATH] [--cycle-stats] [-h | --help]\n");
}

static int is_numeral(const char *s)
{
    if (s[0] == '-' && (s[1] == '.' || (s[1] >= '0' && s[1] <= '9')))
        return 1;
    return 0;
}

/* The buffer is owned by the caller. CR is stripped. */
static int read_line(FILE *in, char *buf, size_t cap)
{
    size_t n = 0;
    int c;

    while ((c = getc(in)) != EOF) {
        if (c == '\n') {
            buf[n] = '\0';
            if (n > 0 && buf[n - 1] == '\r')
                buf[n - 1] = '\0';
            return 1;
        }
        if (n + 1 >= cap)
            die("line too long");
        buf[n++] = (char)c;
    }
    if (n == 0)
        return 0;
    buf[n] = '\0';
    if (buf[n - 1] == '\r')
        buf[n - 1] = '\0';
    return 1;
}

static int parse_time(const char *s, double *out)
{
    char *end;
    double v;

    if (s == NULL || s[0] == '\0')
        return 0;
    v = strtod(s, &end);
    if (end == s || *end != '\0')
        return 0;
    if (v < 0.0)
        return 0;
    *out = v;
    return 1;
}

/* The batch run on a ready world: `ticks` fixed ticks, the commands
 * on `in`, then the dump. Returns the exit code: 1 if the world
 * stopped on an error or a command was refused, else 0. A stop is
 * reported last on stderr, as "world stopped: <reason>": the bare
 * reason can also be a refusal ("out of actors" from create). */
static int batch(hamlet_world *w, long long ticks, FILE *in)
{
    char line[HAMLET_LINE_CAP];
    const char *why;
    long long t;

    for (t = 0; t < ticks; t++)
        hamlet_world_tick(w);
    while (read_line(in, line, sizeof line)) {
        if (!hamlet_world_command(w, line))
            break;
    }
    hamlet_world_dump(w, stdout);
    if (hamlet_world_error(w, &why) != 0) {
        fprintf(stderr, "%s: world stopped: %s\n", prog, why);
        return 1;
    }
    return hamlet_refused() ? 1 : 0;
}

/* A name from the tables is a string from outside (CONTRACT 14):
 * control bytes, DEL and backslash print as a backslash and three
 * octal digits, so a name cannot forge a column or a line. Every
 * other byte is printed as it is. */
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

/* A kind by name: "-" where the record has none, "-?" for an id the
 * tables do not have. No name begins with '-', so neither can be
 * taken for one. */
static void put_kind(FILE *out, int kind)
{
    const hamlet_kind *k = hamlet_defs_kind(kind);

    if (k != NULL)
        put_escaped(out, k->name);
    else
        fputs(kind < 0 ? "-" : "-?", out);
}

/* --events: the log's records as text. A header line of column names,
 * then one tab-separated line per event, oldest first: at most the
 * newest HAMLET_MAX_LOG, as in the dump's log. Verbs and kinds print
 * by name; the rest are the record's numbers. */
static void print_events(const hamlet_world *w, FILE *out)
{
    hamlet_log_event e;
    int i, n = hamlet_log_len(w);

    fprintf(out, "seq\ttick\tverb\tsubj\tobj\tsubj_faction\tobj_faction\t"
            "subj_kind\tobj_kind\tsx\tsy\tx\ty\n");
    for (i = 0; i < n; i++) {
        if (hamlet_log_event_at(w, i, &e) != 0)
            break;
        fprintf(out, "%lld\t%lld\t%s\t%d\t%d\t%d\t%d\t",
                e.seq, e.tick, hamlet_log_verb_name(e.verb),
                e.subj, e.obj, e.subj_faction, e.obj_faction);
        put_kind(out, e.subj_kind);
        putc('\t', out);
        put_kind(out, e.obj_kind);
        fprintf(out, "\t%d\t%d\t%d\t%d\n", e.sx, e.sy, e.x, e.y);
    }
}

/* Everything a batch run puts on stdout: the dump, from batch(), and
 * then the log's records if they were asked for. The table is printed
 * whatever the exit code is to be: after a refused command, after a
 * quit, and for a world that stopped, where it shows what led up to
 * the stop. */
static int batch_output(hamlet_world *w, long long ticks, FILE *in,
                        int events)
{
    int rc = batch(w, ticks, in);

    if (events)
        print_events(w, stdout);
    return rc;
}

/* The display run on an open view: seek to tsec, write the PPM if a
 * path is given, print the frame meta. Returns the exit code: 1 if
 * the PPM could not be written, defs failed to load, or the world
 * stopped on an error (the reason goes to stderr), else 0. A frame
 * of the title alone is still a failure to report. When defs failed
 * to load, no PPM is written. */
static int display(hamlet_view *v, double tsec, const char *ppm_path)
{
    const char *why;

    hamlet_view_seek_time(v, tsec);
    /* No PPM when the tables did not load: a title-only file would
     * look like a frame (R01-3). A stopped world still writes it. */
    if (ppm_path != NULL && v->ready) {
        if (hamlet_view_write_ppm(v, ppm_path, 0.0, 0.0) != 0) {
            fprintf(stderr, "%s: write %s failed\n", prog, ppm_path);
            return 1;
        }
    }
    printf("base %d\n", v->base_seed);
    printf("cycle %d\n", v->cycle);
    printf("seed %d\n", v->w.seed);
    printf("tick %lld\n", v->w.tick);
    printf("time %.3f\n", tsec);
    if (!v->ready) {
        fprintf(stderr, "%s: failed to load defs\n", prog);
        return 1;
    }
    if (hamlet_world_error(&v->w, &why) != 0) {
        fprintf(stderr, "%s: world stopped: %s\n", prog, why);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    hamlet_world w;
    hamlet_view view;
    int seed = 1, have_seed = 0, have_stats = 0, have_events = 0;
    long long ticks = -1;
    long long tv;
    int i, have_time = 0;
    double tsec = 0.0;
    const char *ppm_path = NULL;
    int st_cycles, st_short, st_full;

    for (i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || is_numeral(argv[i]) ||
            hamlet_eq(argv[i], "-"))
            break;
        if (hamlet_eq(argv[i], "--")) {
            i++;
            break;
        }
        if (hamlet_eq(argv[i], "-h") || hamlet_eq(argv[i], "--help")) {
            usage(stdout);
            return 0;
        }
        if (hamlet_eq(argv[i], "--seed")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: missing value for --seed\n", prog);
                return 1;
            }
            if (!hamlet_parse_u(argv[++i], (long long)INT_MAX, &tv, 0))
                return 1;
            seed = (int)tv;
            have_seed = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--ticks")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: missing value for --ticks\n", prog);
                return 1;
            }
            if (!hamlet_parse_u(argv[++i], (long long)HAMLET_TICKS_MAX,
                                &tv, 0))
                return 1;
            ticks = tv;
            continue;
        }
        if (hamlet_eq(argv[i], "--time")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: missing value for --time\n", prog);
                return 1;
            }
            if (!parse_time(argv[++i], &tsec)) {
                fprintf(stderr, "%s: bad time: %s\n", prog, argv[i]);
                return 1;
            }
            have_time = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--ppm")) {
            if (i + 1 >= argc) {
                fprintf(stderr, "%s: missing value for --ppm\n", prog);
                return 1;
            }
            ppm_path = argv[++i];
            continue;
        }
        if (hamlet_eq(argv[i], "--cycle-stats")) {
            have_stats = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--events")) {
            have_events = 1;
            continue;
        }
        fprintf(stderr, "%s: unknown flag: %s\n", prog, argv[i]);
        usage(stderr);
        return 1;
    }
    if (i < argc) {
        fprintf(stderr, "%s: unexpected operand: %s\n", prog, argv[i]);
        usage(stderr);
        return 1;
    }
    if (have_time && ticks >= 0) {
        fprintf(stderr, "%s: use only one of --time and --ticks\n", prog);
        return 1;
    }
    if (have_stats && (have_time || ticks >= 0 || ppm_path != NULL)) {
        fprintf(stderr, "%s: --cycle-stats cannot be combined with "
                "--time, --ticks or --ppm\n", prog);
        return 1;
    }
    /* The table follows the batch dump; the display path prints none. */
    if (have_events && (have_time || ppm_path != NULL || have_stats)) {
        fprintf(stderr, "%s: --events cannot be combined with "
                "--time, --ppm or --cycle-stats\n", prog);
        return 1;
    }

    if (have_stats) {
        if (!have_seed)
            seed = 1;
        if (hamlet_view_cycle_stats(seed, HAMLET_STATS_TICKS,
                                    &st_cycles, &st_short, &st_full) != 0) {
            fprintf(stderr, "%s: failed to load defs\n", prog);
            return 1;
        }
        printf("cycles %d\n", st_cycles);
        printf("short10 %d\n", st_short);
        printf("full %d\n", st_full);
        return 0;
    }

    if (have_time || ppm_path != NULL) {
        if (!have_time)
            tsec = 0.0;
        if (have_seed)
            hamlet_view_open(&view, seed);
        else
            hamlet_view_open_default(&view);
        return display(&view, tsec, ppm_path);
    }

    if (hamlet_world_init(&w, seed) != 0) {
        fprintf(stderr, "%s: failed to load defs\n", prog);
        return 1;
    }
    return batch_output(&w, ticks, stdin, have_events);
}
