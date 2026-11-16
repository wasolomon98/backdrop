/*
 * test/log_events.c -- request 02: every log event has a structured
 * record beside its raw line. Compiled by test.sh; not part of the
 * hamlet binary.
 *
 * It stands where a reader of the log stands: it uses the public
 * headers and the public fields of the world, and nothing else. One
 * law per mode:
 *   fields   each record agrees with the actors it names, checked
 *            against a copy of the actor table taken before the tick
 *   known    a hand-worked board gives exactly the records worked out
 *            by hand, and the accessors behave at their edges
 *   resume   a reader that remembers a seq takes every event once, in
 *            order, and can tell when the ring dropped some
 *   follow   the same reader on a hamlet_view, across cycle rerolls
 *   wording  the display words each verb as it always did, from the
 *            record's fields and not from its raw line
 */

/* Standard Headers */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Local Headers */
#include "cage.h"
#include "hamlet_view.h"
#include "hamlet_world.h"

enum {
    SETUP_FAILED = 90,          /* the test could not get started */
    BAD_MODE = 91,
    SEEDS = 20,                 /* request 02, criterion 2 */
    TICKS = 2000,
    WALK = 39,                  /* steps that cross four scenes */
    LEAD = 25,                  /* ticks before one of the walks */
    RESUME_TICKS = 3000,        /* criterion 4 */
    LOOK_EVERY = 300,
    FOLLOW_TICKS = 2500,        /* four display cycles and a part */
    FOLLOW_BACK = 50,           /* ticks the follower is sought back */
    ALL_CAP = 8192,             /* events one resume run may log */
    NO_SUCH_KIND = 9999
};

typedef hamlet_log_event event;

static int fail(int code, const char *what)
{
    fprintf(stderr, "log_events: %s\n", what);
    return code;
}

/* Say which record broke which law. Always 1, the harness's exit. */
static int broke(const event *e, const char *law)
{
    fprintf(stderr, "log_events: %s\n", law);
    fprintf(stderr, "  seq %lld tick %lld verb %d subj %d obj %d factions "
            "%d %d kinds %d %d scene %d %d tile %d %d raw '%.95s'\n",
            e->seq, e->tick, e->verb, e->subj, e->obj, e->subj_faction,
            e->obj_faction, e->subj_kind, e->obj_kind, e->sx, e->sy,
            e->x, e->y, e->raw);
    return 1;
}

/* Commands are parsed in place, so each one needs its own buffer. */
static void cmd(hamlet_world *w, const char *text)
{
    char line[HAMLET_LINE_CAP];

    snprintf(line, sizeof line, "%s", text);
    (void)hamlet_world_command(w, line);
}

/* --------------------------------------------------------------------------- */
/* The reader.                                                                  */
/* --------------------------------------------------------------------------- */

/* A reader of the log, as hamlet_world.h describes one: all it keeps
 * is the seq it expects next. */
typedef struct {
    long long next;
} reader;

/* Take the events the reader has not seen into out (room for
 * HAMLET_MAX_LOG), oldest first. Returns how many, or -1 if the ring
 * refused an entry it said it had. *missed is the number the ring
 * dropped before the reader came back for them. */
static int take_new(const hamlet_world *w, reader *r, event *out,
                    long long *missed)
{
    long long first = hamlet_log_seq_first(w);
    int len = hamlet_log_len(w), i, n = 0;

    *missed = 0;
    if (first + len < r->next)          /* the world began again */
        r->next = 0;
    if (first > r->next) {
        *missed = first - r->next;
        r->next = first;
    }
    for (i = (int)(r->next - first); i < len; i++) {
        if (hamlet_log_event_at(w, i, &out[n]) != 0)
            return -1;
        n++;
    }
    r->next = first + len;
    return n;
}

static int same_event(const event *a, const event *b)
{
    return a->tick == b->tick && a->seq == b->seq && a->verb == b->verb &&
           a->subj == b->subj && a->obj == b->obj &&
           a->subj_faction == b->subj_faction &&
           a->obj_faction == b->obj_faction &&
           a->subj_kind == b->subj_kind && a->obj_kind == b->obj_kind &&
           a->sx == b->sx && a->sy == b->sy && a->x == b->x && a->y == b->y &&
           strcmp(a->raw, b->raw) == 0;
}

/* --------------------------------------------------------------------------- */
/* fields: the snapshot law.                                                    */
/* --------------------------------------------------------------------------- */

/* A copy of the actor table. */
typedef struct {
    hamlet_actor a[HAMLET_MAX_ACTORS];
    int next_id;
} census;

static void take_census(const hamlet_world *w, census *c)
{
    memcpy(c->a, w->actors, sizeof c->a);
    c->next_id = w->next_id;
}

static const hamlet_actor *living(const census *c, int id)
{
    int i;

    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (c->a[i].alive && c->a[i].id == id)
            return &c->a[i];
    }
    return NULL;
}

typedef struct {
    int sx;
    int sy;
    int x;
    int y;
} place;

static place place_of_actor(const hamlet_actor *a)
{
    place p;

    p.sx = a->sx;
    p.sy = a->sy;
    p.x = a->x;
    p.y = a->y;
    return p;
}

static place place_of_event(const event *e)
{
    place p;

    p.sx = e->sx;
    p.sy = e->sy;
    p.x = e->x;
    p.y = e->y;
    return p;
}

