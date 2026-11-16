/*
 * test/input_queue.c -- request 03: the input queue in core. Compiled
 * by test.sh; not part of the hamlet binary.
 *
 * It stands where a keyboard bridge stands: it uses the public
 * headers and, where a case cannot be reached otherwise, the public
 * fields of the world. One law per mode:
 *   bounds   what hamlet_input takes and what it turns away, and the
 *            count of what a full queue dropped
 *   worlds   two worlds never see each other's commands
 *   ticks    how far each kind of frame moves the clock, exactly, and
 *            how many of its commands it refused
 *   record   the text a frame leaves behind, from init to init
 *   lines    the lines hamlet_input_replay_frame runs, and the ones
 *            it turns away with the world untouched
 *   stopped  a stopped world: a frame applies nothing and returns 0
 *   view     a view's display clock leaves the queue alone
 *   batch    the batch command path keeps its own bound on `tick N`
 *   replay DIR
 *            the replay law: a session's frame texts, replayed on a
 *            fresh world, give the same world byte for byte
 *   emit SEED LOG DUMP
 *            write that session's frame log (and LOG.crlf, the same
 *            with CRLF line ends) and its dump, for the sheet to
 *            hand to bin/hamlet --replay
 * Refused commands complain on stderr as they do anywhere; the
 * harness's own lines begin "input_queue:". Nothing is written to
 * stdout except by emit.
 */

/* Standard Headers */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "hamlet_view.h"
#include "hamlet_world.h"

enum {
    SETUP_FAILED = 90,          /* the test could not get started */
    BAD_MODE = 91,
    QMAX = HAMLET_INPUT_QMAX,
    CMD_MAX = HAMLET_LINE_CAP - 1,      /* the longest command */
    FRAME_MAX = HAMLET_FRAME_CAP - 1,   /* the longest frame text */
    SEEDS = 10,                 /* request 03, criterion 5 */
    FRAMES = 200,
    CREATE_AT = 5,              /* the session's first create */
    WALK_END = 90,              /* an even seed walks one way until here */
    FULL_AT = 120,              /* a frame of QMAX commands of CMD_MAX bytes */
    BURST_AT = 150,             /* a frame of QMAX short commands */
    FAKE_ID = 1000              /* ids of filler actors start here */
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "input_queue: %s\n", what);
    return code;
}

static int fail_at(int code, const char *what, const char *which)
{
    fprintf(stderr, "input_queue: %s: [%s]\n", what, which);
    return code;
}

/* The living actor with this id, or NULL. Borrowed from the world. */
static hamlet_actor *actor_of(hamlet_world *w, int id)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w->actors[i].alive && w->actors[i].id == id)
            return &w->actors[i];
    }
    return NULL;
}

static int count_alive(const hamlet_world *w)
{
    int i, n = 0;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w->actors[i].alive)
            n++;
    }
    return n;
}

/* Queue the commands of one frame, written with '|' between them
 * ("" is no command). 0, or -1 if hamlet_input turned one away. */
static int offer(hamlet_world *w, const char *cmds)
{
    char one[HAMLET_LINE_CAP];
    const char *p = cmds, *bar;
    size_t n;

    while (*p != '\0') {
        bar = strchr(p, '|');
        n = bar != NULL ? (size_t)(bar - p) : strlen(p);
        if (n >= sizeof one)
            return -1;
        memcpy(one, p, n);
        one[n] = '\0';
        if (hamlet_input(w, one) != 0)
            return -1;
        p = bar != NULL ? bar + 1 : p + n;
    }
    return 0;
}

/* The text a frame of those commands leaves: ';' where '|' was, and
 * "." for none. */
static void text_of(char *out, size_t cap, const char *cmds)
{
    size_t i;

    snprintf(out, cap, "%s", cmds[0] != '\0' ? cmds : ".");
    for (i = 0; out[i] != '\0'; i++) {
        if (out[i] == '|')
            out[i] = ';';
    }
}

/* A string of n copies of c. buf must hold n + 1 bytes. */
static char *fill(char *buf, size_t n, char c)
{
    memset(buf, c, n);
    buf[n] = '\0';
    return buf;
}

/* A command of exactly CMD_MAX bytes that the frame step runs: `tick`,
 * a run of spaces, and the count. */
static char *long_tick(char *buf, char count)
{
    fill(buf, CMD_MAX, ' ');
    memcpy(buf, "tick", 4);
    buf[CMD_MAX - 1] = count;
    return buf;
}

/* --------------------------------------------------------------------------- */
/* bounds: what the queue takes.                                                */
/* --------------------------------------------------------------------------- */

/* Texts hamlet_input turns away whatever the queue holds. */
static const char *const TURNED_AWAY[] = {
    "", " ", "   ", "\t", " \t ",               /* nothing but padding */
    ".", " . ", "\t.\t",                        /* the idle mark */
    ";", "n;e", "n;", ";n", "tick 5;", "a ; b", /* the frame separator */
    "n\n", "\n", "n\ne", "n\r", "\r", "n\r\n",  /* a line ending */
    "tick\t5", "a\001b", "\037", "n\177",       /* control bytes and DEL */
    "caf\303\251", "\200", "n\377"              /* 8-bit bytes */
};

/* Texts it takes, and what it keeps of each. */
static const char *const TAKEN[][2] = {
    { "n", "n" },
    { "  n", "n" }, { "n  ", "n" }, { "\tn\t", "n" }, { " \t n \t ", "n" },
    { " tick 5 ", "tick 5" },
    { "tick   5", "tick   5" },                 /* spaces inside are kept */
    { "a ~b", "a ~b" },                         /* 0x20 and 0x7e are in */
    { "..", ".." }, { ". .", ". ." },           /* not the idle mark */
    { "dance", "dance" }, { "look", "look" }, { "quit", "quit" }
};

