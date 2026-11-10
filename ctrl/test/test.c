/* test.c -- synthetic input streams. No display is opened. */

#include "ctrl.h"
#include "ctrl_libinput.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int fails;
static volatile int bench_id;

enum { LOG_CAP = 16 };

typedef struct log_ent {
    int id;
    int kind;
    int x, y;
    int state;
    int value;
    int discrete;
    unsigned button;
    unsigned key;
    unsigned mods;
    unsigned serial;
} log_ent;

typedef struct log {
    log_ent e[LOG_CAP];
    int n;
} log;

static void expect(int cond, const char *msg)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", msg);
        ++fails;
    }
}

static void log_deliver(const ctrl_target *t, const ctrl_event *ev, void *user)
{
    log *L = user;
    log_ent *e;
    if (L->n >= LOG_CAP) {
        ++L->n;
        return;
    }
    e = &L->e[L->n++];
    e->id = t->id;
    e->kind = ev->kind;
    e->x = ev->x;
    e->y = ev->y;
    e->state = ev->state;
    e->value = ev->value;
    e->discrete = ev->discrete;
    e->button = ev->button;
    e->key = ev->keycode;
    e->mods = ev->mods;
    e->serial = ev->serial;
}

static void target_set(ctrl_target *t, int id, int x, int y, int w, int h, int z)
{
    memset(t, 0, sizeof *t);
    t->id = id;
    t->x = x;
    t->y = y;
    t->w = w;
    t->h = h;
    t->z = z;
    t->mapped = 1;
}

static void stack_set(ctrl_stack *st, ctrl_target *items, int *order, int n, int w, int h)
{
    memset(st, 0, sizeof *st);
    st->items = items;
    st->order = order;
    st->n = n;
    st->w = w;
    st->h = h;
    st->backdrop.id = 0;
    st->backdrop.w = w;
    st->backdrop.h = h;
    st->backdrop.mapped = 1;
    expect(ctrl_order(st) == 0, "order");
}

static int route(ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev, log *L)
{
    L->n = 0;
    return ctrl_dispatch(st, focus, ev, log_deliver, L);
}

static void test_hit_and_z(void)
{
    enum { N = 4 };
    ctrl_target items[N];
    int order[N];
    ctrl_stack st;
    ctrl_focus focus;
    ctrl_event ev;
    log L;
    int lx, ly;
    target_set(&items[0], 1, 10, 10, 5, 5, 1);
    target_set(&items[1], 2, 0, 0, 30, 30, 1);
    target_set(&items[2], 3, 0, 0, 30, 30, 5);
    target_set(&items[3], 4, 0, 0, 30, 30, 5);
    items[1].mapped = 0;
    items[2].mapped = 0;
    items[3].mapped = 0;
    stack_set(&st, items, order, N, 64, 64);
    expect(ctrl_hit(&st, 14, 14, &lx, &ly) == 1, "edge of the small panel");
    expect(lx == 4 && ly == 4, "local at the inside edge");
    expect(ctrl_hit(&st, 15, 10, &lx, &ly) == 0, "half-open right edge misses");
    expect(ctrl_hit(&st, 10, 15, &lx, &ly) == 0, "half-open bottom edge misses");
    expect(ctrl_hit(&st, 9, 10, &lx, &ly) == 0, "just left of the panel");
    items[1].mapped = 1;
    items[2].mapped = 1;
    items[3].mapped = 1;
    expect(ctrl_hit(&st, 1, 1, &lx, &ly) == 4, "higher id wins an equal z");
    items[3].mapped = 0;
    expect(ctrl_hit(&st, 1, 1, &lx, &ly) == 3, "unmapped top panel is skipped");
    items[2].mapped = 0;
    expect(ctrl_hit(&st, 1, 1, &lx, &ly) == 2, "the lower panel remains");
    expect(ctrl_hit(&st, 50, 50, &lx, &ly) == 0, "miss is the backdrop");
    expect(lx == 50 && ly == 50, "backdrop keeps output coordinates");
    target_set(&items[0], 9, -4, -4, 10, 10, 2);
    items[1].mapped = 0;
    items[2].mapped = 0;
    items[3].mapped = 0;
    expect(ctrl_order(&st) == 0, "reorder after a move");
    expect(ctrl_hit(&st, 0, 0, &lx, &ly) == 9, "panel that starts off the origin");
    expect(lx == 4 && ly == 4, "local origin of a negative panel");
    expect(ctrl_hit(&st, -4, -4, &lx, &ly) == 9 && lx == 0 && ly == 0, "its top left");
    expect(ctrl_hit(&st, 6, 0, &lx, &ly) == 0, "half-open far edge of that panel");
    focus.id = 0;
    ctrl_event_motion(&ev, 12, 12);
    items[0].mapped = 0;
    items[1].mapped = 1;
    items[2].mapped = 1;
    items[2].z = 1;
    items[3].mapped = 1;
    items[3].z = 4;
    expect(ctrl_order(&st) == 0, "reorder for the stream");
    expect(route(&st, &focus, &ev, &L) == 4, "motion hits the top");
    expect(L.n == 1 && L.e[0].kind == CTRL_MOTION && L.e[0].id == 4, "motion delivered once");
    expect(focus.id == 0, "motion does not focus");
    (void)lx;
    (void)ly;
}