/* Steps between two tiles of one scene; 99 across scenes. */
static int steps(place a, place b)
{
    int dx = a.x - b.x, dy = a.y - b.y;

    if (a.sx != b.sx || a.sy != b.sy)
        return 99;
    return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
}

/* Where actor id stood when the tick was over: its place in the table
 * taken after the tick or, if it died in the tick, the place its die
 * record gives (a spawn may already have taken the slot). 0, or -1 if
 * it is gone with no die record. */
static int place_after(const census *post, const event *ev, int n, int id,
                       place *out)
{
    const hamlet_actor *a = living(post, id);
    int k;

    if (a != NULL) {
        *out = place_of_actor(a);
        return 0;
    }
    for (k = 0; k < n; k++) {
        if (ev[k].verb == HAMLET_VERB_DIE && ev[k].subj == id) {
            *out = place_of_event(&ev[k]);
            return 0;
        }
    }
    return -1;
}

/* 1 if a fight among ev[0..upto) names id on either side. */
static int fought(const event *ev, int upto, int id)
{
    int k;

    for (k = 0; k < upto; k++) {
        if (ev[k].verb == HAMLET_VERB_FIGHT &&
            (ev[k].subj == id || ev[k].obj == id))
            return 1;
    }
    return 0;
}

/* 1 if any event among ev[from..n) names id on either side. */
static int named(const event *ev, int from, int n, int id)
{
    int k;

    for (k = from; k < n; k++) {
        if (ev[k].subj == id || ev[k].obj == id)
            return 1;
    }
    return 0;
}

/* What the raw line of an event must be. The nine formats of the
 * string log are written out again here, so that the library's
 * renderer is not its own witness. */
static void expect_raw(const event *e, char *out, size_t cap)
{
    switch (e->verb) {
    case HAMLET_VERB_SPAWN:
        snprintf(out, cap, "spawn %d %d %d %d",
                 e->subj, e->subj_faction, e->x, e->y);
        break;
    case HAMLET_VERB_CREATE:
        snprintf(out, cap, "create %d", e->subj);
        break;
    case HAMLET_VERB_FIGHT:
        snprintf(out, cap, "fight %d %d", e->subj, e->obj);
        break;
    case HAMLET_VERB_DIE:
        snprintf(out, cap, "die %d", e->subj);
        break;
    case HAMLET_VERB_GROW:
        snprintf(out, cap, "grow %d", e->subj);
        break;
    case HAMLET_VERB_EVICT:
        snprintf(out, cap, "evict %d %d", e->sx, e->sy);
        break;
    case HAMLET_VERB_EAT:
        snprintf(out, cap, "eat %d", e->subj);
        break;
    case HAMLET_VERB_SLEEP:
        snprintf(out, cap, "sleep %d", e->subj);
        break;
    case HAMLET_VERB_FLEE:
        snprintf(out, cap, "flee %d", e->subj);
        break;
    default:
        snprintf(out, cap, "(no verb %d)", e->verb);
        break;
    }
}

/* What holds for any record, whatever made it: its raw line is the
 * old line for its fields and is what hamlet_log_entry returns, the
 * slot holds nothing of the event it held before, and a field with
 * nothing to say holds its "none" value. 0 or 1. */
static int sound(const hamlet_world *w, const event *e)
{
    char want[HAMLET_LOG_LEN];
    const char *entry;
    size_t i, len;

    if (e->verb < 0 || e->verb >= HAMLET_NVERB)
        return broke(e, "a verb outside the table");
    expect_raw(e, want, sizeof want);
    if (strcmp(e->raw, want) != 0)
        return broke(e, "raw is not the old log line for these fields");
    entry = hamlet_log_entry(w, (int)(e->seq - hamlet_log_seq_first(w)));
    if (entry == NULL || strcmp(entry, e->raw) != 0)
        return broke(e, "raw is not what hamlet_log_entry returns");
    len = strlen(e->raw);
    for (i = len; i < sizeof e->raw; i++) {
        if (e->raw[i] != '\0')
            return broke(e, "bytes of an older line are left after raw");
    }
    if (e->verb != HAMLET_VERB_FIGHT &&
        (e->obj != 0 || e->obj_faction != -1 || e->obj_kind != -1))
        return broke(e, "an event with no object names one");
    if (e->verb == HAMLET_VERB_EVICT) {
        if (e->subj != 0 || e->subj_faction != -1 || e->subj_kind != -1 ||
            e->x != -1 || e->y != -1)
            return broke(e, "an evict names a subject or a tile");
    } else if (e->subj <= 0 || e->subj_faction < 0 || e->subj_kind < 0 ||
               e->x < 0 || e->x >= HAMLET_W || e->y < 0 || e->y >= HAMLET_H) {
        return broke(e, "an actor's event lacks its subject or its tile");
    }
    return 0;
}

/* The events of one tick against the actor table before it (pre) and
 * after it (post). player is the id a command stepped before the tick
 * ran, or 0: where it began the tick is where it ended it, not where
 * pre has it. seen counts the records by verb. 0 or 1. */