static int mode_bounds(void)
{
    static hamlet_world w, was;
    char big[HAMLET_LINE_CAP + 64], padded[HAMLET_LINE_CAP + 64];
    const char *text;
    size_t i, n;
    int k;

    /* The numbers a bridge sizes its buffers by. */
    if (HAMLET_INPUT_QMAX != 32 || HAMLET_LINE_CAP != 256 ||
        HAMLET_FRAME_CAP != 8192 || HAMLET_FRAME_TICKS_MAX != 600 ||
        HAMLET_TICKS_MAX != 10000000)
        return fail(31, "a public bound of the queue changed");
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_input_queued(&w) != 0 || hamlet_input_dropped(&w) != 0)
        return fail(1, "a new world has commands waiting or dropped");

    /* Nothing that is turned away leaves a mark on the world. */
    memcpy(&was, &w, sizeof w);
    for (i = 0; i < sizeof TURNED_AWAY / sizeof TURNED_AWAY[0]; i++) {
        if (hamlet_input(&w, TURNED_AWAY[i]) != -1)
            return fail_at(2, "a text that cannot be queued was", TURNED_AWAY[i]);
        if (memcmp(&w, &was, sizeof w) != 0)
            return fail_at(3, "a text turned away changed the world",
                           TURNED_AWAY[i]);
    }
    if (hamlet_input(&w, fill(big, CMD_MAX + 1, 'x')) != -1 ||
        hamlet_input(&w, fill(big, CMD_MAX + 45, 'x')) != -1)
        return fail(4, "a command of 256 bytes or more was queued");
    if (hamlet_input(NULL, "n") != -1 || hamlet_input(&w, NULL) != -1)
        return fail(5, "a NULL world or command was not turned away");
    if (memcmp(&w, &was, sizeof w) != 0)
        return fail(6, "an over-long or NULL command changed the world");

    /* What is taken is kept without the padding around it. */
    for (i = 0; i < sizeof TAKEN / sizeof TAKEN[0]; i++) {
        if (hamlet_input(&w, TAKEN[i][0]) != 0 || hamlet_input_queued(&w) != 1)
            return fail_at(8, "a good command was turned away", TAKEN[i][0]);
        (void)hamlet_input_tick(&w);
        if (strcmp(hamlet_input_last_frame(&w), TAKEN[i][1]) != 0)
            return fail_at(9, "a command was not kept as its trimmed text",
                           TAKEN[i][0]);
    }

    /* The longest command is CMD_MAX bytes, measured without padding. */
    if (hamlet_input(&w, fill(big, CMD_MAX, 'x')) != 0)
        return fail(10, "a command of 255 bytes was turned away");
    (void)hamlet_input_tick(&w);
    if (strcmp(hamlet_input_last_frame(&w), big) != 0)
        return fail(11, "a command of 255 bytes was not kept whole");
    n = (size_t)snprintf(padded, sizeof padded, "  \t%s \t ", big);
    if (n != CMD_MAX + 6 || hamlet_input(&w, padded) != 0)
        return fail(12, "255 bytes with padding around them were turned away");
    (void)hamlet_input_tick(&w);
    if (strcmp(hamlet_input_last_frame(&w), big) != 0)
        return fail(13, "the padding of a 255-byte command was kept");

    /* QMAX commands wait; the next is turned away and counted, and
     * only a command the queue would otherwise take counts. */
    for (k = 0; k < QMAX; k++) {
        if (hamlet_input(&w, "tick") != 0 || hamlet_input_queued(&w) != k + 1)
            return fail(14, "the queue did not take 32 commands one by one");
    }
    if (hamlet_input_dropped(&w) != 0)
        return fail(15, "a drop was counted before the queue was full");
    if (hamlet_input(&w, "tick") != -1)
        return fail(16, "the 33rd command was queued");
    if (hamlet_input_dropped(&w) != 1 || hamlet_input_queued(&w) != QMAX)
        return fail(17, "the 33rd command: want dropped 1 and 32 waiting");
    if (hamlet_input(&w, "n") != -1 || hamlet_input_dropped(&w) != 2)
        return fail(18, "the 34th command: want dropped 2");
    if (hamlet_input(&w, "") != -1 || hamlet_input(&w, "n;e") != -1 ||
        hamlet_input(&w, ".") != -1 || hamlet_input(&w, NULL) != -1 ||
        hamlet_input(&w, fill(big, CMD_MAX + 1, 'x')) != -1 ||
        hamlet_input_dropped(&w) != 2)
        return fail(19, "a text that cannot be queued was counted as dropped");

    /* The frame runs all 32, in one go, and the count of drops stays. */
    if (hamlet_input_tick(&w) != QMAX || hamlet_input_queued(&w) != 0)
        return fail(20, "a full frame did not run its 32 ticks");
    if (hamlet_input_dropped(&w) != 2)
        return fail(21, "a frame changed the count of drops");
    text = hamlet_input_last_frame(&w);
    for (k = 0; k < QMAX; k++) {
        if (strncmp(text + 5 * k, k < QMAX - 1 ? "tick;" : "tick", 5) != 0)
            return fail(22, "a full frame's text is not its 32 commands");
    }

    /* Clearing forgets what waits and nothing else. */
    if (offer(&w, "create|n|n") != 0 || hamlet_input_queued(&w) != 3)
        return fail(SETUP_FAILED, "three commands were not taken");
    hamlet_input_clear(&w);
    if (hamlet_input_queued(&w) != 0 || hamlet_input_dropped(&w) != 2)
        return fail(23, "clear left commands waiting or changed the drops");
    if (strncmp(hamlet_input_last_frame(&w), "tick;", 5) != 0)
        return fail(24, "clear changed the last frame's text");
    if (hamlet_input_tick(&w) != 1 || w.player != 0 ||
        strcmp(hamlet_input_last_frame(&w), ".") != 0)
        return fail(25, "a cleared command ran in the next frame");
    for (k = 0; k < QMAX; k++) {
        if (hamlet_input(&w, "tick") != 0)
            return fail(26, "a cleared queue did not take 32 again");
    }
    hamlet_input_clear(&w);

    /* The longest frame there can be: QMAX commands of CMD_MAX bytes.
     * Its text is FRAME_MAX bytes and holds every one of them. */
    for (k = 0; k < QMAX; k++) {
        if (hamlet_input(&w, long_tick(big, '1')) != 0)
            return fail(27, "32 commands of 255 bytes were not taken");
    }
    if (hamlet_input_tick(&w) != QMAX)
        return fail(28, "32 long `tick 1` commands did not run 32 ticks");
    text = hamlet_input_last_frame(&w);
    if (strlen(text) != FRAME_MAX)
        return fail(29, "the longest frame's text is not 8,191 bytes");
    for (k = 0; k < QMAX; k++) {
        if (memcmp(text + (size_t)k * HAMLET_LINE_CAP, big, CMD_MAX) != 0 ||
            text[(size_t)k * HAMLET_LINE_CAP + CMD_MAX] !=
                (k < QMAX - 1 ? ';' : '\0'))
            return fail(30, "the longest frame's text lost a command");
    }
    return 0;
}

/* --------------------------------------------------------------------------- */
/* worlds: one queue per world (Audit N62).                                     */
/* --------------------------------------------------------------------------- */

