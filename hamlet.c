/*
 * hamlet.c -- batch CLI for the village sim (working name).
 * Provides: flag parsing, stdin as commands or as a replay log of
 * input frames, an optional display-frame PPM, a dump of display
 * frames over a list of times, and the state dump on stdout, with the
 * log's records after it on request.
 * Assumptions: ISO C99 and libc only; the same seed and the same
 * stdin yield byte-identical stdout (when no --ppm/--time).
 */

/* Standard Headers */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "hamlet_dump.h"
#include "hamlet_plate_cli.h"
#include "hamlet_world.h"
#include "hamlet_view.h"

static const char *prog = "hamlet";

/* The CLI may end the process; the library files never do. */
static void die(const char *msg)
{
    fprintf(stderr, "%s: %s\n", prog, msg);
    exit(1);
}

/* One line for each form of the command. */
static void usage(FILE *out)
{
    fprintf(out,
            "usage: hamlet [--seed N] [--ticks N] [--replay] [--events]\n"
            "       hamlet [--seed N] [--time SEC] [--ppm PATH]\n"
            "       hamlet [--seed N] (--from SEC --to SEC --every SEC |"
            " --at SEC[,SEC...])\n"
            "              [--frames-out DIR] [--sheet PATH]"
            " [--drift X,Y | --drift vigil]\n"
            "              [--dim F] [--max-frames N]\n"
            "       hamlet [--seed N] --cycle-stats\n"
            "       hamlet --plate [--seed N] (--ticks N | --days N)"
            " [--map W,H]\n"
            "              [--events] [--hash] [--edition NAME]"
            " [--watch [--speed N]]\n"
            "       hamlet -h | --help\n");
}

/* --help: the forms, and what each is. */
static void help(FILE *out)
{
    usage(out);
    fprintf(out,
            "The forms do not mix. The first reads commands on stdin (with\n"
            "--replay, input frames) and prints the state dump, then the\n"
            "table of --events. The second draws one display frame. The\n"
            "third dumps display frames at the times named: an index of\n"
            "them on stdout, or with --frames-out in DIR beside the frames,\n"
            "and a contact sheet with --sheet. The display steps four times\n"
            "a second, so times less than 0.25 apart repeat a frame. The\n"
            "fourth counts display cycles. The fifth is the plate: a world\n"
            "of tiles from a seed, in which a founding party gathers into a\n"
            "stockpile. It reads no stdin, runs for N ticks or N days of\n"
            "the calendar, and prints its dump; then the state hash, a map\n"
            "W columns by H rows about the founding spot, and the table of\n"
            "events, each if asked for. --watch draws the map in place as\n"
            "the plate runs, at N times the pace of bodies (1 to 1000).\n");
}

static int is_numeral(const char *s)
{
    if (s[0] == '-' && (s[1] == '.' || (s[1] >= '0' && s[1] <= '9')))
        return 1;
    return 0;
}

/* The buffer is owned by the caller. CR is stripped. *len, if it is
 * asked for, gets the bytes the line holds: more than strlen says when
 * one of them is a NUL. */
static int read_line(FILE *in, char *buf, size_t cap, size_t *len)
{
    size_t n = 0;
    int c;

    while ((c = getc(in)) != EOF && c != '\n') {
        if (n + 1 >= cap)
            die("line too long");
        buf[n++] = (char)c;
    }
    if (c == EOF && n == 0)
        return 0;
    if (n > 0 && buf[n - 1] == '\r')
        n--;
    buf[n] = '\0';
    if (len != NULL)
        *len = n;
    return 1;
}

/* A decimal for the frame dump, the len bytes at s: digits, then at
 * most a point and one to three more digits; nothing else (no sign,
 * exponent, blank, nan or inf). *out gets thousandths. 1, or 0 if
 * the bytes are not one or it is over max. */