static int tick_law(const census *pre, const census *post,
                    const event *ev, int n, int player, long long *seen)
{
    int k;

    for (k = 0; k < n; k++) {
        const event *e = &ev[k];
        const hamlet_actor *a = living(pre, e->subj), *b;
        place at = place_of_event(e), began, ended, other;

        seen[e->verb]++;
        if (e->verb == HAMLET_VERB_CREATE || e->verb == HAMLET_VERB_EVICT)
            return broke(e, "a command's event inside a tick");
        if (e->verb == HAMLET_VERB_SPAWN) {
            b = living(post, e->subj);
            if (a != NULL || e->subj != pre->next_id)
                return broke(e, "a spawn names an id that is not new");
            if (b == NULL || b->faction != e->subj_faction ||
                b->kind != e->subj_kind ||
                steps(place_of_actor(b), at) != 0)
                return broke(e, "a spawn disagrees with the actor it made");
            continue;
        }
        if (a == NULL)
            return broke(e, "the subject was not alive before the tick");
        if (a->faction != e->subj_faction || a->kind != e->subj_kind)
            return broke(e, "the subject's faction or kind is not the "
                         "actor's");
        if (place_after(post, ev, n, e->subj, &ended) != 0)
            return broke(e, "the subject is gone with no die record");
        began = e->subj == player ? ended : place_of_actor(a);

        switch (e->verb) {
        case HAMLET_VERB_GROW:
            if (steps(began, at) != 0)
                return broke(e, "a grow is not where the actor began "
                             "the tick");
            break;
        case HAMLET_VERB_SLEEP:
            if (steps(began, at) != 0 || steps(ended, at) != 0)
                return broke(e, "a sleeper is not where it began and "
                             "ended the tick");
            break;
        case HAMLET_VERB_EAT:
        case HAMLET_VERB_FLEE:
            if (steps(began, at) > 1 || steps(ended, at) != 0)
                return broke(e, "the event is not where the actor's one "
                             "step ended");
            break;
        case HAMLET_VERB_FIGHT:
            b = living(pre, e->obj);
            if (b == NULL)
                return broke(e, "the object was not alive before the tick");
            if (e->subj >= e->obj)
                return broke(e, "a fight does not name the lower id first");
            if (b->faction != e->obj_faction || b->kind != e->obj_kind)
                return broke(e, "the object's faction or kind is not "
                             "the actor's");
            if (e->subj_faction == e->obj_faction)
                return broke(e, "a fight inside one faction");
            if (steps(ended, at) != 0)
                return broke(e, "a fight is not at its subject's place");
            if (place_after(post, ev, n, e->obj, &other) != 0 ||
                steps(ended, other) != 1)
                return broke(e, "the fighters were not side by side");
            break;
        default:                        /* HAMLET_VERB_DIE */
            if (living(post, e->subj) != NULL)
                return broke(e, "the dead subject is alive after the tick");
            if (steps(began, at) > 1)
                return broke(e, "a death more than a step from where "
                             "the actor began the tick");
            if (!fought(ev, k, e->subj))
                return broke(e, "a death with no fight naming the "
                             "subject earlier in the tick");
            /* Later ticks cannot name it either: every subject and
             * object must be alive before its tick, and ids are
             * never used twice. */
            if (named(ev, k + 1, n, e->subj))
                return broke(e, "an event names the dead later in the "
                             "tick it died in");
            break;
        }
    }
    return 0;
}

/* Run `create` and check the one record it logs against the actor it
 * made: the new player, logged where it was put, in the scene in
 * view, at the tick already completed. *out gets the record. 0, or
 * not 0. */
static int create_law(hamlet_world *w, reader *r, long long *want_seq,
                      long long *seen, event *out)
{
    static census pre, post;
    static event ev[HAMLET_MAX_LOG];
    long long missed, tick_was = w->tick;
    const hamlet_actor *made;
    int n;

    take_census(w, &pre);
    cmd(w, "create");
    take_census(w, &post);
    n = take_new(w, r, ev, &missed);
    if (n != 1 || missed != 0 || ev[0].verb != HAMLET_VERB_CREATE)
        return fail(10, "create did not log exactly one create event");
    seen[HAMLET_VERB_CREATE]++;
    *out = ev[0];
    if (sound(w, out) != 0)
        return 1;
    if (out->seq != (*want_seq)++ || out->tick != tick_was ||
        w->tick != tick_was)
        return broke(out, "a create does not carry the tick already "
                     "completed");
    made = living(&post, out->subj);
    if (out->subj != w->player || out->subj != pre.next_id ||
        living(&pre, out->subj) != NULL)
        return broke(out, "a create does not name the new player");
    if (made == NULL || made->faction != out->subj_faction ||
        made->kind != out->subj_kind ||
        steps(place_of_actor(made), place_of_event(out)) != 0)
        return broke(out, "a create disagrees with the actor it made");
    if (out->sx != w->view_sx || out->sy != w->view_sy)
        return broke(out, "a create is not in the scene in view");
    return 0;
}

/* After `lead` ticks, a sturdy created character walks WALK tiles
 * along the corridor row, east (dir 1) or west (dir -1), through four
 * scenes; the last step evicts the first scene it crossed. Then two
 * more characters are created where it stands. This is where the
 * command verbs are checked (create, evict) and the events of an
 * actor outside the village. 0, or not 0. */