static int mode_worlds(void)
{
    static hamlet_world a, b, b_was;
    int k;

    if (hamlet_world_init(&a, 1) != 0 || hamlet_world_init(&b, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    memcpy(&b_was, &b, sizeof b);

    /* Audit's probe: a command for B must not cost A its own. */
    if (hamlet_input(&a, "create") != 0 || hamlet_input(&b, "tick 3") != 0)
        return fail(SETUP_FAILED, "a command was turned away");
    if (hamlet_input_queued(&a) != 1 || hamlet_input_queued(&b) != 1)
        return fail(1, "queueing on one world changed the other's queue");
    hamlet_input_clear(&b);
    if (hamlet_input_queued(&a) != 1)
        return fail(2, "clearing one world's queue cleared the other's");
    if (memcmp(&b, &b_was, sizeof b) != 0)
        return fail(3, "a cleared queue left a mark on its world");

    /* Fill A past the brim: B has room, no drops and no mark. */
    for (k = 1; k < QMAX; k++) {
        if (hamlet_input(&a, "tick") != 0)
            return fail(SETUP_FAILED, "A's queue did not fill");
    }
    if (hamlet_input(&a, "tick") != -1 || hamlet_input_dropped(&a) != 1)
        return fail(SETUP_FAILED, "A's queue did not overflow");
    if (hamlet_input_queued(&b) != 0 || hamlet_input_dropped(&b) != 0 ||
        memcmp(&b, &b_was, sizeof b) != 0)
        return fail(4, "A's commands or drops show in B");

    /* B's frame is idle and runs none of A's commands. */
    if (hamlet_input_tick(&b) != 1 || b.tick != 1 || b.player != 0 ||
        strcmp(hamlet_input_last_frame(&b), ".") != 0)
        return fail(5, "B's frame ran a command queued on A");
    if (hamlet_input_queued(&a) != QMAX || a.tick != 0 || a.player != 0 ||
        strcmp(hamlet_input_last_frame(&a), "") != 0)
        return fail(6, "B's frame touched A");

    /* A's frame runs A's: the create and 31 ticks. B stays put. */
    if (hamlet_input_tick(&a) != QMAX - 1 || a.player != 3 ||
        hamlet_input_refused(&a) != 0)
        return fail(7, "A's frame did not run A's commands");
    if (b.tick != 1 || b.player != 0 ||
        strcmp(hamlet_input_last_frame(&b), ".") != 0)
        return fail(8, "A's frame touched B");

    /* A frame's refusals are its own world's. */
    if (offer(&b, "n|dance") != 0 || hamlet_input_tick(&b) != 1 ||
        hamlet_input_refused(&b) != 2)
        return fail(9, "B's frame did not count its two refusals");
    if (hamlet_input_refused(&a) != 0 || hamlet_input_dropped(&b) != 0)
        return fail(10, "B's refusals show in A, or A's drops in B");

    /* And so are its drops: B's first is B's first, after A's. */
    for (k = 0; k < QMAX; k++) {
        if (hamlet_input(&b, "tick") != 0)
            return fail(SETUP_FAILED, "B's queue did not fill");
    }
    if (hamlet_input(&b, "tick") != -1 || hamlet_input_dropped(&b) != 1 ||
        hamlet_input_dropped(&a) != 1)
        return fail(11, "the count of drops is not each world's own");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* ticks: how far a frame moves the clock (Audit N61, C19, C21).                */
/* --------------------------------------------------------------------------- */

typedef struct {
    const char *cmds;           /* the frame, '|' between commands */
    int ticks;                  /* what the frame step returns */
    int refused;                /* commands it refused */
} frame_case;

/* With nobody possessed: a move is refused. */
static const frame_case UNPOSSESSED[] = {
    { "", 1, 0 },               /* idle */
    { "n", 1, 1 },              /* a refused move still ticks (N61) */
    { "tick abc", 1, 1 },
    { "tick 5", 5, 0 },         /* and gets no tick on top */
    { "tick", 1, 0 },
    { "tick 0", 1, 0 },         /* asks for none: the frame's own tick */
    { "tick 2|tick 3", 5, 0 },
    { "tick 601", 1, 1 },       /* over HAMLET_FRAME_TICKS_MAX */
    { "tick 10000000", 1, 1 },  /* the batch CLI's own bound */
    { "tick -1", 1, 1 },
    { "dance", 1, 1 },
    { "dance|tick 2", 2, 1 },
    { "quit", 1, 1 },
    { "look", 1, 1 },
    { "n extra", 1, 1 },
    { "look extra", 1, 1 },
    { "possess", 1, 1 },
    { "possess 9999", 1, 1 },
    { "possess 1", 1, 0 },      /* takes a tick of its own, like create */
};

/* After possess 1 the frame has a character to move; these start from
 * a world with none again. */
static const frame_case UNPOSSESSED_2[] = {
    { "n|dance|quit|look|tick abc", 1, 5 },
    { "", 1, 0 },               /* the count starts again each frame */
    { "n|create", 1, 1 },       /* the move is refused, then the create */
};

/* With the created character possessed. */
static const frame_case POSSESSED[] = {
    { "n", 1, 0 },              /* a move is one tick, not two (C19) */
    { "n|n", 2, 0 },            /* a frame is not always one tick */
    { "tick 5|n", 6, 0 },
    { "n|tick 5", 6, 0 },
    { "create", 1, 0 },
    { "create|create", 1, 0 },
    { "n|create", 1, 0 },
    { "quit|create", 1, 1 },    /* a quit does not end the frame */
    { "tick 600", 600, 0 },     /* HAMLET_FRAME_TICKS_MAX itself */
};

/* Run one frame and hold it to its case. 0, or the failure. */
static int frame_is(hamlet_world *w, const frame_case *c)
{
    char want[HAMLET_FRAME_CAP];
    long long t0 = w->tick;
    int got;

    if (offer(w, c->cmds) != 0)
        return fail_at(SETUP_FAILED, "a command was turned away", c->cmds);
    got = hamlet_input_tick(w);
    if (got != c->ticks || w->tick - t0 != c->ticks) {
        fprintf(stderr, "input_queue: frame [%s] returned %d and moved the "
                "clock %lld, want %d\n", c->cmds, got, w->tick - t0, c->ticks);
        return 1;
    }
    if (hamlet_input_refused(w) != c->refused) {
        fprintf(stderr, "input_queue: frame [%s] refused %d, want %d\n",
                c->cmds, hamlet_input_refused(w), c->refused);
        return 2;
    }
    if (hamlet_input_queued(w) != 0)
        return fail_at(3, "a frame left commands waiting", c->cmds);
    text_of(want, sizeof want, c->cmds);
    if (strcmp(hamlet_input_last_frame(w), want) != 0)
        return fail_at(4, "a frame's text is not its commands", c->cmds);
    return 0;
}

/* The character the frames move is not to die under the test. */
static void harden_player(hamlet_world *w)
{
    hamlet_actor *a = actor_of(w, w->player);

    if (a != NULL)
        a->hp = 1000000;
}

static int mode_ticks(void)
{
    static hamlet_world w;
    hamlet_actor *a;
    char line[HAMLET_LINE_CAP];
    size_t i;
    int rc, n, y;

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    for (i = 0; i < sizeof UNPOSSESSED / sizeof UNPOSSESSED[0]; i++) {
        if (w.player != 0)
            return fail(SETUP_FAILED, "a character is possessed too early");
        if ((rc = frame_is(&w, &UNPOSSESSED[i])) != 0)
            return rc;
    }
    if (w.player != 1)
        return fail(5, "a frame's possess 1 did not take character 1");
    if (hamlet_refused() != 1)
        return fail(13, "hamlet_refused is not 1 after refused frames");

    /* A fresh world for the rest: nobody possessed, one command made
     * to wait through plain ticks. hamlet_world_tick never applies
     * the queue; only a frame step does. */
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_input(&w, "create") != 0)
        return fail(SETUP_FAILED, "create was turned away");
    hamlet_world_tick(&w);
    hamlet_world_tick(&w);
    hamlet_world_tick(&w);
    if (w.tick != 3 || w.player != 0 || hamlet_input_queued(&w) != 1 ||
        strcmp(hamlet_input_last_frame(&w), "") != 0)
        return fail(6, "hamlet_world_tick applied or dropped a queued command");
    hamlet_input_clear(&w);

    for (i = 0; i < sizeof UNPOSSESSED_2 / sizeof UNPOSSESSED_2[0]; i++) {
        if (w.player != 0)
            return fail(SETUP_FAILED, "a character is possessed too early");
        if ((rc = frame_is(&w, &UNPOSSESSED_2[i])) != 0)
            return rc;
    }

    /* [n, create] made the character and possessed it, at the village
     * centre. Each n is one step north up the corridor. */
    a = actor_of(&w, w.player);
    if (a == NULL || a->x != HAMLET_CX || a->y != HAMLET_CY)
        return fail(7, "[n, create] did not create a character at the centre");
    for (i = 0; i < sizeof POSSESSED / sizeof POSSESSED[0]; i++) {
        harden_player(&w);
        a = actor_of(&w, w.player);
        if (a == NULL)
            return fail(SETUP_FAILED, "the possessed character is gone");
        y = a->y;
        n = count_alive(&w);
        if ((rc = frame_is(&w, &POSSESSED[i])) != 0)
            return rc;
        if (i == 0 && (actor_of(&w, w.player) != a || a->y != y - 1))
            return fail(8, "a frame of n did not move the character one step");
        if (i == 1 && (actor_of(&w, w.player) != a || a->y != y - 2))
            return fail(9, "a frame of [n, n] did not move it two steps");
        if (strcmp(POSSESSED[i].cmds, "quit|create") == 0 &&
            (actor_of(&w, w.player) == a || count_alive(&w) <= n))
            return fail(10, "the create after a quit did not run");
    }

    /* The batch CLI's command path keeps its own rules: tick's bound
     * is HAMLET_TICKS_MAX there, and quit stops the reading. */
    y = (int)w.tick;
    snprintf(line, sizeof line, "tick 601");
    if (hamlet_world_command(&w, line) != 1 || w.tick != y + 601)
        return fail(11, "tick 601 as a batch command did not run 601 ticks");
    snprintf(line, sizeof line, "quit");
    if (hamlet_world_command(&w, line) != 0)
        return fail(12, "quit as a batch command did not return 0");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* record: the text a frame leaves.                                             */
/* --------------------------------------------------------------------------- */

static int mode_record(void)
{
    static hamlet_world w, v, fresh;
    char big[HAMLET_LINE_CAP];
    const char *text;
    int k;

    if (hamlet_world_init(&w, 1) != 0 || hamlet_world_init(&fresh, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    text = hamlet_input_last_frame(&w);
    if (text == NULL || text[0] != '\0')
        return fail(1, "the text is not \"\" before the first frame");

    /* Queueing is not a frame: the text waits for the frame step, and
     * then holds every command of the frame, refused or not, in order. */
    if (offer(&w, "  create |n|dance") != 0 ||
        strcmp(hamlet_input_last_frame(&w), "") != 0)
        return fail(2, "queueing a command changed the frame text");
    (void)hamlet_input_tick(&w);
    if (strcmp(hamlet_input_last_frame(&w), "create;n;dance") != 0)
        return fail(3, "want the text create;n;dance");
    if (hamlet_input(&w, "e") != 0 ||
        strcmp(hamlet_input_last_frame(&w), "create;n;dance") != 0)
        return fail(4, "the text did not last until the next frame");
    hamlet_input_clear(&w);
    (void)hamlet_input_tick(&w);
    if (strcmp(hamlet_input_last_frame(&w), ".") != 0)
        return fail(5, "an idle frame's text is not \".\"");
    (void)hamlet_input(&w, "look");
    (void)hamlet_input_tick(&w);
    if (strcmp(hamlet_input_last_frame(&w), "look") != 0)
        return fail(6, "a refused command is not in the frame's text");

    /* The count of refusals lasts as the text does: queueing a command
     * and clearing the queue both leave it. */
    if (hamlet_input_refused(&w) != 1 || hamlet_input(&w, "n") != 0 ||
        hamlet_input_refused(&w) != 1)
        return fail(13, "queueing a command changed the last frame's refusals");
    hamlet_input_clear(&w);
    if (hamlet_input_refused(&w) != 1 ||
        strcmp(hamlet_input_last_frame(&w), "look") != 0)
        return fail(14, "clearing the queue changed the last frame's record");

    /* hamlet_world_init starts all of it again: a world that has had
     * frames, drops and a queue is, after init, a new world's bytes. */
    for (k = 0; k < QMAX + 1; k++)
        (void)hamlet_input(&w, "tick");
    if (hamlet_input_dropped(&w) != 1 || hamlet_input_queued(&w) != QMAX)
        return fail(SETUP_FAILED, "the queue did not overflow");
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_input_queued(&w) != 0 || hamlet_input_dropped(&w) != 0 ||
        hamlet_input_refused(&w) != 0 ||
        strcmp(hamlet_input_last_frame(&w), "") != 0)
        return fail(7, "init kept a queue, a count or a frame text");
    if (memcmp(&w, &fresh, sizeof w) != 0)
        return fail(8, "a world after init is not a new world's bytes");

    /* Worlds in the same state are the same bytes, whatever passed
     * through their queues. Both run one refused command and an idle
     * frame; one of them was first offered things it turned away, and
     * a long command that was cleared again. */
    if (hamlet_world_init(&v, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_input(&w, fill(big, CMD_MAX, 'z')) != 0 ||
        hamlet_input(&w, "create") != 0)
        return fail(SETUP_FAILED, "a command was turned away");
    hamlet_input_clear(&w);
    (void)hamlet_input(&w, "n;e");
    (void)hamlet_input(&w, "");
    if (offer(&w, "look|dance dance dance") != 0 || offer(&v, "quit|e") != 0)
        return fail(SETUP_FAILED, "a command was turned away");
    if (hamlet_input_tick(&w) != 1 || hamlet_input_tick(&v) != 1)
        return fail(SETUP_FAILED, "a frame of refused commands is not 1 tick");
    if (memcmp(&w, &v, sizeof w) == 0)
        return fail(SETUP_FAILED, "frames of different text left equal worlds");
    if (hamlet_input_tick(&w) != 1 || hamlet_input_tick(&v) != 1)
        return fail(SETUP_FAILED, "an idle frame is not 1 tick");
    if (memcmp(&w, &v, sizeof w) != 0)
        return fail(9, "an old command or frame text left bytes behind");

    /* A NULL world reads as an empty one and is never written. */
    hamlet_input_clear(NULL);
    text = hamlet_input_last_frame(NULL);
    if (text == NULL || text[0] != '\0' || hamlet_input_queued(NULL) != 0 ||
        hamlet_input_dropped(NULL) != 0 || hamlet_input_refused(NULL) != 0)
        return fail(10, "a NULL world does not read as empty");
    if (hamlet_input_tick(NULL) != -1 ||
        hamlet_input_replay_frame(NULL, ".") != -1 ||
        hamlet_input_replay_frame(&w, NULL) != -1)
        return fail(11, "a NULL world or line was not refused with -1");
    if (memcmp(&w, &v, sizeof w) != 0)
        return fail(12, "a NULL line changed the world");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* lines: what hamlet_input_replay_frame takes.                                 */
/* --------------------------------------------------------------------------- */

/* Lines that are not a frame. */
static const char *const BAD_LINES[] = {
    "n;;e", "n;", ";n", ";", ";;", "n; ;e", "create;",  /* an empty command */
    "n;.", ".;n", ".;.", ". ;n",                /* the idle mark as a command */
    "n\n", "\n", ".\n", "n\r", "n;e\r\n",       /* a line ending left on */
    "\r", ".\r", " \r ", "\r\n", ". \r",          /* and no padding either */
    "tick\t5", "n;a\001", "\377", "n;caf\303\251"   /* a byte out of range */
};

/* Lines that are frames: the ticks each runs on a new world, how many
 * commands it refuses, and the text it leaves. */
static const struct {
    const char *line;
    int ticks;
    int refused;
    const char *text;
} GOOD_LINES[] = {
    { "", 1, 0, "." },
    { ".", 1, 0, "." },
    { " ", 1, 0, "." }, { "\t \t", 1, 0, "." }, { " . ", 1, 0, "." },
    { "\t.", 1, 0, "." }, { ". ", 1, 0, "." },
    { "create", 1, 0, "create" },
    { "tick 5", 5, 0, "tick 5" },
    { "n;e", 1, 2, "n;e" },
    { "  n ;\te  ", 1, 2, "n;e" },              /* padding is not kept */
    { "create;n;tick 3;look", 4, 1, "create;n;tick 3;look" },
    { "..", 1, 1, ".." },                       /* a command, and unknown */
    { ". .", 1, 1, ". ." }
};

static int mode_lines(void)
{
    static hamlet_world w, was;
    static char line[HAMLET_FRAME_CAP + 64];
    char big[HAMLET_LINE_CAP + 8], want[HAMLET_LINE_CAP + 16];
    size_t i, n;
    int k, rc;

    /* The world has two drops to its name before any line is tried,
     * so a line that touched the count would show. */
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    for (k = 0; k < QMAX + 2; k++)
        (void)hamlet_input(&w, "tick");
    hamlet_input_clear(&w);
    if (hamlet_input_dropped(&w) != 2 || hamlet_input_queued(&w) != 0)
        return fail(SETUP_FAILED, "want two drops and an empty queue");
    (void)hamlet_input(&w, "create");
    (void)hamlet_input_tick(&w);

    /* A bad line: -1, nothing queued, no frame, the world untouched. */
    memcpy(&was, &w, sizeof w);
    for (i = 0; i < sizeof BAD_LINES / sizeof BAD_LINES[0]; i++) {
        if (hamlet_input_replay_frame(&w, BAD_LINES[i]) != -1)
            return fail_at(1, "a line that is not a frame was run", BAD_LINES[i]);
        if (memcmp(&w, &was, sizeof w) != 0)
            return fail_at(2, "a line turned away changed the world",
                           BAD_LINES[i]);
    }

    /* 32 commands are a frame; 33 are not, and are not drops either. */
    n = 0;
    for (k = 0; k < QMAX + 1; k++)
        n += (size_t)snprintf(line + n, sizeof line - n, "%sdance", k ? ";" : "");
    if (hamlet_input_replay_frame(&w, line) != -1 ||
        memcmp(&w, &was, sizeof w) != 0)
        return fail(3, "a line of 33 commands was run, queued or counted");
    line[n - 5] = '\0';
    if (hamlet_input_replay_frame(&w, line) != -1 ||
        memcmp(&w, &was, sizeof w) != 0)
        return fail(13, "32 commands and a trailing separator were run");
    line[n - 6] = '\0';
    if (hamlet_input_replay_frame(&w, line) != 1 ||
        hamlet_input_refused(&w) != QMAX || hamlet_input_dropped(&w) != 2 ||
        strcmp(hamlet_input_last_frame(&w), line) != 0)
        return fail(4, "a line of 32 commands was not run as one frame");

    /* A command in a line is measured as hamlet_input measures it,
     * without the padding around it. */
    fill(big, CMD_MAX, 'x');
    snprintf(line, sizeof line, " \t%s \t;n", big);
    snprintf(want, sizeof want, "%s;n", big);
    if (hamlet_input_replay_frame(&w, line) != 1 ||
        hamlet_input_refused(&w) != 1 ||
        strcmp(hamlet_input_last_frame(&w), want) != 0)
        return fail(14, "a padded 255-byte command in a line was not taken");

    /* A command of 256 bytes spoils its line; the longest line there
     * can be is a frame; one byte more is not, even if only padding. */
    memcpy(&was, &w, sizeof w);
    snprintf(line, sizeof line, "n;%s;e", fill(big, CMD_MAX + 1, 'x'));
    if (hamlet_input_replay_frame(&w, line) != -1 ||
        memcmp(&w, &was, sizeof w) != 0)
        return fail(5, "a line with a 256-byte command was run or queued");
    n = 0;
    for (k = 0; k < QMAX; k++)
        n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", k ? ";" : "",
                              long_tick(big, k % 2 ? '2' : '1'));
    if (n != FRAME_MAX)
        return fail(SETUP_FAILED, "the longest line is not 8,191 bytes");
    if (hamlet_input_replay_frame(&w, line) != QMAX + QMAX / 2 ||
        strcmp(hamlet_input_last_frame(&w), line) != 0)
        return fail(6, "the longest line was not run as it stands");
    memcpy(&was, &w, sizeof w);
    if (hamlet_input_replay_frame(&w, fill(line, FRAME_MAX + 1, ' ')) != -1 ||
        memcmp(&w, &was, sizeof w) != 0)
        return fail(7, "a line of 8,192 bytes was run");
    if (hamlet_input_replay_frame(&w, fill(line, FRAME_MAX, ' ')) != 1 ||
        strcmp(hamlet_input_last_frame(&w), ".") != 0)
        return fail(8, "8,191 bytes of padding are not an idle frame");

    /* With a command already waiting, a line is turned away and the
     * command is left to wait: one is enough, and so are two. */
    for (k = 1; k <= 2; k++) {
        if (hamlet_input(&w, "n") != 0 || hamlet_input_queued(&w) != k)
            return fail(SETUP_FAILED, "a command was turned away");
        memcpy(&was, &w, sizeof w);
        if (hamlet_input_replay_frame(&w, "tick 5") != -1 ||
            hamlet_input_replay_frame(&w, ".") != -1 ||
            hamlet_input_replay_frame(&w, "") != -1 ||
            hamlet_input_queued(&w) != k || memcmp(&w, &was, sizeof w) != 0)
            return fail(9, "a line was run on top of waiting commands");
    }
    hamlet_input_clear(&w);

    /* A good line: the frame's ticks come back, and the text it leaves
     * is the line without its padding. */
    for (i = 0; i < sizeof GOOD_LINES / sizeof GOOD_LINES[0]; i++) {
        if (hamlet_world_init(&w, 1) != 0)
            return fail(SETUP_FAILED, "init failed");
        rc = hamlet_input_replay_frame(&w, GOOD_LINES[i].line);
        if (rc != GOOD_LINES[i].ticks || w.tick != rc)
            return fail_at(10, "a line did not run its frame's ticks",
                           GOOD_LINES[i].line);
        if (hamlet_input_refused(&w) != GOOD_LINES[i].refused)
            return fail_at(11, "a line's frame refused the wrong number",
                           GOOD_LINES[i].line);
        if (strcmp(hamlet_input_last_frame(&w), GOOD_LINES[i].text) != 0 ||
            hamlet_input_queued(&w) != 0)
            return fail_at(12, "a line's frame did not leave its text",
                           GOOD_LINES[i].line);
    }
    return 0;
}

/* --------------------------------------------------------------------------- */
/* stopped: a stopped world.                                                    */
/* --------------------------------------------------------------------------- */

static hamlet_scene *scene_at(hamlet_world *w, int sx, int sy)
{
    int i;

    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used &&
            w->scenes[i].sx == sx && w->scenes[i].sy == sy)
            return &w->scenes[i];
    }
    return NULL;
}

/* Frames walk a created character east into scene (1,0). Then every
 * scene slot is made a transient (the village is renamed and the free
 * slots get stand-ins), so the step back west finds no slot for the
 * village and the world stops. 0 once the trap is set. */
static int trap_slot(hamlet_world *w)
{
    hamlet_scene *s;
    int i, n = 6;

    if (hamlet_world_init(w, 1) != 0 || hamlet_input(w, "create") != 0 ||
        hamlet_input_tick(w) != 1)
        return -1;
    for (i = 0; i < 6; i++) {
        harden_player(w);
        if (hamlet_input(w, "e") != 0 || hamlet_input_tick(w) != 1)
            return -1;
    }
    if (w->player == 0 || w->view_sx != 1 || w->view_sy != 0)
        return -1;
    s = scene_at(w, 0, 0);
    if (s == NULL)
        return -1;
    s->sx = 5;
    s->sy = 5;
    for (i = 0; i < HAMLET_MAX_SCENES; i++) {
        if (w->scenes[i].used)
            continue;
        memset(&w->scenes[i], 0, sizeof w->scenes[i]);
        w->scenes[i].used = 1;
        w->scenes[i].sx = n;
        w->scenes[i].sy = n;
        n++;
    }
    return hamlet_world_error(w, NULL) == 0 ? 0 : -1;
}

static int mode_stopped(void)
{
    static hamlet_world w, was;
    int nlog, alive;

    /* A stop that a reader finds: the view scene is not loaded. The
     * frame returns 0, applies nothing and empties the queue, and its
     * text still says what it was handed. */
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_input(&w, "dance") != 0 || hamlet_input_tick(&w) != 1 ||
        hamlet_input_refused(&w) != 1)
        return fail(SETUP_FAILED, "the frame before the stop did not refuse one");
    w.view_sx = 9;
    w.view_sy = 9;
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_VIEW)
        return fail(SETUP_FAILED, "the world did not stop");
    nlog = hamlet_log_len(&w);
    if (offer(&w, "create|dance|tick 5") != 0)
        return fail(SETUP_FAILED, "a stopped world's queue took no command");
    if (hamlet_input_tick(&w) != 0)
        return fail(1, "a frame on a stopped world did not return 0");
    if (w.tick != 1 || w.player != 0 || hamlet_log_len(&w) != nlog ||
        count_alive(&w) != 2)
        return fail(2, "a frame on a stopped world changed it");
    if (hamlet_input_queued(&w) != 0 || hamlet_input_refused(&w) != 0)
        return fail(3, "a stopped frame left commands waiting or read them");
    if (strcmp(hamlet_input_last_frame(&w), "create;dance;tick 5") != 0)
        return fail(4, "a stopped frame's text is not what it was handed");
    if (hamlet_input_tick(&w) != 0 ||
        strcmp(hamlet_input_last_frame(&w), ".") != 0)
        return fail(5, "an idle frame on a stopped world: want 0 and \".\"");

    /* A line for a stopped world is still a frame: 0, not -1, idle or
     * not; and a bad line is still -1. */
    if (hamlet_input_replay_frame(&w, "create;n") != 0 || w.player != 0 ||
        strcmp(hamlet_input_last_frame(&w), "create;n") != 0)
        return fail(6, "a line on a stopped world: want 0 and its text");
    if (hamlet_input_replay_frame(&w, ".") != 0 ||
        hamlet_input_replay_frame(&w, "") != 0 ||
        strcmp(hamlet_input_last_frame(&w), ".") != 0)
        return fail(16, "an idle line on a stopped world: want 0 and \".\"");
    if (hamlet_input_replay_frame(&w, "n;;e") != -1)
        return fail(7, "a bad line on a stopped world was not refused");

    /* The stop is looked for at each frame: with the view back, the
     * next frame runs. */
    w.view_sx = 0;
    w.view_sy = 0;
    if (offer(&w, "create") != 0 || hamlet_input_tick(&w) != 1 ||
        w.player == 0 || w.tick != 2)
        return fail(8, "a world that is sound again did not run its frame");

    /* A stored stop is the same. */
    w.err = HAMLET_ERR_EVICT;
    if (offer(&w, "tick 3") != 0 || hamlet_input_tick(&w) != 0 || w.tick != 2 ||
        hamlet_input_queued(&w) != 0)
        return fail(9, "a frame on a world with a stored error ran");

    /* A command that stops the world ends its frame: what came before
     * it counts, and what comes after is dropped unread. `dance` would
     * be refused if it were read, and `tick 2` would count. */
    if (trap_slot(&w) != 0)
        return fail(SETUP_FAILED, "the scene-slot trap could not be set");
    alive = count_alive(&w);
    if (offer(&w, "tick 3|w|dance|create|tick 2") != 0)
        return fail(SETUP_FAILED, "a command was turned away");
    if (hamlet_input_tick(&w) != 3)
        return fail(10, "a frame that stops after `tick 3`: want 3");
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_SCENE_SLOT)
        return fail(SETUP_FAILED, "the step west did not stop the world");
    if (hamlet_input_refused(&w) != 0 || count_alive(&w) != alive ||
        hamlet_input_queued(&w) != 0)
        return fail(11, "commands after the stop were read or kept");
    if (strcmp(hamlet_input_last_frame(&w), "tick 3;w;dance;create;tick 2") != 0)
        return fail(12, "the stopping frame's text is not what it was handed");
    memcpy(&was, &w, sizeof w);
    if (hamlet_input_tick(&w) != 0)
        return fail(13, "the frame after the stop did not return 0");
    was.in_frame[0] = '.';
    memset(was.in_frame + 1, 0, sizeof was.in_frame - 1);
    if (memcmp(&w, &was, sizeof w) != 0)
        return fail(14, "the frame after the stop changed more than its text");

    /* The stop first, with no tick before it: the frame comes to 0. */
    if (trap_slot(&w) != 0)
        return fail(SETUP_FAILED, "the scene-slot trap could not be set");
    if (offer(&w, "w|tick 3") != 0 || hamlet_input_tick(&w) != 0 ||
        hamlet_world_error(&w, NULL) != HAMLET_ERR_SCENE_SLOT)
        return fail(15, "a frame that stops at its first command: want 0");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* batch: the command path beside the frames.                                   */
/* --------------------------------------------------------------------------- */

/* A frame bounds `tick N` at HAMLET_FRAME_TICKS_MAX. The batch command
 * keeps its own bound, HAMLET_TICKS_MAX: that many is taken and one
 * more is refused. The world is stopped first, so that ten million
 * ticks cost nothing (a stopped world still reads and checks its
 * commands), and nothing has been refused in this process before. */
static int mode_batch(void)
{
    static hamlet_world w;
    char line[HAMLET_LINE_CAP];

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    w.view_sx = 9;
    w.view_sy = 9;
    if (hamlet_world_error(&w, NULL) != HAMLET_ERR_VIEW || hamlet_refused() != 0)
        return fail(SETUP_FAILED, "the world did not stop, or something "
                    "was refused already");
    snprintf(line, sizeof line, "tick %d", HAMLET_FRAME_TICKS_MAX + 1);
    if (hamlet_world_command(&w, line) != 1 || hamlet_refused() != 0)
        return fail(1, "tick 601 was refused as a batch command");
    snprintf(line, sizeof line, "tick 10000000");
    if (hamlet_world_command(&w, line) != 1 || hamlet_refused() != 0)
        return fail(2, "tick 10000000 was refused as a batch command");
    snprintf(line, sizeof line, "tick 10000001");
    if (hamlet_world_command(&w, line) != 1 || hamlet_refused() != 1)
        return fail(3, "tick 10000001 was taken as a batch command");
    if (w.tick != 0)
        return fail(SETUP_FAILED, "a stopped world ticked");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* view: the display clock and the queue.                                       */
/* --------------------------------------------------------------------------- */

/* Request 03 is for a world driven directly. A view runs its world
 * with hamlet_world_tick, which never applies the queue, and begins a
 * new world at every cycle. This pins that, so the request that gives
 * the display a frame step changes it knowingly. */
static int mode_view(void)
{
    static hamlet_view v;
    int k;

    hamlet_view_open(&v, 1);
    hamlet_view_seek(&v, 10);
    if (!v.ready || v.cycle != 1 || v.w.tick != 10)
        return fail(SETUP_FAILED, "the view did not open");
    for (k = 0; k < QMAX; k++) {
        if (hamlet_input(&v.w, "create") != 0)
            return fail(SETUP_FAILED, "the view's world took no command");
    }
    if (hamlet_input(&v.w, "create") != -1)
        return fail(SETUP_FAILED, "the queue did not overflow");
    hamlet_view_seek(&v, 60);
    if (v.w.tick != 60 || v.w.player != 0 ||
        hamlet_input_queued(&v.w) != QMAX || hamlet_input_dropped(&v.w) != 1 ||
        strcmp(hamlet_input_last_frame(&v.w), "") != 0)
        return fail(1, "the display clock applied or dropped the queue");
    hamlet_view_seek(&v, HAMLET_CYCLE_TICKS + 5);
    if (v.cycle != 2 || v.w.tick != 5)
        return fail(SETUP_FAILED, "the view did not begin cycle 2");
    if (hamlet_input_queued(&v.w) != 0 || hamlet_input_dropped(&v.w) != 0 ||
        v.w.player != 0)
        return fail(2, "a new cycle's world kept the old world's queue");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* replay: the law.                                                             */
/* --------------------------------------------------------------------------- */

/* Test data only: a small generator of its own, so that a session is
 * the same on every machine. It is not the sim's. */
static unsigned draw(uint32_t *s, unsigned n)
{
    *s = *s * 1664525u + 1013904223u;
    return (unsigned)((*s >> 8) % n);
}

static const char *const DIRS[4] = { "e", "w", "n", "s" };
static const char *const LONG_DIRS[4] = { "east", "west", "north", "south" };

typedef struct {
    uint32_t rng;
    int heading;                /* index into DIRS */
} script;

typedef char frame_cmds[QMAX][HAMLET_LINE_CAP];

/* One command of the general mix: mostly steps along a heading that
 * turns now and then, with waits, creates, possessions, padding, and
 * everything a frame refuses. */
static void pick(script *sc, char *out)
{
    unsigned r = draw(&sc->rng, 100);

    if (r < 46) {
        if (draw(&sc->rng, 10) == 0)
            sc->heading = (int)draw(&sc->rng, 4);
        snprintf(out, HAMLET_LINE_CAP, "%s", DIRS[sc->heading]);
    } else if (r < 51) {
        snprintf(out, HAMLET_LINE_CAP, "%s", DIRS[draw(&sc->rng, 4)]);
    } else if (r < 56) {
        snprintf(out, HAMLET_LINE_CAP, "%s", LONG_DIRS[draw(&sc->rng, 4)]);
    } else if (r < 64) {
        snprintf(out, HAMLET_LINE_CAP, "tick");
    } else if (r < 68) {
        snprintf(out, HAMLET_LINE_CAP, "tick 3");
    } else if (r < 70) {
        snprintf(out, HAMLET_LINE_CAP, "tick 12");
    } else if (r < 73) {
        snprintf(out, HAMLET_LINE_CAP, "create");
    } else if (r < 80) {
        snprintf(out, HAMLET_LINE_CAP, "possess %u", 1 + draw(&sc->rng, 14));
    } else if (r < 84) {
        snprintf(out, HAMLET_LINE_CAP, "  %s\t", DIRS[draw(&sc->rng, 4)]);
    } else if (r < 86) {
        snprintf(out, HAMLET_LINE_CAP, "look");
    } else if (r < 88) {
        snprintf(out, HAMLET_LINE_CAP, "quit");
    } else if (r < 90) {
        snprintf(out, HAMLET_LINE_CAP, "dance");
    } else if (r < 92) {
        snprintf(out, HAMLET_LINE_CAP, "tick abc");
    } else if (r < 94) {
        snprintf(out, HAMLET_LINE_CAP, "tick 601");
    } else if (r < 96) {
        snprintf(out, HAMLET_LINE_CAP, "e extra");
    } else if (r < 98) {
        snprintf(out, HAMLET_LINE_CAP, "possess");
    } else {
        snprintf(out, HAMLET_LINE_CAP, "tick 0");
    }
}

/* The commands of frame f of a seed's session; returns how many. The
 * first frames have nobody to move. Frame CREATE_AT creates. An even
 * seed then walks one way until WALK_END, far enough to load four
 * scenes and evict one; an odd seed stays with the general mix. Two
 * frames are full: QMAX of the longest command, and QMAX short ones. */
static int script_frame(script *sc, int seed, int f, frame_cmds cmds)
{
    const char *step = DIRS[(seed / 2) % 4];
    unsigned r;
    int n = 0, k;

    if (f == CREATE_AT) {
        snprintf(cmds[n++], HAMLET_LINE_CAP, "create");
        return n;
    }
    if (f == FULL_AT) {
        for (k = 0; k < QMAX; k++)
            long_tick(cmds[n++], k % 3 == 0 ? '2' : '1');
        return n;
    }
    if (f == BURST_AT) {
        for (k = 0; k < QMAX; k++)
            pick(sc, cmds[n++]);
        return n;
    }
    r = draw(&sc->rng, 100);
    if (seed % 2 == 0 && f > CREATE_AT && f <= WALK_END) {
        if (r < 20)
            return 0;
        snprintf(cmds[n++], HAMLET_LINE_CAP, "%s", step);
        if (r >= 65)
            snprintf(cmds[n++], HAMLET_LINE_CAP, "%s", step);
        if (r >= 90) {
            snprintf(cmds[n++], HAMLET_LINE_CAP, "tick");
            snprintf(cmds[n++], HAMLET_LINE_CAP, "%s", step);
        }
        return n;
    }
    if (r < 35)
        return 0;
    if (r < 75)
        k = 1;
    else if (r < 96)
        k = 2 + (int)draw(&sc->rng, 4);
    else
        k = 6 + (int)draw(&sc->rng, 20);
    while (n < k)
        pick(sc, cmds[n++]);
    return n;
}

/* What a live session was, frame by frame, and what it met. */
typedef struct {
    int ret[FRAMES];            /* hamlet_input_tick's return */
    int refused[FRAMES];
    long long tick[FRAMES];     /* the world's tick after the frame */
    int idle, single, multi, full;      /* frames by size */
    int refusing, long_frames, away;    /* frames that refused; that ran
                                           more than one tick; that ended
                                           outside the village */
    long long refused_all;
    long long events[HAMLET_NVERB];
} session;

static char g_log[FRAMES][HAMLET_FRAME_CAP];    /* a session's frame texts */

/* Count the events logged since the last look, by verb. A long frame
 * can outrun the ring; then the count is short, which is fine for a
 * check that something happened at all. */
static void count_events(const hamlet_world *w, long long *next, session *s)
{
    long long first = hamlet_log_seq_first(w);
    int len = hamlet_log_len(w), i;
    hamlet_log_event e;

    if (first > *next)
        *next = first;
    for (i = (int)(*next - first); i < len; i++) {
        if (hamlet_log_event_at(w, i, &e) == 0 && e.verb >= 0 &&
            e.verb < HAMLET_NVERB)
            s->events[e.verb]++;
    }
    *next = first + len;
}

/* Run a seed's session live on w, through hamlet_input and the frame
 * step alone, keeping each frame's text in g_log. Between frames the
 * queue is also offered things it turns away and things that are
 * cleared again: none of that is in the texts, and none of it may
 * show in the world. 0, or the failure. */
static int run_live(hamlet_world *w, int seed, session *s)
{
    static frame_cmds cmds;
    char junk[HAMLET_LINE_CAP];
    script sc;
    long long next = 0;
    int f, n, k;

    memset(s, 0, sizeof *s);
    sc.rng = (uint32_t)seed * 2654435761u + 12345u;
    sc.heading = seed % 4;
    if (hamlet_world_init(w, seed) != 0)
        return fail(SETUP_FAILED, "init failed");
    for (f = 0; f < FRAMES; f++) {
        if (draw(&sc.rng, 5) == 0) {
            if (hamlet_input(w, fill(junk, 1 + draw(&sc.rng, CMD_MAX), 'j')) != 0 ||
                hamlet_input(w, "create") != 0)
                return fail(SETUP_FAILED, "the session's junk was turned away");
            hamlet_input_clear(w);
        }
        if (hamlet_input(w, "n;e") != -1 || hamlet_input(w, ".") != -1 ||
            hamlet_input(w, " ") != -1 || hamlet_input(w, "n\n") != -1)
            return fail(SETUP_FAILED, "the session's bad text was queued");
        n = script_frame(&sc, seed, f, cmds);
        for (k = 0; k < n; k++) {
            if (hamlet_input(w, cmds[k]) != 0)
                return fail_at(SETUP_FAILED, "the session's command was "
                               "turned away", cmds[k]);
        }
        s->ret[f] = hamlet_input_tick(w);
        s->refused[f] = hamlet_input_refused(w);
        s->tick[f] = w->tick;
        snprintf(g_log[f], sizeof g_log[f], "%s", hamlet_input_last_frame(w));
        if (s->ret[f] < 1 || hamlet_world_error(w, NULL) != 0)
            return fail(SETUP_FAILED, "the session's world stopped");
        if (hamlet_input_dropped(w) != 0)
            return fail(SETUP_FAILED, "the session overflowed the queue");
        if (n == 0)
            s->idle++;
        else if (n == 1)
            s->single++;
        else if (n == QMAX)
            s->full++;
        else
            s->multi++;
        s->refusing += s->refused[f] > 0;
        s->refused_all += s->refused[f];
        s->long_frames += s->ret[f] > 1;
        s->away += w->view_sx != 0 || w->view_sy != 0;
        count_events(w, &next, s);
    }
    return 0;
}

static int dump_to(const hamlet_world *w, const char *path)
{
    FILE *fp = fopen(path, "w");

    if (fp == NULL)
        return -1;
    hamlet_world_dump(w, fp);
    return fclose(fp) == 0 ? 0 : -1;
}

/* 1 if the two files hold the same bytes, and some. */
static int same_file(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int ca = 0, cb = 0, same = 0;
    long n = 0;

    if (fa != NULL && fb != NULL) {
        do {
            ca = getc(fa);
            cb = getc(fb);
            n++;
        } while (ca == cb && ca != EOF);
        same = ca == cb && n > 1;
    }
    if (fa != NULL)
        fclose(fa);
    if (fb != NULL)
        fclose(fb);
    return same;
}

static int mode_replay(const char *dir)
{
    static hamlet_world live, rec;
    static session s, all;
    char pa[1024], pb[1024];
    int seed, f, rc, v;

    if (dir == NULL)
        return fail(BAD_MODE, "usage: input_queue replay DIR");
    if (snprintf(pa, sizeof pa, "%s/iq.live.dump", dir) >= (int)sizeof pa ||
        snprintf(pb, sizeof pb, "%s/iq.replay.dump", dir) >= (int)sizeof pb)
        return fail(SETUP_FAILED, "the scratch path is too long");
    memset(&all, 0, sizeof all);
    for (seed = 1; seed <= SEEDS; seed++) {
        if ((rc = run_live(&live, seed, &s)) != 0)
            return rc;

        /* A fresh world, handed nothing but the texts. Frame by frame
         * it returns what the live frame returned, stands at the same
         * tick, refuses as many, and leaves the text it was given. */
        if (hamlet_world_init(&rec, seed) != 0)
            return fail(SETUP_FAILED, "init failed");
        for (f = 0; f < FRAMES; f++) {
            rc = hamlet_input_replay_frame(&rec, g_log[f]);
            if (rc != s.ret[f] || rec.tick != s.tick[f] ||
                hamlet_input_refused(&rec) != s.refused[f] ||
                strcmp(hamlet_input_last_frame(&rec), g_log[f]) != 0) {
                fprintf(stderr, "input_queue: seed %d frame %d [%.60s]: "
                        "replay returned %d at tick %lld refusing %d, live "
                        "%d at %lld refusing %d\n", seed, f, g_log[f], rc,
                        rec.tick, hamlet_input_refused(&rec), s.ret[f],
                        s.tick[f], s.refused[f]);
                return 1;
            }
        }
        if (dump_to(&live, pa) != 0 || dump_to(&rec, pb) != 0)
            return fail(SETUP_FAILED, "a dump could not be written");
        if (!same_file(pa, pb)) {
            fprintf(stderr, "input_queue: seed %d: the replay's dump differs\n",
                    seed);
            return 2;
        }
        if (memcmp(&live, &rec, sizeof live) != 0) {
            fprintf(stderr, "input_queue: seed %d: the replay's world is not "
                    "the live world's bytes\n", seed);
            return 3;
        }
        all.idle += s.idle;
        all.single += s.single;
        all.multi += s.multi;
        all.full += s.full;
        all.refusing += s.refusing;
        all.long_frames += s.long_frames;
        all.away += s.away;
        for (v = 0; v < HAMLET_NVERB; v++)
            all.events[v] += s.events[v];
    }

    /* The sessions have to have been worth replaying. */
    if (all.idle < SEEDS || all.single < SEEDS || all.multi < SEEDS ||
        all.full != 2 * SEEDS || all.refusing < SEEDS ||
        all.long_frames < SEEDS || all.away < SEEDS)
        return fail(4, "the sessions lack a kind of frame");
    for (v = 0; v < HAMLET_NVERB; v++) {
        if (all.events[v] == 0)
            return fail_at(5, "the sessions never logged a verb",
                           hamlet_log_verb_name(v));
    }
    if (all.events[HAMLET_VERB_CREATE] < SEEDS)
        return fail(5, "a session has no create");

    /* What a replay cannot give back: the count of drops. A frame
     * offered 40 commands keeps 32; the replay is handed those, ends
     * in the same dump, and differs in that one number. */
    if (hamlet_world_init(&live, 3) != 0 || hamlet_world_init(&rec, 3) != 0)
        return fail(SETUP_FAILED, "init failed");
    for (f = 0; f < QMAX + 8; f++)
        (void)hamlet_input(&live, f == 0 ? "create" : f % 2 ? "e" : "tick 2");
    if (hamlet_input_dropped(&live) != 8)
        return fail(SETUP_FAILED, "want 8 drops");
    rc = hamlet_input_tick(&live);
    if (hamlet_input_replay_frame(&rec, hamlet_input_last_frame(&live)) != rc)
        return fail(6, "the replay of an overflowed frame ran other ticks");
    if (dump_to(&live, pa) != 0 || dump_to(&rec, pb) != 0)
        return fail(SETUP_FAILED, "a dump could not be written");
    if (!same_file(pa, pb))
        return fail(7, "the replay of an overflowed frame: the dump differs");
    if (hamlet_input_dropped(&rec) != 0 || memcmp(&live, &rec, sizeof live) == 0)
        return fail(8, "a replay reproduced the count of drops");
    live.in_dropped = 0;
    if (memcmp(&live, &rec, sizeof live) != 0)
        return fail(9, "an overflowed frame's replay differs in more than "
                    "the count of drops");
    return 0;
}

/* Write the session's texts to path, one a line, each ended by eol. */
static int log_to(const char *path, const char *eol)
{
    FILE *fp = fopen(path, "wb");
    int f;

    if (fp == NULL)
        return -1;
    for (f = 0; f < FRAMES; f++)
        fprintf(fp, "%s%s", g_log[f], eol);
    return fclose(fp) == 0 ? 0 : -1;
}

/* emit: a seed's session as a log file and a dump file, for the sheet
 * to run through the CLI. stdout gets the numbers the sheet needs. */
static int mode_emit(const char *seed_arg, const char *log_path,
                     const char *dump_path)
{
    static hamlet_world live;
    static session s;
    char crlf[1024];
    long long seed;
    int rc;

    if (seed_arg == NULL || log_path == NULL || dump_path == NULL ||
        !hamlet_parse_u(seed_arg, 1000, &seed, 0) ||
        snprintf(crlf, sizeof crlf, "%s.crlf", log_path) >= (int)sizeof crlf)
        return fail(BAD_MODE, "usage: input_queue emit SEED LOG DUMP");
    if ((rc = run_live(&live, (int)seed, &s)) != 0)
        return rc;
    if (log_to(log_path, "\n") != 0 || log_to(crlf, "\r\n") != 0 ||
        dump_to(&live, dump_path) != 0)
        return fail(SETUP_FAILED, "the log or the dump could not be written");
    printf("frames %d\nrefused %lld\ntick %lld\n", FRAMES, s.refused_all,
           live.tick);
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "bounds") == 0)
        return mode_bounds();
    if (strcmp(mode, "worlds") == 0)
        return mode_worlds();
    if (strcmp(mode, "ticks") == 0)
        return mode_ticks();
    if (strcmp(mode, "record") == 0)
        return mode_record();
    if (strcmp(mode, "lines") == 0)
        return mode_lines();
    if (strcmp(mode, "stopped") == 0)
        return mode_stopped();
    if (strcmp(mode, "view") == 0)
        return mode_view();
    if (strcmp(mode, "batch") == 0)
        return mode_batch();
    if (strcmp(mode, "replay") == 0)
        return mode_replay(argc > 2 ? argv[2] : NULL);
    if (strcmp(mode, "emit") == 0)
        return mode_emit(argc > 2 ? argv[2] : NULL, argc > 3 ? argv[3] : NULL,
                         argc > 4 ? argv[4] : NULL);
    return fail(BAD_MODE, "usage: input_queue bounds|worlds|ticks|record|"
                "lines|stopped|view|batch|replay DIR|emit SEED LOG DUMP");
}