static void test_local_focus_and_key(void)
{
    ctrl_target items[2];
    int order[2];
    ctrl_stack st;
    ctrl_focus focus;
    ctrl_event ev;
    log L;
    target_set(&items[0], 1, 10, 20, 8, 6, 1);
    target_set(&items[1], 2, 10, 20, 8, 6, 3);
    stack_set(&st, items, order, 2, 80, 40);
    focus.id = 0;
    ctrl_event_motion(&ev, 13, 22);
    expect(route(&st, &focus, &ev, &L) == 2, "local motion id");
    expect(L.n == 1 && L.e[0].x == 3 && L.e[0].y == 2, "local motion coordinates");
    expect(focus.id == 0, "still the backdrop");
    ctrl_event_button(&ev, 13, 22, 272, 1);
    ev.serial = 9;
    ev.mods = CTRL_MOD_SHIFT;
    expect(route(&st, &focus, &ev, &L) == 2, "press id");
    expect(L.n == 3, "leave, enter, button");
    expect(L.e[0].kind == CTRL_FOCUS && L.e[0].state == CTRL_LEAVE && L.e[0].id == 0, "leave backdrop");
    expect(L.e[0].x == 13 && L.e[0].y == 22 && L.e[0].serial == 9, "leave keeps the pointer");
    expect(L.e[1].kind == CTRL_FOCUS && L.e[1].state == CTRL_ENTER && L.e[1].id == 2, "enter the hit");
    expect(L.e[1].x == 3 && L.e[1].y == 2 && L.e[1].mods == CTRL_MOD_SHIFT, "enter is local");
    expect(L.e[2].kind == CTRL_BUTTON && L.e[2].state == CTRL_PRESSED && L.e[2].id == 2, "button follows focus");
    expect(L.e[2].x == 3 && L.e[2].y == 2 && L.e[2].button == 272, "button local and code");
    expect(focus.id == 2, "press focused the hit");
    ctrl_event_button(&ev, 13, 22, 272, 1);
    expect(route(&st, &focus, &ev, &L) == 2, "second press");
    expect(L.n == 1 && L.e[0].kind == CTRL_BUTTON, "no extra focus pair");
    ctrl_event_motion(&ev, 11, 21);
    items[1].z = 0;
    expect(ctrl_order(&st) == 0, "lower the near panel");
    expect(route(&st, &focus, &ev, &L) == 1, "motion follows the new top");
    expect(L.e[0].id == 1 && L.e[0].x == 1 && L.e[0].y == 1, "other panel, its local");
    expect(focus.id == 2, "motion left focus where the click put it");
    ctrl_event_key(&ev, 30, 1, 0);
    expect(route(&st, &focus, &ev, &L) == 2, "key id");
    expect(L.n == 1 && L.e[0].kind == CTRL_KEY && L.e[0].id == 2 && L.e[0].key == 30,
           "key goes to the focused panel");
    expect(focus.id == 2, "a key does not move focus");
    ctrl_event_button(&ev, 11, 21, 272, 0);
    expect(route(&st, &focus, &ev, &L) == 1, "release hits the pointer, not the focus");
    expect(L.n == 1 && L.e[0].state == CTRL_RELEASED && L.e[0].id == 1, "release is not a focus");
    expect(focus.id == 2, "release does not focus");
    items[1].z = 3;
    expect(ctrl_order(&st) == 0, "restore z");
    ctrl_event_button(&ev, 0, 0, 272, 1);
    expect(route(&st, &focus, &ev, &L) == 0, "backdrop press");
    expect(L.n == 3 && L.e[0].id == 2 && L.e[0].state == CTRL_LEAVE, "leave the panel");
    expect(L.e[1].id == 0 && L.e[1].state == CTRL_ENTER, "enter the backdrop");
    expect(L.e[2].id == 0 && L.e[2].kind == CTRL_BUTTON, "backdrop receives the press");
    expect(focus.id == 0, "backdrop took focus");
    ctrl_event_key(&ev, 16, 1, 0);
    expect(route(&st, &focus, &ev, &L) == 0 && L.e[0].id == 0, "key follows focus to the backdrop");
    ctrl_event_axis(&ev, 13, 22, CTRL_AXIS_VERTICAL, -3 * 256, -1);
    expect(route(&st, &focus, &ev, &L) == 2, "axis id");
    expect(L.n == 1 && L.e[0].kind == CTRL_AXIS && L.e[0].x == 3 && L.e[0].y == 2, "axis is local");
    expect(L.e[0].value == -3 * 256 && L.e[0].discrete == -1, "axis value passed through");
    expect(focus.id == 0, "axis does not focus");
    ev.kind = 99;
    expect(route(&st, &focus, &ev, &L) < 0 && errno == EINVAL, "unknown kind");
    expect(ctrl_dispatch(0, &focus, &ev, log_deliver, &L) < 0 && errno == EINVAL, "null stack");
    expect(strcmp(ctrl_kind_name(CTRL_KEY), "KEY") == 0, "kind name");
    expect(strcmp(ctrl_kind_name(99), "?") == 0, "bad kind name");
}