static int walk_law(const char *step, int dir, int lead, long long *seen)
{
    static hamlet_world w;
    static event ev[HAMLET_MAX_LOG];
    static census pre, post;
    reader r = { 0 };
    long long missed, want_seq, tick_was;
    event made;
    int n, k, i, j, id, evicts = 0, abroad = 0;
    int nheld, held_x[HAMLET_MAX_SCENES], held_y[HAMLET_MAX_SCENES];

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");

    /* The ticks before the create are mode_fields' to judge. */
    for (i = 0; i < lead; i++)
        hamlet_world_tick(&w);
    if (take_new(&w, &r, ev, &missed) < 0 || missed != 0)
        return fail(SETUP_FAILED, "the lead ticks overran the ring");
    want_seq = r.next;

    if (create_law(&w, &r, &want_seq, seen, &made) != 0)
        return 1;
    id = made.subj;
    if (made.tick != lead)
        return broke(&made, "a create after some ticks does not carry "
                     "their number");
    if (made.sx != 0 || made.sy != 0 ||
        made.x != HAMLET_CX || made.y != HAMLET_CY)
        return broke(&made, "the first create is not at the village "
                     "centre");

    /* Villagers can strike from beside the corridor; the walker is
     * given the hp to arrive whatever the seed. */
    for (i = 0; i < HAMLET_MAX_ACTORS; i++) {
        if (w.actors[i].alive && w.actors[i].id == id)
            w.actors[i].hp = 1000000;
    }

    for (i = 0; i < WALK; i++) {
        nheld = 0;
        for (j = 0; j < HAMLET_MAX_SCENES; j++) {
            if (w.scenes[j].used) {
                held_x[nheld] = w.scenes[j].sx;
                held_y[nheld] = w.scenes[j].sy;
                nheld++;
            }
        }
        take_census(&w, &pre);
        tick_was = w.tick;
        cmd(&w, step);
        take_census(&w, &post);
        n = take_new(&w, &r, ev, &missed);
        if (n < 0 || missed != 0 || w.tick != tick_was + 1)
            return fail(11, "a step did not run one tick, or lost events");

        /* What the step itself logged comes first and carries the
         * tick already completed: an evict, or nothing. */
        for (k = 0; k < n && ev[k].tick == tick_was; k++) {
            const event *e = &ev[k];

            if (e->seq != want_seq++)
                return broke(e, "seq is not contiguous");
            if (sound(&w, e) != 0)
                return 1;
            if (e->verb != HAMLET_VERB_EVICT)
                return broke(e, "a step logged something other than an "
                             "evict before its tick");
            seen[HAMLET_VERB_EVICT]++;
            for (j = 0; j < nheld; j++) {
                if (held_x[j] == e->sx && held_y[j] == e->sy)
                    break;
            }
            if (j == nheld || (e->sx == 0 && e->sy == 0) ||
                hamlet_find_scene(&w, e->sx, e->sy) != NULL)
                return broke(e, "an evict does not name a scene that "
                             "was loaded and now is not");
            if (e->sx != dir || e->sy != 0)
                return broke(e, "the walk evicted the wrong scene");
            evicts++;
        }
        /* Then the tick the step ran. */
        for (j = k; j < n; j++) {
            if (ev[j].seq != want_seq++ || ev[j].tick != w.tick)
                return broke(&ev[j], "seq is not contiguous, or tick is "
                             "not the world tick");
            if (sound(&w, &ev[j]) != 0)
                return 1;
            if (ev[j].subj == id && ev[j].sx != 0)
                abroad++;
        }
        if (tick_law(&pre, &post, ev + k, n - k, id, seen) != 0)
            return 1;
    }
    if (evicts != 1 || w.view_sx != 4 * dir || w.view_sy != 0)
        return fail(12, "the walk did not cross four scenes and evict one");
    if (abroad == 0)
        return fail(13, "the walker logged nothing outside the village, "
                    "so no scene but 0 0 was ever checked");

    /* Two creates four scenes from the village. The first takes the
     * scene's centre; the second finds it taken and is put elsewhere.
     * Each is logged where its actor is, not at the village and not
     * at the centre by rote. */
    if (create_law(&w, &r, &want_seq, seen, &made) != 0)
        return 1;
    if (made.sx != 4 * dir || made.sy != 0 ||
        made.x != HAMLET_CX || made.y != HAMLET_CY)
        return broke(&made, "a create abroad is not at the centre of "
                     "the scene in view");
    if (create_law(&w, &r, &want_seq, seen, &made) != 0)
        return 1;
    if (made.sx != 4 * dir || made.sy != 0 ||
        (made.x == HAMLET_CX && made.y == HAMLET_CY))
        return broke(&made, "a create with the centre taken is logged "
                     "at the centre");
    return 0;
}