static int parse_milli(const char *s, size_t len, long long max,
                       long long *out)
{
    long long v = 0;
    size_t i;
    int nfrac = 0;

    if (len == 0 || s[0] < '0' || s[0] > '9')
        return 0;
    for (i = 0; i < len && s[i] >= '0' && s[i] <= '9'; i++) {
        v = v * 10 + (s[i] - '0');
        if (v > max)
            return 0;
    }
    v *= 1000;
    if (i < len && s[i] == '.') {
        for (i++; i < len && s[i] >= '0' && s[i] <= '9'; i++) {
            if (++nfrac > 3)
                return 0;
            v += (s[i] - '0') * (nfrac == 1 ? 100 : nfrac == 2 ? 10 : 1);
        }
        if (nfrac == 0)
            return 0;
    }
    if (i != len || v > max)
        return 0;
    *out = v;
    return 1;
}

/* --at: display times in seconds, comma-separated and strictly
 * ascending. Returns how many and sets *times (the caller frees it);
 * 0 if the list is not one, -1 if there is no memory for it. */
static int parse_at(const char *list, long long **times)
{
    const char *p = list, *comma;
    long long *v, ms;
    size_t len;
    int n = 1, i = 0;

    for (comma = list; (comma = strchr(comma, ',')) != NULL; comma++)
        n++;
    v = malloc((size_t)n * sizeof *v);
    if (v == NULL)
        return -1;
    for (;;) {
        comma = strchr(p, ',');
        len = comma != NULL ? (size_t)(comma - p) : strlen(p);
        if (!parse_milli(p, len, HAMLET_DUMP_MS_MAX, &ms) ||
            (i > 0 && ms <= v[i - 1]))
            break;
        v[i++] = ms;
        if (comma == NULL) {
            *times = v;
            return n;
        }
        p = comma + 1;
    }
    free(v);
    return 0;
}

/* --drift: "vigil", or X,Y in whole pixels, each at most
 * HAMLET_DUMP_DRIFT_MAX either way. 1, or 0 if it is neither. */