static void test_nest(void)
{
    ctrl_target parent[1];
    ctrl_target child[2];
    int parent_order[1];
    int child_order[2];
    ctrl_stack outer, inner;
    ctrl_focus focus;
    ctrl_event ev;
    log L;
    target_set(&child[0], 5, 4, 6, 10, 10, 1);
    target_set(&child[1], 7, 4, 6, 10, 10, 2);
    stack_set(&inner, child, child_order, 2, 40, 40);
    target_set(&parent[0], 3, 20, 30, 40, 40, 1);
    parent[0].kids = &inner;
    parent[0].nest = ctrl_nest;
    stack_set(&outer, parent, parent_order, 1, 100, 100);
    focus.id = 0;
    ctrl_event_button(&ev, 25, 38, 272, 1);
    ev.serial = 4;
    expect(route(&outer, &focus, &ev, &L) == 7, "nested hit is the nearer child");
    expect(L.n == 3, "nested focus pair plus button");
    expect(L.e[0].id == 0 && L.e[0].kind == CTRL_FOCUS && L.e[0].state == CTRL_LEAVE, "leave root backdrop");
    expect(L.e[0].x == 25 && L.e[0].y == 38, "leave is in output coordinates");
    expect(L.e[1].id == 7 && L.e[1].state == CTRL_ENTER && L.e[1].x == 1 && L.e[1].y == 2,
           "enter the child in its local coordinates");
    expect(L.e[2].id == 7 && L.e[2].kind == CTRL_BUTTON && L.e[2].x == 1 && L.e[2].y == 2,
           "button is in the child");
    expect(focus.id == 7, "click focused the child");
    ctrl_event_key(&ev, 30, 1, CTRL_MOD_CTRL);
    expect(route(&outer, &focus, &ev, &L) == 7, "key finds the nested focus");
    expect(L.n == 1 && L.e[0].id == 7 && L.e[0].kind == CTRL_KEY && L.e[0].mods == CTRL_MOD_CTRL,
           "only the child receives the key");
    ctrl_event_motion(&ev, 21, 31);
    expect(route(&outer, &focus, &ev, &L) == 3, "empty parent area is the parent");
    expect(L.n == 1 && L.e[0].id == 3 && L.e[0].x == 1 && L.e[0].y == 1, "parent local, not the child");
    expect(focus.id == 7, "motion did not steal the child's focus");
    parent[0].nest = 0;
    ctrl_event_motion(&ev, 25, 38);
    expect(route(&outer, &focus, &ev, &L) == 3, "without the hook the parent keeps the event");
    expect(L.e[0].id == 3 && L.e[0].x == 5 && L.e[0].y == 8, "parent local of the child point");
    parent[0].nest = ctrl_nest;
    ctrl_event_button(&ev, 21, 31, 272, 1);
    expect(route(&outer, &focus, &ev, &L) == 3, "press on the parent");
    expect(L.e[0].id == 7 && L.e[0].state == CTRL_LEAVE, "child loses focus");
    expect(L.e[1].id == 3 && L.e[1].state == CTRL_ENTER, "parent gains focus");
    expect(focus.id == 3, "focus is the parent");
    ctrl_event_key(&ev, 31, 1, 0);
    expect(route(&outer, &focus, &ev, &L) == 3 && L.e[0].id == 3, "key now to the parent");
    ctrl_event_button(&ev, 0, 0, 272, 1);
    expect(route(&outer, &focus, &ev, &L) == 0, "outside is the backdrop");
    expect(L.e[2].id == 0 && L.e[2].kind == CTRL_BUTTON, "backdrop got the press");
    expect(focus.id == 0, "backdrop focused");
}