static int mode_fields(void)
{
    static hamlet_world w;
    static event ev[HAMLET_MAX_LOG];
    static census pre, post;
    long long seen[HAMLET_NVERB], missed, want_seq;
    reader r;
    int seed, t, n, k;

    memset(seen, 0, sizeof seen);
    for (seed = 1; seed <= SEEDS; seed++) {
        if (hamlet_world_init(&w, seed) != 0)
            return fail(SETUP_FAILED, "init failed");
        r.next = 0;
        want_seq = 0;
        for (t = 0; t < TICKS; t++) {
            take_census(&w, &pre);
            hamlet_world_tick(&w);
            take_census(&w, &post);
            n = take_new(&w, &r, ev, &missed);
            if (n < 0 || missed != 0)
                return fail(2, "a reader that looks after every tick "
                            "lost events");
            for (k = 0; k < n; k++) {
                if (ev[k].seq != want_seq++)
                    return broke(&ev[k], "seq is not contiguous");
                if (ev[k].tick != w.tick)
                    return broke(&ev[k], "tick is not the world tick");
                if (sound(&w, &ev[k]) != 0)
                    return 1;
            }
            if (tick_law(&pre, &post, ev, n, 0, seen) != 0)
                return 1;
        }
        if (want_seq != w.nlog_all)
            return fail(3, "the reader's count is not nlog_all");
    }
    if (walk_law("e", 1, 0, seen) != 0 ||
        walk_law("w", -1, LEAD, seen) != 0)
        return 1;
    for (k = 0; k < HAMLET_NVERB; k++) {
        if (seen[k] == 0) {
            fprintf(stderr, "log_events: verb %d was never logged, so "
                    "its law was never tried\n", k);
            return 4;
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------- */
/* known: a hand-worked board, the accessors' edges, the verb names.            */
/* --------------------------------------------------------------------------- */

static int mode_known(void)
{
    /* The cage of test/combat.c: hp 6, strength 2, both willing. They
     * clash on ticks 1 and 2; on tick 3 both are at hp 2 and try to
     * flee, cannot, clash again and die. Actor 2 is made a leftover
     * so that the two kinds of a fight can be told apart. */
    static const struct {
        long long tick;
        int verb;
        int subj;
        int obj;
        int subj_faction;
        int obj_faction;
        int x;
        const char *raw;
    } want[7] = {
        { 1, HAMLET_VERB_FIGHT, 1, 2, 0, 1, 2, "fight 1 2" },
        { 2, HAMLET_VERB_FIGHT, 1, 2, 0, 1, 2, "fight 1 2" },
        { 3, HAMLET_VERB_FLEE, 1, 0, 0, -1, 2, "flee 1" },
        { 3, HAMLET_VERB_FLEE, 2, 0, 1, -1, 3, "flee 2" },
        { 3, HAMLET_VERB_FIGHT, 1, 2, 0, 1, 2, "fight 1 2" },
        { 3, HAMLET_VERB_DIE, 1, 0, 0, -1, 2, "die 1" },
        { 3, HAMLET_VERB_DIE, 2, 0, 1, -1, 3, "die 2" }
    };
    static const char *const names[] = {
        "spawn", "create", "fight", "die", "grow", "evict", "eat",
        "sleep", "flee"
    };
    static hamlet_world w;
    event e, mark;
    hamlet_actor *a, *b;
    const char *entry;
    int i, folk, leftover;

    /* (Seed 3: the cage stands empty from tick 3, and in this seed
     * the village's spawn gate stays shut until tick 9.) */
    if (hamlet_world_init(&w, 3) != 0 || cage_set(&w) != 0)
        return fail(SETUP_FAILED, "the cage could not be set");
    folk = hamlet_defs_kind_id("folk");
    leftover = hamlet_defs_kind_id("leftover");
    a = cage_actor(&w, 1);
    b = cage_actor(&w, 2);
    if (folk < 0 || leftover < 0 || folk == leftover || a->kind != folk)
        return fail(SETUP_FAILED, "the tables lack folk or leftover");
    b->kind = leftover;
    a->need[HAMLET_NEED_AGGRESSION] = 100;
    b->need[HAMLET_NEED_AGGRESSION] = 100;

    /* An empty ring: nothing to read, and the next seq is 0. */
    memset(&mark, 0x5a, sizeof mark);
    memset(&e, 0x5a, sizeof e);
    if (hamlet_log_len(&w) != 0 || hamlet_log_seq_first(&w) != 0)
        return fail(1, "a new world's log is not empty at seq 0");
    if (hamlet_log_event_at(&w, 0, &e) != -1 ||
        memcmp(&e, &mark, sizeof e) != 0)
        return fail(2, "an empty ring gave out an entry");

    for (i = 0; i < 5; i++)
        hamlet_world_tick(&w);
    if (hamlet_log_len(&w) != 7 || hamlet_log_seq_first(&w) != 0 ||
        w.nlog_all != 7)
        return fail(3, "the cage did not log exactly seven events");
    for (i = 0; i < 7; i++) {
        int is_fight = want[i].verb == HAMLET_VERB_FIGHT;

        if (hamlet_log_event_at(&w, i, &e) != 0)
            return fail(4, "an entry inside the ring was refused");
        if (e.seq != i || e.tick != want[i].tick ||
            e.verb != want[i].verb ||
            e.subj != want[i].subj || e.obj != want[i].obj ||
            e.subj_faction != want[i].subj_faction ||
            e.obj_faction != want[i].obj_faction ||
            e.subj_kind != (want[i].subj == 1 ? folk : leftover) ||
            e.obj_kind != (is_fight ? leftover : -1) ||
            e.sx != 0 || e.sy != 0 || e.x != want[i].x || e.y != 2 ||
            strcmp(e.raw, want[i].raw) != 0)
            return broke(&e, "the cage's record is not the one worked "
                         "out by hand");
        entry = hamlet_log_entry(&w, i);
        if (entry == NULL || strcmp(entry, want[i].raw) != 0)
            return broke(&e, "hamlet_log_entry does not give the same "
                         "line");
    }

    /* Outside the ring, and with nowhere to put the copy: -1, and
     * nothing written. */
    memset(&e, 0x5a, sizeof e);
    if (hamlet_log_event_at(&w, 7, &e) != -1 ||
        hamlet_log_event_at(&w, -1, &e) != -1 ||
        memcmp(&e, &mark, sizeof e) != 0)
        return fail(5, "an index outside the ring was not refused "
                    "untouched");
    if (hamlet_log_event_at(&w, 0, NULL) != -1)
        return fail(6, "a NULL out was not refused");
    if (hamlet_log_entry(&w, 7) != NULL || hamlet_log_entry(&w, -1) != NULL)
        return fail(7, "hamlet_log_entry gave a line outside the ring");
    if (hamlet_world_error(&w, NULL) != 0)
        return fail(8, "reading the log stopped the world");

    /* The verb numbers are kept by readers and saves: they do not
     * move, and each has its raw-line word. */
    if (HAMLET_VERB_SPAWN != 0 || HAMLET_VERB_CREATE != 1 ||
        HAMLET_VERB_FIGHT != 2 || HAMLET_VERB_DIE != 3 ||
        HAMLET_VERB_GROW != 4 || HAMLET_VERB_EVICT != 5 ||
        HAMLET_VERB_EAT != 6 || HAMLET_VERB_SLEEP != 7 ||
        HAMLET_VERB_FLEE != 8 || HAMLET_NVERB != 9)
        return fail(9, "a verb number moved");
    for (i = 0; i < HAMLET_NVERB; i++) {
        if (strcmp(hamlet_log_verb_name(i), names[i]) != 0)
            return fail(10, "a verb has the wrong name");
    }
    if (strcmp(hamlet_log_verb_name(-1), "?") != 0 ||
        strcmp(hamlet_log_verb_name(HAMLET_NVERB), "?") != 0)
        return fail(11, "a number that is not a verb has a name");
    return 0;
}

/* --------------------------------------------------------------------------- */
/* resume: read by seq.                                                         */
/* --------------------------------------------------------------------------- */

static int mode_resume(void)
{
    static hamlet_world w;
    static event all[ALL_CAP], got[HAMLET_MAX_LOG];
    reader each = { 0 }, rare = { 0 };
    long long missed, total = 0, before;
    int t, n, k, wraps = 0;

    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    for (t = 1; t <= RESUME_TICKS; t++) {
        hamlet_world_tick(&w);

        /* One reader looks after every tick and must get them all. */
        n = take_new(&w, &each, got, &missed);
        if (n < 0 || missed != 0)
            return fail(1, "the reader that looks after every tick "
                        "missed events");
        for (k = 0; k < n; k++) {
            if (total >= ALL_CAP)
                return fail(SETUP_FAILED, "more events than ALL_CAP");
            if (got[k].seq != total)
                return broke(&got[k], "an event out of order, or read "
                             "twice");
            all[total++] = got[k];
        }
        if (t % LOOK_EVERY != 0)
            continue;

        /* Another looks only now and then: it must be told exactly
         * how many it missed, and be handed the newest ones. */
        before = rare.next;
        n = take_new(&w, &rare, got, &missed);
        if (n < 0 || before + missed + n != total)
            return fail(2, "taken and missed do not add up to the "
                        "events since the last look");
        if (total - before > HAMLET_MAX_LOG) {
            if (n != HAMLET_MAX_LOG)
                return fail(3, "a wrapped ring was not read whole");
            wraps++;
        } else if (missed != 0) {
            return fail(4, "a wrap was reported that did not happen");
        }
        for (k = 0; k < n; k++) {
            if (!same_event(&got[k], &all[before + missed + k]))
                return broke(&got[k], "after a wrap the reader was "
                             "handed the wrong event");
        }
    }
    if (total != w.nlog_all ||
        hamlet_log_seq_first(&w) + hamlet_log_len(&w) != total)
        return fail(5, "the events read are not nlog_all");
    if (wraps == 0)
        return fail(SETUP_FAILED, "the ring never wrapped between looks");

    /* A world initialised again starts its log again, and a reader
     * holding an old cursor can tell: first + len is below it. It
     * starts again from seq 0. */
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    if (hamlet_log_len(&w) != 0 || hamlet_log_seq_first(&w) != 0)
        return fail(6, "a world initialised again kept its log");
    for (t = 0; t < 50; t++)
        hamlet_world_tick(&w);
    n = take_new(&w, &each, got, &missed);
    if (n <= 0 || missed != 0 || n != w.nlog_all)
        return fail(7, "a reader with an old cursor did not start again");
    for (k = 0; k < n; k++) {
        if (!same_event(&got[k], &all[k]))
            return broke(&got[k], "the same seed did not log the same "
                         "events again");
    }

    /* The same when the new world has already wrapped its ring by
     * the time the reader looks: it is told how many it missed. */
    if (hamlet_world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");
    for (t = 0; t < LOOK_EVERY; t++)
        hamlet_world_tick(&w);
    before = w.nlog_all - HAMLET_MAX_LOG;
    if (before <= 0)
        return fail(SETUP_FAILED, "the new world did not wrap its ring");
    n = take_new(&w, &rare, got, &missed);
    if (n != HAMLET_MAX_LOG || missed != before)
        return fail(8, "a reader that came back to a new, wrapped world "
                    "was not told what it missed");
    for (k = 0; k < n; k++) {
        if (!same_event(&got[k], &all[before + k]))
            return broke(&got[k], "the reader was handed the wrong "
                         "events of the new world");
    }
    return 0;
}

/* --------------------------------------------------------------------------- */
/* follow: the reader on a view.                                                */
/* --------------------------------------------------------------------------- */

/* The display starts a new world at every cycle, so tick and seq
 * start again there. A reader that follows a view starts again when
 * the cycle number changes; with that rule, looking after every tick,
 * it reads every event that can be seen between seeks, once, with
 * none reported missed. A seek backwards replays the display from its
 * first cycle: the reader starts again then too, and is handed the
 * same events as the first time. */
static int mode_follow(void)
{
    static hamlet_view v;
    static event got[HAMLET_MAX_LOG], first_time[ALL_CAP];
    reader r = { 0 };
    long long missed, read = 0, visible = 0, last_total = 0, want_seq = 0;
    int t, n, k, cycle, rerolls = 0;

    hamlet_view_open(&v, 1);
    if (!v.ready)
        return fail(SETUP_FAILED, "the view did not open");
    cycle = v.cycle;
    for (t = 1; t <= FOLLOW_TICKS; t++) {
        hamlet_view_seek(&v, t);
        if (v.cycle != cycle) {
            cycle = v.cycle;
            rerolls++;
            last_total = 0;             /* the onlooker's count */
            r.next = 0;                 /* the reader's rule */
            want_seq = 0;
        }
        /* What an onlooker of the public counter sees arrive. */
        visible += v.w.nlog_all - last_total;
        last_total = v.w.nlog_all;

        n = take_new(&v.w, &r, got, &missed);
        if (n < 0 || missed != 0)
            return fail(1, "the reader was told it missed events on a "
                        "view it polled every tick");
        for (k = 0; k < n; k++) {
            if (got[k].seq >= ALL_CAP)
                return fail(SETUP_FAILED, "a cycle logged more events "
                            "than ALL_CAP");
            first_time[got[k].seq] = got[k];
            if (got[k].seq != want_seq++ || got[k].tick != v.w.tick)
                return broke(&got[k], "an event out of order within "
                             "its cycle");
        }
        read += n;
    }
    if (rerolls < 2)
        return fail(SETUP_FAILED, "the view crossed fewer than two "
                    "cycle boundaries");
    if (read != visible || read == 0)
        return fail(2, "the reader did not take every event that "
                    "arrived");

    /* Back FOLLOW_BACK ticks inside the cycle. The cycle number does
     * not change, so the reader must know it sought backwards. */
    hamlet_view_seek(&v, FOLLOW_TICKS - FOLLOW_BACK);
    if (v.cycle != cycle || v.w.tick <= 0 || v.w.nlog_all >= want_seq)
        return fail(SETUP_FAILED, "the backward seek did not land "
                    "earlier in the same cycle");
    r.next = 0;
    n = take_new(&v.w, &r, got, &missed);
    if (n <= 0 || missed != 0 || n != v.w.nlog_all)
        return fail(3, "after a backward seek the cycle's events were "
                    "not all there to read again");
    for (k = 0; k < n; k++) {
        if (!same_event(&got[k], &first_time[k]))
            return broke(&got[k], "a replayed cycle did not log the "
                         "same event again");
    }
    return 0;
}

/* --------------------------------------------------------------------------- */
/* wording: what the display shows for a record.                                */
/* --------------------------------------------------------------------------- */

/* The frame of a new view whose log holds only *e. The caller frees
 * it. NULL if there is no memory or the view did not open. */
static uint32_t *frame_with(const event *e)
{
    static hamlet_view v;
    uint32_t *px;

    hamlet_view_open(&v, 1);
    if (!v.ready)
        return NULL;
    v.w.logv[0] = *e;
    v.w.nlog = 1;
    v.w.log_head = 1;
    v.w.nlog_all = 1;
    px = calloc((size_t)HAMLET_FRAME_W * (size_t)HAMLET_FRAME_H,
                sizeof *px);
    if (px != NULL)
        hamlet_view_draw(&v, px, HAMLET_FRAME_W, HAMLET_FRAME_H,
                         HAMLET_FRAME_W * 4, 0.0, 0.0);
    return px;
}

/* 1 if the two records give the same frame, 0 if not, -1 on a setup
 * failure. */
static int same_frame(const event *a, const event *b)
{
    uint32_t *pa = frame_with(a), *pb = frame_with(b);
    int rc = -1;

    if (pa != NULL && pb != NULL)
        rc = memcmp(pa, pb, (size_t)HAMLET_FRAME_W *
                    (size_t)HAMLET_FRAME_H * sizeof *pa) == 0;
    free(pa);
    free(pb);
    return rc;
}

/* A record of an actor's event. Its raw line is a decoy: the display
 * must word such an event from the fields. */
static event actor_event(int verb, int subj, int subj_kind,
                         int obj, int obj_kind)
{
    event e;

    memset(&e, 0, sizeof e);
    e.verb = verb;
    e.subj = subj;
    e.subj_kind = subj_kind;
    e.subj_faction = 0;
    e.obj = obj;
    e.obj_kind = obj_kind;
    e.obj_faction = obj != 0 ? 1 : -1;
    e.x = 1;
    e.y = 1;
    snprintf(e.raw, sizeof e.raw, "decoy");
    return e;
}

/* A record the display shows as its raw line: an evict, the one verb
 * it has no wording for. This is how the test puts known text on the
 * frame without a text renderer of its own. */
static event shown_raw(const char *text)
{
    event e;

    memset(&e, 0, sizeof e);
    e.verb = HAMLET_VERB_EVICT;
    e.subj_faction = -1;
    e.obj_faction = -1;
    e.subj_kind = -1;
    e.obj_kind = -1;
    e.x = -1;
    e.y = -1;
    snprintf(e.raw, sizeof e.raw, "%s", text);
    return e;
}

static int mode_wording(void)
{
    static const struct {
        int verb;
        const char *word;
    } plain[] = {
        { HAMLET_VERB_DIE, "dies" },
        { HAMLET_VERB_GROW, "grows" },
        { HAMLET_VERB_SPAWN, "arrives" },
        { HAMLET_VERB_CREATE, "created" },
        { HAMLET_VERB_EAT, "eats" },
        { HAMLET_VERB_SLEEP, "sleeps" },
        { HAMLET_VERB_FLEE, "flees" }
    };
    const hamlet_kind *kf, *kl;
    char text[64], f, l;
    event a, b;
    size_t i;
    int folk, leftover, rc;

    if (hamlet_defs_load(NULL) != 0)
        return fail(SETUP_FAILED, "the tables did not load");
    folk = hamlet_defs_kind_id("folk");
    leftover = hamlet_defs_kind_id("leftover");
    kf = hamlet_defs_kind(folk);
    kl = hamlet_defs_kind(leftover);
    if (kf == NULL || kl == NULL || kf->glyph == kl->glyph ||
        kf->glyph == '?' || kl->glyph == '?')
        return fail(SETUP_FAILED, "folk and leftover need two glyphs "
                    "of their own");
    f = kf->glyph;
    l = kl->glyph;

    /* The carrier works: the raw line of an evict is what is drawn,
     * whatever its fields say, and a different line is a different
     * frame. */
    a = shown_raw("evict 1 0");
    b = shown_raw("evict 1 1");
    if (same_frame(&a, &b) != 0)
        return fail(1, "two different raw lines drew the same frame");
    b = shown_raw("evict 1 0");
    b.sx = 7;
    b.sy = 7;
    if (same_frame(&a, &b) != 1)
        return fail(2, "an evict is not shown as its raw line");

    /* subject, verb: one word each. */
    for (i = 0; i < sizeof plain / sizeof plain[0]; i++) {
        a = actor_event(plain[i].verb, 3, folk, 0, -1);
        snprintf(text, sizeof text, "%c3 %s", f, plain[i].word);
        b = shown_raw(text);
        rc = same_frame(&a, &b);
        if (rc < 0)
            return fail(SETUP_FAILED, "no frame");
        if (rc != 1) {
            fprintf(stderr, "log_events: verb %d is not shown as '%s'\n",
                    plain[i].verb, text);
            return 3;
        }
    }

    /* subject, verb, object: each side has the glyph of its own kind,
     * as recorded, whoever holds that id now. */
    a = actor_event(HAMLET_VERB_FIGHT, 3, folk, 5, folk);
    snprintf(text, sizeof text, "%c3 fights %c5", f, f);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(4, "a fight is not shown as 'S fights O'");
    a = actor_event(HAMLET_VERB_FIGHT, 7, leftover, 5, folk);
    snprintf(text, sizeof text, "%c7 fights %c5", l, f);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(5, "a fight's subject does not have its own kind's "
                    "glyph");
    a = actor_event(HAMLET_VERB_FIGHT, 5, folk, 7, leftover);
    snprintf(text, sizeof text, "%c5 fights %c7", f, l);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(6, "a fight's object does not have its own kind's "
                    "glyph");
    a = actor_event(HAMLET_VERB_DIE, 7, leftover, 0, -1);
    snprintf(text, sizeof text, "%c7 dies", l);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(7, "a subject does not have its own kind's glyph");

    /* The kind is the one recorded, not the one the actor table has
     * for that id now: id 1 is a living folk founder in this view. */
    a = actor_event(HAMLET_VERB_GROW, 1, leftover, 0, -1);
    snprintf(text, sizeof text, "%c1 grows", l);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(9, "the glyph was looked up in the actor table, "
                    "not taken from the record");

    /* A kind the tables do not have is drawn as '?', on its own side
     * of a fight too. */
    a = actor_event(HAMLET_VERB_DIE, 9, NO_SUCH_KIND, 0, -1);
    b = shown_raw("?9 dies");
    if (same_frame(&a, &b) != 1)
        return fail(8, "an unknown kind is not shown as '?'");
    a = actor_event(HAMLET_VERB_FIGHT, 5, folk, 9, NO_SUCH_KIND);
    snprintf(text, sizeof text, "%c5 fights ?9", f);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(10, "a fight's unknown object is not shown as '?'");
    a = actor_event(HAMLET_VERB_FIGHT, 5, NO_SUCH_KIND, 9, folk);
    snprintf(text, sizeof text, "?5 fights %c9", f);
    b = shown_raw(text);
    if (same_frame(&a, &b) != 1)
        return fail(11, "a fight's unknown subject is not shown as '?'");
    return 0;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";

    if (strcmp(mode, "fields") == 0)
        return mode_fields();
    if (strcmp(mode, "known") == 0)
        return mode_known();
    if (strcmp(mode, "resume") == 0)
        return mode_resume();
    if (strcmp(mode, "follow") == 0)
        return mode_follow();
    if (strcmp(mode, "wording") == 0)
        return mode_wording();
    return fail(BAD_MODE, "usage: log_events "
                "fields|known|resume|follow|wording");
}
