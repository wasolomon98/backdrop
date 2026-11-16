/*
 * test/log_cut.c -- a raw log line over its cap keeps its head and
 * ends in the cut marker. Compiled by test.sh; not part of the hamlet
 * binary.
 *
 * A raw line is made from an event's numbers, and the widest numbers
 * there are give a line of 53 characters in a slot of HAMLET_LOG_LEN
 * (96). So no event can reach the cut, and the renderer is called
 * here directly with a smaller cap. hamlet_world.c is included to
 * reach it.
 */

/* Standard Headers */
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* The module under test, statics and all. */
#include "hamlet_world.c"

enum {
    SETUP_FAILED = 90,
    ROOM = 32                   /* the scratch buffer */
};

static int fail(int code, const char *what)
{
    fprintf(stderr, "log_cut: %s\n", what);
    return code;
}

/* Render e with room for cap bytes. 0 if the result is `want` and no
 * byte at or beyond cap was written. */
static int renders(const hamlet_log_event *e, size_t cap, const char *want)
{
    char buf[ROOM];
    size_t i;

    memset(buf, '#', sizeof buf);
    render_raw(buf, cap, e);
    for (i = cap; i < sizeof buf; i++) {
        if (buf[i] != '#')
            return -1;
    }
    if (memchr(buf, '\0', cap) == NULL)
        return -1;
    return strcmp(buf, want) == 0 ? 0 : -1;
}

int main(void)
{
    static world w;
    hamlet_log_event e;
    actor far;
    const char *line;
    int n;

    if (world_init(&w, 1) != 0)
        return fail(SETUP_FAILED, "init failed");

    /* "spawn 17 0 3 8": 14 characters. */
    memset(&e, 0, sizeof e);
    e.verb = HAMLET_VERB_SPAWN;
    e.subj = 17;
    e.subj_faction = 0;
    e.x = 3;
    e.y = 8;

    if (renders(&e, ROOM, "spawn 17 0 3 8") != 0)
        return fail(1, "a line with room to spare was changed");
    if (renders(&e, 15, "spawn 17 0 3 8") != 0)
        return fail(2, "a line that just fits was changed");
    if (renders(&e, 14, "spawn 17 0...") != 0)
        return fail(3, "a line one over the cap was not cut to cap - 1 "
                    "characters ending in the marker");
    if (renders(&e, 8, "spaw...") != 0)
        return fail(4, "a cut line lost its head");
    if (renders(&e, 4, "...") != 0)
        return fail(5, "a cap that holds only the marker");

    /* The widest event there is fits its slot whole, and the world
     * goes on. */
    memset(&far, 0, sizeof far);
    far.id = INT_MIN;
    far.faction = INT_MIN;
    far.x = INT_MIN;
    far.y = INT_MIN;
    n = hamlet_log_len(&w);
    add_log(&w, HAMLET_VERB_SPAWN, &far, NULL);
    line = hamlet_log_entry(&w, n);
    if (hamlet_log_len(&w) != n + 1 || line == NULL)
        return fail(6, "the widest event was dropped");
    if (strcmp(line, "spawn -2147483648 -2147483648 -2147483648 "
               "-2147483648") != 0)
        return fail(7, "the widest event was cut or changed");
    if (strlen(line) >= (size_t)LOG_LEN - 1)
        return fail(8, "the widest event leaves no room in its slot");
    if (hamlet_world_error(&w, NULL) != 0)
        return fail(9, "logging the widest event stopped the world");
    return 0;
}