static void test_order_is_cached(void)
{
    ctrl_target items[2];
    int order[2];
    ctrl_stack st;
    int lx, ly;
    target_set(&items[0], 1, 0, 0, 10, 10, 1);
    target_set(&items[1], 2, 0, 0, 10, 10, 2);
    stack_set(&st, items, order, 2, 10, 10);
    expect(ctrl_hit(&st, 1, 1, &lx, &ly) == 2, "cached top");
    items[0].z = 9;
    expect(ctrl_hit(&st, 1, 1, &lx, &ly) == 2, "z changed, order did not");
    expect(ctrl_order(&st) == 0, "rebuild");
    expect(ctrl_hit(&st, 1, 1, &lx, &ly) == 1, "rebuild sees the new top");
    expect(ctrl_order(0) < 0 && errno == EINVAL, "order rejects null");
}

static void test_seat_and_source(void)
{
    ctrl_seat seat;
    ctrl_event ev, got;
    ctrl_queue q;
    ctrl_source src;
    ctrl_focus focus;
    ctrl_target items[1];
    int order[1];
    ctrl_stack st;
    log L;
    int i, rc;
    ctrl_seat_init(&seat);
    ctrl_seat_key(&seat, &ev, CTRL_KEY_LEFTSHIFT, 1, 1);
    expect(ev.mods == CTRL_MOD_SHIFT && ev.state == CTRL_PRESSED, "shift press is in the mask");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_LEFTSHIFT, 1, 2);
    expect(ev.mods == CTRL_MOD_SHIFT && seat.mods == CTRL_MOD_SHIFT, "repeat does not stick");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_RIGHTSHIFT, 1, 3);
    ctrl_seat_key(&seat, &ev, CTRL_KEY_LEFTSHIFT, 0, 4);
    expect(ev.mods == CTRL_MOD_SHIFT, "release still reports the mask");
    expect(seat.mods == CTRL_MOD_SHIFT, "the other shift remains");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_RIGHTSHIFT, 0, 5);
    expect(seat.mods == 0, "both shifts up");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_LEFTCTRL, 1, 6);
    ctrl_seat_motion(&seat, &ev, 4, 5, 7);
    expect(ev.kind == CTRL_MOTION && ev.x == 4 && ev.y == 5 && ev.mods == CTRL_MOD_CTRL, "motion carries mods");
    ctrl_seat_button(&seat, &ev, 272, 1, 8);
    expect(ev.kind == CTRL_BUTTON && ev.x == 4 && ev.y == 5 && ev.button == 272, "button uses the seat position");
    ctrl_seat_key(&seat, &ev, 30, 1, 9);
    expect(ev.kind == CTRL_KEY && ev.keycode == 30 && ev.mods == CTRL_MOD_CTRL, "letter keeps ctrl");
    ctrl_seat_note(&seat, CTRL_KEY_LEFTALT, 1);
    expect(seat.mods == (CTRL_MOD_CTRL | CTRL_MOD_ALT), "noted alt");
    ctrl_seat_lift(&seat);
    expect(seat.mods == 0 && seat.down == 0, "leave lifts modifiers");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_LEFTMETA, 1, 1);
    expect(ev.mods == CTRL_MOD_LOGO, "logo");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_RIGHTALT, 1, 1);
    expect(ev.mods == (CTRL_MOD_LOGO | CTRL_MOD_ALT), "alt and logo");
    ctrl_seat_key(&seat, &ev, CTRL_KEY_RIGHTCTRL, 1, 1);
    expect((ev.mods & CTRL_MOD_CTRL) != 0, "right ctrl");

    ctrl_queue_init(&q);
    ctrl_event_axis(&ev, 1, 2, CTRL_AXIS_HORIZONTAL, 512, 0);
    expect(ctrl_queue_push(&q, &ev) == 0, "push axis");
    expect(ctrl_queue_note_discrete(&q, CTRL_AXIS_HORIZONTAL, 2) == 1, "patch discrete");
    expect(ctrl_queue_pull(&q, &got) == 1 && got.discrete == 2 && got.value == 512, "pull patched axis");
    expect(ctrl_queue_pull(&q, &got) == 0, "empty");
    ctrl_event_motion(&ev, 0, 0);
    for (i = 0; i < CTRL_QUEUE_CAP; ++i) {
        ev.serial = (unsigned)i;
        expect(ctrl_queue_push(&q, &ev) == 0, "fill");
    }
    errno = 0;
    expect(ctrl_queue_push(&q, &ev) < 0 && errno == ENOSPC, "queue is fixed");
    expect(q.n == CTRL_QUEUE_CAP, "full push did not drop the old");
    ctrl_source_queue(&src, &q, "gnome-host");
    expect(strcmp(src.name, "gnome-host") == 0, "source name");
    rc = src.pull(&src, &got);
    expect(rc == 1 && got.serial == 0, "source pulls the oldest");
    expect(ctrl_queue_push(&q, &ev) == 0, "space after a pull");
    while (src.pull(&src, &got) == 1) {
    }
    expect(q.n == 0, "drained");
    src.close(&src);
    expect(ctrl_queue_push(0, &ev) < 0 && errno == EINVAL, "null push");

    target_set(&items[0], 1, 0, 0, 10, 10, 1);
    stack_set(&st, items, order, 1, 10, 10);
    focus.id = 0;
    ctrl_queue_init(&q);
    ctrl_source_queue(&src, &q, "gnome-host");
    ctrl_seat_init(&seat);
    ctrl_seat_motion(&seat, &ev, 2, 3, 1);
    expect(ctrl_queue_push(&q, &ev) == 0, "stream motion");
    ctrl_seat_button(&seat, &ev, 272, 1, 2);
    expect(ctrl_queue_push(&q, &ev) == 0, "stream press");
    ctrl_seat_key(&seat, &ev, 30, 1, 3);
    expect(ctrl_queue_push(&q, &ev) == 0, "stream key");
    ctrl_seat_focus(&seat, &ev, 0, 4);
    expect(ctrl_queue_push(&q, &ev) == 0, "stream window leave");
    expect(src.pull(&src, &got) == 1, "pull motion");
    expect(route(&st, &focus, &got, &L) == 1 && focus.id == 0 && L.e[0].x == 2, "stream motion routed");
    expect(src.pull(&src, &got) == 1, "pull press");
    expect(route(&st, &focus, &got, &L) == 1 && focus.id == 1, "stream press focused");
    expect(L.e[0].state == CTRL_LEAVE && L.e[1].state == CTRL_ENTER && L.e[2].kind == CTRL_BUTTON,
           "stream focus order");
    expect(src.pull(&src, &got) == 1, "pull key");
    expect(route(&st, &focus, &got, &L) == 1 && L.n == 1 && L.e[0].key == 30, "stream key to focus");
    expect(src.pull(&src, &got) == 1 && got.kind == CTRL_FOCUS && got.state == CTRL_LEAVE, "pull leave");
    expect(route(&st, &focus, &got, &L) == 1 && focus.id == 1, "window leave keeps the panel");
    expect(L.n == 1 && L.e[0].kind == CTRL_FOCUS && L.e[0].id == 1, "leave delivered to the panel");

    errno = 0;
    expect(ctrl_source_libinput_open(&src, "seat0") < 0 && errno == ENOTSUP, "libinput stub");
}