static int parse_drift(const char *s, int *vigil, int *x, int *y)
{
    int v[2], i, n, neg;

    *vigil = hamlet_eq(s, "vigil");
    if (*vigil)
        return 1;
    for (i = 0; i < 2; i++) {
        neg = *s == '-';
        if (neg)
            s++;
        if (*s < '0' || *s > '9')
            return 0;
        for (n = 0; *s >= '0' && *s <= '9'; s++) {
            n = n * 10 + (*s - '0');
            if (n > HAMLET_DUMP_DRIFT_MAX)
                return 0;
        }
        if (*s != (i == 0 ? ',' : '\0'))
            return 0;
        v[i] = neg ? -n : n;
        s++;
    }
    *x = v[0];
    *y = v[1];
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

/* A string from outside (a name from the tables, a line of a replay
 * log) is escaped when it is printed (CONTRACT 14): control bytes, DEL
 * and backslash print as a backslash and three octal digits, so it
 * cannot forge a column or a line. Every other byte is printed as it
 * is. */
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

/* The end of a batch run: the dump, then the exit code, which is 1
 * if the world stopped on an error or `refused` is set, else 0. A
 * stop is reported last on stderr, as "world stopped: <reason>": the
 * bare reason can also be a refusal ("out of actors" from create). */
static int batch_end(hamlet_world *w, int refused)
{
    const char *why;

    hamlet_world_dump(w, stdout);
    if (hamlet_world_error(w, &why) != 0) {
        fprintf(stderr, "%s: world stopped: %s\n", prog, why);
        return 1;
    }
    return refused ? 1 : 0;
}

/* The batch run on a ready world: `ticks` fixed ticks, the commands
 * on `in`, then the dump. Returns the exit code: 1 if the world
 * stopped on an error or a command was refused, else 0. */
static int batch(hamlet_world *w, long long ticks, FILE *in)
{
    char line[HAMLET_LINE_CAP];
    long long t;

    for (t = 0; t < ticks; t++)
        hamlet_world_tick(w);
    while (read_line(in, line, sizeof line, NULL)) {
        if (!hamlet_world_command(w, line))
            break;
    }
    return batch_end(w, hamlet_refused());
}

/* --replay: the same run with `in` read as a replay log, one input
 * frame a line (hamlet_input_replay_frame), not one command a line.
 * A frame's text is HAMLET_FRAME_CAP - 1 bytes at most; the buffer
 * has room for a CR after that, and a longer line ends the run as an
 * over-long command line does. A line that is not a frame is named,
 * by its number and its text, and ends the replay: the frames after
 * it were recorded on a world this one no longer is. So does a line
 * that holds a NUL byte, which would hide the rest of it. The dump is
 * still printed. Returns the exit code: 1 for such a line, a frame
 * that refused a command, or a stopped world, else 0. */
static int replay(hamlet_world *w, long long ticks, FILE *in)
{
    char line[HAMLET_FRAME_CAP + 1];
    long long t, nline = 0;
    size_t len;
    int refused = 0;

    for (t = 0; t < ticks; t++)
        hamlet_world_tick(w);
    while (read_line(in, line, sizeof line, &len)) {
        nline++;
        if (len > HAMLET_FRAME_CAP - 1)
            die("line too long");
        if (strlen(line) != len) {
            fprintf(stderr, "%s: NUL byte at line %lld\n", prog, nline);
            refused = 1;
            break;
        }
        if (hamlet_input_replay_frame(w, line) < 0) {
            fprintf(stderr, "%s: bad frame at line %lld: ", prog, nline);
            put_escaped(stderr, line);
            putc('\n', stderr);
            refused = 1;
            break;
        }
        if (hamlet_input_refused(w) > 0)
            refused = 1;
    }
    return batch_end(w, refused);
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

/* The same for a replay run: the dump, from replay(), then the table. */
static int replay_output(hamlet_world *w, long long ticks, FILE *in,
                         int events)
{
    int rc = replay(w, ticks, in);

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

/* The flags of the frame dump; each takes a value. The flag's own
 * text if arg is one, else NULL. */
static const char *dump_flag(const char *arg)
{
    static const char *const flags[] = {
        "--from", "--to", "--every", "--at", "--frames-out", "--sheet",
        "--drift", "--dim", "--max-frames"
    };
    size_t i;

    for (i = 0; i < sizeof flags / sizeof flags[0]; i++) {
        if (hamlet_eq(arg, flags[i]))
            return flags[i];
    }
    return NULL;
}

/* A refusal that names the value it will not take. The value is from
 * the command line, so it is escaped (CONTRACT 14). Returns 1. */
static int refuse_val(const char *why, const char *val)
{
    fprintf(stderr, "%s: %s: ", prog, why);
    put_escaped(stderr, val);
    putc('\n', stderr);
    return 1;
}

/* The dump of an open view, and the exit code: 1 if it was refused or
 * failed, and 1 as well if a world it sampled had stopped, whose
 * frames are written all the same (the title alone, as --time writes
 * one). The reason goes to stderr. */
static int dump_view(hamlet_view *v, const hamlet_dump_opts *o)
{
    char why[4352];

    if (hamlet_dump_run(v, o, why, sizeof why) != 0) {
        /* The reason may hold a path from the command line. */
        fprintf(stderr, "%s: ", prog);
        put_escaped(stderr, why);
        putc('\n', stderr);
        return 1;
    }
    return 0;
}

/* The frame dump: check its flags as a whole, list its times, open
 * the view as the display path does and hand both to dump_view. The
 * index goes to stdout unless the frames are written, when it is in
 * their directory; with neither --frames-out nor --sheet the index is
 * all there is. Returns the exit code: 1 for a refusal, a failed
 * write, or a world that had stopped, each named on stderr. */
static int frame_dump(int have_seed, int seed, const char *from_arg,
                      const char *to_arg, const char *every_arg,
                      const char *at_arg, const char *frames_dir,
                      const char *sheet_path, const char *drift_arg,
                      const char *dim_arg, long long max_frames)
{
    static hamlet_view view;
    hamlet_dump_opts o;
    long long *times = NULL, from, to, every, count, dim, k;
    int rc;

    memset(&o, 0, sizeof o);
    o.dir = frames_dir;
    o.sheet = sheet_path;
    o.index = stdout;
    if (at_arg != NULL &&
        (from_arg != NULL || to_arg != NULL || every_arg != NULL)) {
        fprintf(stderr, "%s: use --at, or --from, --to and --every, "
                "not both\n", prog);
        return 1;
    }
    if (at_arg == NULL &&
        (from_arg == NULL || to_arg == NULL || every_arg == NULL)) {
        fprintf(stderr, "%s: the frame dump needs --from, --to and "
                "--every, or --at\n", prog);
        return 1;
    }
    if (max_frames < 1)
        return refuse_val("out of range", "0");
    if (drift_arg != NULL &&
        !parse_drift(drift_arg, &o.drift_vigil, &o.drift_x, &o.drift_y))
        return refuse_val("bad drift", drift_arg);
    if (dim_arg != NULL) {
        if (!parse_milli(dim_arg, strlen(dim_arg), HAMLET_DUMP_DIM_FULL,
                         &dim) || dim < 1)
            return refuse_val("bad dim", dim_arg);
        o.dim_milli = (int)dim;
    }
    if (at_arg != NULL) {
        count = parse_at(at_arg, &times);
        if (count < 0) {
            fprintf(stderr, "%s: out of memory\n", prog);
            return 1;
        }
        if (count == 0)
            return refuse_val("bad time list", at_arg);
    } else {
        if (!parse_milli(from_arg, strlen(from_arg), HAMLET_DUMP_MS_MAX,
                         &from))
            return refuse_val("bad time", from_arg);
        if (!parse_milli(to_arg, strlen(to_arg), HAMLET_DUMP_MS_MAX, &to))
            return refuse_val("bad time", to_arg);
        if (!parse_milli(every_arg, strlen(every_arg), HAMLET_DUMP_MS_MAX,
                         &every) || every < 1)
            return refuse_val("bad step", every_arg);
        if (from > to) {
            fprintf(stderr, "%s: --from %s is after --to %s\n", prog,
                    from_arg, to_arg);
            return 1;
        }
        count = (to - from) / every + 1;
    }
    if (count > max_frames) {
        fprintf(stderr, "%s: %lld frames is over the limit of %lld "
                "(--max-frames)\n", prog, count, max_frames);
        free(times);
        return 1;
    }
    if (times == NULL) {
        times = malloc((size_t)count * sizeof *times);
        if (times == NULL) {
            fprintf(stderr, "%s: out of memory\n", prog);
            return 1;
        }
        for (k = 0; k < count; k++)
            times[k] = from + k * every;
    }
    o.at_ms = times;
    o.n = (int)count;
    if (have_seed)
        hamlet_view_open(&view, seed);
    else
        hamlet_view_open_default(&view);
    rc = dump_view(&view, &o);
    free(times);
    return rc;
}

/* The plate (request E1-01): its flags' values read, and the run
 * handed to hamlet_plate_cli. --ticks was read with the first form's
 * bound, which the plate keeps. */
static int plate(int seed, long long ticks, const char *days_arg,
                 const char *map_arg, const char *edition_arg,
                 const char *speed_arg, int events, int hash, int watch)
{
    hamlet_plate_opts o;
    long long v;

    memset(&o, 0, sizeof o);
    o.prog = prog;
    o.seed = (uint32_t)seed;
    o.ticks = ticks;
    o.days = -1;
    o.events = events;
    o.hash = hash;
    o.watch = watch;
    o.speed = 1;
    o.edition = edition_arg;
    if (days_arg != NULL) {
        if (!hamlet_parse_u(days_arg, (long long)INT_MAX, &v, 0))
            return 1;
        o.days = v;
    }
    if ((ticks >= 0) == (days_arg != NULL)) {
        fprintf(stderr, "%s: --plate takes one of --ticks N and --days N\n",
                prog);
        return 1;
    }
    if (map_arg != NULL) {
        const char *comma = strchr(map_arg, ',');
        char wide[16];
        long long tall;

        if (comma == NULL || comma == map_arg ||
            (size_t)(comma - map_arg) >= sizeof wide) {
            fprintf(stderr, "%s: bad map, want W,H: %s\n", prog, map_arg);
            return 1;
        }
        memcpy(wide, map_arg, (size_t)(comma - map_arg));
        wide[comma - map_arg] = '\0';
        if (!hamlet_parse_u(wide, 4096, &v, 0) ||
            !hamlet_parse_u(comma + 1, 4096, &tall, 0))
            return 1;
        if (v < 1 || tall < 1) {
            fprintf(stderr, "%s: bad map, want W,H: %s\n", prog, map_arg);
            return 1;
        }
        o.map_w = (int)v;
        o.map_h = (int)tall;
    }
    if (speed_arg != NULL) {
        if (!watch) {
            fprintf(stderr, "%s: --speed goes with --watch\n", prog);
            return 1;
        }
        if (!hamlet_parse_u(speed_arg, 1000, &v, 0))
            return 1;
        if (v < 1) {
            fprintf(stderr, "%s: bad speed, want 1 to 1000: %s\n", prog,
                    speed_arg);
            return 1;
        }
        o.speed = (int)v;
    }
    return hamlet_plate_cli(&o);
}

int main(int argc, char **argv)
{
    hamlet_world w;
    hamlet_view view;
    int seed = 1, have_seed = 0, have_stats = 0, have_events = 0;
    int have_replay = 0;
    long long ticks = -1;
    long long tv;
    int i, have_time = 0;
    double tsec = 0.0;
    const char *ppm_path = NULL;
    int st_cycles, st_short, st_full;
    /* The frame dump: its times, where it writes, and how. */
    const char *from_arg = NULL, *to_arg = NULL, *every_arg = NULL;
    const char *at_arg = NULL, *frames_dir = NULL, *sheet_path = NULL;
    const char *drift_arg = NULL, *dim_arg = NULL;
    long long max_frames = HAMLET_DUMP_DEFAULT_FRAMES, have_max = 0;
    /* The plate: its own flags, as they were written. */
    const char *days_arg = NULL, *map_arg = NULL, *edition_arg = NULL;
    const char *speed_arg = NULL;
    int have_plate = 0, have_hash = 0, have_watch = 0;

    for (i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || is_numeral(argv[i]) ||
            hamlet_eq(argv[i], "-"))
            break;
        if (hamlet_eq(argv[i], "--")) {
            i++;
            break;
        }
        if (hamlet_eq(argv[i], "-h") || hamlet_eq(argv[i], "--help")) {
            help(stdout);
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
        if (hamlet_eq(argv[i], "--replay")) {
            have_replay = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--plate")) {
            have_plate = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--hash")) {
            have_hash = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--watch")) {
            have_watch = 1;
            continue;
        }
        if (hamlet_eq(argv[i], "--days") || hamlet_eq(argv[i], "--map") ||
            hamlet_eq(argv[i], "--edition") || hamlet_eq(argv[i], "--speed")) {
            const char **slot = hamlet_eq(argv[i], "--days") ? &days_arg :
                                hamlet_eq(argv[i], "--map") ? &map_arg :
                                hamlet_eq(argv[i], "--edition") ? &edition_arg
                                                                : &speed_arg;

            if (i + 1 >= argc) {
                fprintf(stderr, "%s: missing value for %s\n", prog, argv[i]);
                return 1;
            }
            *slot = argv[++i];
            continue;
        }
        if (dump_flag(argv[i]) != NULL) {
            const char **slot;

            if (i + 1 >= argc) {
                fprintf(stderr, "%s: missing value for %s\n", prog, argv[i]);
                return 1;
            }
            slot = hamlet_eq(argv[i], "--from") ? &from_arg :
                   hamlet_eq(argv[i], "--to") ? &to_arg :
                   hamlet_eq(argv[i], "--every") ? &every_arg :
                   hamlet_eq(argv[i], "--at") ? &at_arg :
                   hamlet_eq(argv[i], "--frames-out") ? &frames_dir :
                   hamlet_eq(argv[i], "--sheet") ? &sheet_path :
                   hamlet_eq(argv[i], "--drift") ? &drift_arg :
                   hamlet_eq(argv[i], "--dim") ? &dim_arg : NULL;
            i++;
            if (slot != NULL) {
                *slot = argv[i];
                continue;
            }
            if (!hamlet_parse_u(argv[i], HAMLET_DUMP_MAX_FRAMES,
                                &max_frames, 0))
                return 1;
            have_max = 1;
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
    if (have_plate || days_arg != NULL || map_arg != NULL ||
        edition_arg != NULL || speed_arg != NULL || have_hash || have_watch) {
        /* The forms do not mix, and the plate reads no stdin. */
        if (!have_plate) {
            fprintf(stderr, "%s: --days, --map, --hash, --edition, --watch "
                    "and --speed go with --plate\n", prog);
            return 1;
        }
        if (have_replay || have_time || ppm_path != NULL || have_stats ||
            from_arg != NULL || to_arg != NULL || every_arg != NULL ||
            at_arg != NULL || frames_dir != NULL || sheet_path != NULL ||
            drift_arg != NULL || dim_arg != NULL || have_max) {
            fprintf(stderr, "%s: --plate cannot be combined with --replay, "
                    "--time, --ppm, --cycle-stats or the frame dump\n", prog);
            return 1;
        }
        return plate(have_seed ? seed : 1, ticks, days_arg, map_arg,
                     edition_arg, speed_arg, have_events, have_hash,
                     have_watch);
    }
    if (from_arg != NULL || to_arg != NULL || every_arg != NULL ||
        at_arg != NULL || frames_dir != NULL || sheet_path != NULL ||
        drift_arg != NULL || dim_arg != NULL || have_max) {
        /* The forms do not mix, and the dump reads no stdin. */
        if (ticks >= 0 || have_replay || have_events || have_time ||
            ppm_path != NULL || have_stats) {
            fprintf(stderr, "%s: the frame dump (--from, --to, --every, "
                    "--at, --frames-out, --sheet, --drift, --dim, "
                    "--max-frames) cannot be combined with --ticks, "
                    "--replay, --events, --time, --ppm or --cycle-stats\n",
                    prog);
            return 1;
        }
        return frame_dump(have_seed, seed, from_arg, to_arg, every_arg,
                          at_arg, frames_dir, sheet_path, drift_arg,
                          dim_arg, max_frames);
    }
    if (have_time && ticks >= 0) {
        fprintf(stderr, "%s: use only one of --time and --ticks\n", prog);
        return 1;
    }
    /* --ppm alone is the frame at t = 0: the display form all the same. */
    if (ppm_path != NULL && ticks >= 0) {
        fprintf(stderr, "%s: --ppm cannot be combined with --ticks\n", prog);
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
    /* A replay drives a bare world; the display path reads no stdin. */
    if (have_replay && (have_time || ppm_path != NULL || have_stats)) {
        fprintf(stderr, "%s: --replay cannot be combined with "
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
    if (have_replay)
        return replay_output(&w, ticks, stdin, have_events);
    return batch_output(&w, ticks, stdin, have_events);
}