static void bench_deliver(const ctrl_target *t, const ctrl_event *ev, void *user)
{
    (void)ev;
    (void)user;
    bench_id = t->id;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static double bench_once(const ctrl_stack *st, ctrl_focus *focus, ctrl_event *ev, int iters)
{
    int i;
    double t0, t1;
    t0 = now_s();
    for (i = 0; i < iters; ++i)
        bench_id = ctrl_dispatch(st, focus, ev, bench_deliver, 0);
    t1 = now_s();
    return (t1 - t0) / (double)iters * 1e9;
}

static double bench_best(const ctrl_stack *st, ctrl_focus *focus, ctrl_event *ev, int iters)
{
    int r;
    double best = 0, ns;
    bench_once(st, focus, ev, iters / 10);
    for (r = 0; r < 3; ++r) {
        ns = bench_once(st, focus, ev, iters);
        if (r == 0 || ns < best) best = ns;
    }
    return best;
}

static void test_bench(void)
{
    enum { N = 64, ITER = 1000000 };
    ctrl_target stacked[N], tiled[N];
    int stacked_order[N], tiled_order[N];
    ctrl_stack stack, tile;
    ctrl_focus focus;
    ctrl_event ev;
    int i;
    double top_ns, last_ns, miss_ns;
    for (i = 0; i < N; ++i) {
        target_set(&stacked[i], i + 1, 0, 0, 100, 100, i);
        target_set(&tiled[i], i + 1, i, 0, 1, 1, i);
    }
    stack_set(&stack, stacked, stacked_order, N, 100, 100);
    stack_set(&tile, tiled, tiled_order, N, N, 1);
    focus.id = 0;
    ctrl_event_motion(&ev, 1, 1);
    expect(ctrl_dispatch(&stack, &focus, &ev, bench_deliver, 0) == N, "64 top hit");
    expect(bench_id == N, "deliver saw the top panel");
    ctrl_event_motion(&ev, 0, 0);
    expect(ctrl_dispatch(&tile, &focus, &ev, bench_deliver, 0) == 1, "64 last hit");
    expect(bench_id == 1, "deliver saw the bottom panel");
    ctrl_event_motion(&ev, -1, -1);
    expect(ctrl_dispatch(&stack, &focus, &ev, bench_deliver, 0) == 0, "64 miss");
    expect(bench_id == 0, "deliver saw the backdrop");
    focus.id = 0;
    ctrl_event_motion(&ev, 1, 1);
    top_ns = bench_best(&stack, &focus, &ev, ITER);
    ctrl_event_motion(&ev, 0, 0);
    last_ns = bench_best(&tile, &focus, &ev, ITER);
    ctrl_event_motion(&ev, -1, -1);
    miss_ns = bench_best(&stack, &focus, &ev, ITER);
    expect(bench_id == 0, "bench miss stayed on the backdrop");
    expect(focus.id == 0, "bench motion did not focus");
    printf("ctrl bench 64 panels, %d events, best of 3: top %.1f ns, last %.1f ns, miss %.1f ns\n",
           ITER, top_ns, last_ns, miss_ns);
}

int main(void)
{
    test_hit_and_z();
    test_local_focus_and_key();
    test_nest();
    test_order_is_cached();
    test_seat_and_source();
    test_bench();
    if (fails) {
        fprintf(stderr, "ctrl: %d failed\n", fails);
        return 1;
    }
    printf("ctrl: all ok\n");
    return 0;
}
