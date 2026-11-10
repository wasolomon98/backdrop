/* tiller.c -- hit-test, focus, and a fixed input queue.
 * No allocation on the route. The order index is built by tiller_order. */

#include "tiller.h"

#include <errno.h>
#include <string.h>

static int contains(const tiller_target *t, int x, int y)
{
    if (!t->mapped || t->w < 1 || t->h < 1) return 0;
    /* Half-open. A negative delta becomes a large unsigned and misses. */
    return (unsigned)(x - t->x) < (unsigned)t->w &&
           (unsigned)(y - t->y) < (unsigned)t->h;
}

static int find_leaf(const tiller_stack *st, int x, int y,
                     const tiller_target **leaf, int *lx, int *ly)
{
    int i;
    if (!st || st->n < 0) return 0;
    if (st->n > 0 && (!st->items || !st->order)) return 0;
    for (i = 0; i < st->n; ++i) {
        const tiller_target *t = &st->items[st->order[i]];
        int nx, ny;
        const tiller_target *child;
        int cx, cy;
        if (!contains(t, x, y)) continue;
        nx = x - t->x;
        ny = y - t->y;
        child = 0;
        cx = 0;
        cy = 0;
        if (t->nest && t->nest(t, nx, ny, &child, &cx, &cy) && child) {
            *leaf = child;
            *lx = cx;
            *ly = cy;
            return 1;
        }
        *leaf = t;
        *lx = nx;
        *ly = ny;
        return 1;
    }
    return 0;
}

static int find_in(const tiller_stack *st, int id, int ax, int ay,
                   const tiller_target **out, int *ox, int *oy)
{
    int i;
    if (!st || st->n < 1 || !st->items) return 0;
    for (i = 0; i < st->n; ++i) {
        const tiller_target *t = &st->items[i];
        if (t->id == id) {
            *out = t;
            *ox = ax + t->x;
            *oy = ay + t->y;
            return 1;
        }
        if (t->kids && find_in(t->kids, id, ax + t->x, ay + t->y, out, ox, oy))
            return 1;
    }
    return 0;
}

static int locate(const tiller_stack *st, int id, const tiller_target **out, int *ox, int *oy)
{
    if (find_in(st, id, 0, 0, out, ox, oy)) return 1;
    if (id == st->backdrop.id) {
        *out = &st->backdrop;
        *ox = st->backdrop.x;
        *oy = st->backdrop.y;
        return 1;
    }
    return 0;
}

int tiller_nest(const tiller_target *self, int x, int y,
              const tiller_target **leaf, int *lx, int *ly)
{
    if (!self || !self->kids || !leaf || !lx || !ly) return 0;
    return find_leaf(self->kids, x, y, leaf, lx, ly);
}

static int above(const tiller_target *a, const tiller_target *b)
{
    if (a->z != b->z) return a->z > b->z;
    return a->id > b->id;
}

int tiller_order(tiller_stack *st)
{
    int i, j;
    if (!st || st->n < 0 || (st->n > 0 && (!st->items || !st->order))) {
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < st->n; ++i) st->order[i] = i;
    for (i = 1; i < st->n; ++i) {
        int key = st->order[i];
        j = i;
        while (j > 0 && above(&st->items[key], &st->items[st->order[j - 1]])) {
            st->order[j] = st->order[j - 1];
            --j;
        }
        st->order[j] = key;
    }
    return 0;
}

int tiller_hit(const tiller_stack *st, int x, int y, int *lx, int *ly)
{
    const tiller_target *leaf = 0;
    int ax = x, ay = y, id = 0;
    if (!st) return 0;
    if (find_leaf(st, x, y, &leaf, &ax, &ay)) id = leaf->id;
    else {
        ax = x - st->backdrop.x;
        ay = y - st->backdrop.y;
        id = st->backdrop.id;
    }
    if (lx) *lx = ax;
    if (ly) *ly = ay;
    return id;
}

static void send_focus(const tiller_stack *st, int id, int entered, int x, int y,
                       unsigned mods, unsigned serial, tiller_deliver fn, void *user)
{
    const tiller_target *t;
    int ox, oy;
    tiller_event ev;
    if (!locate(st, id, &t, &ox, &oy)) return;
    tiller_event_focus(&ev, entered);
    ev.x = x - ox;
    ev.y = y - oy;
    ev.mods = mods;
    ev.serial = serial;
    fn(t, &ev, user);
}

static int on_pointer(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                      tiller_deliver fn, void *user)
{
    const tiller_target *leaf = 0;
    tiller_event local;
    int lx, ly, id;
    lx = ev->x;
    ly = ev->y;
    if (find_leaf(st, ev->x, ev->y, &leaf, &lx, &ly)) {
        id = leaf->id;
    } else {
        leaf = &st->backdrop;
        id = st->backdrop.id;
        lx = ev->x - st->backdrop.x;
        ly = ev->y - st->backdrop.y;
    }
    if (ev->kind == TILLER_BUTTON && ev->state == TILLER_PRESSED && id != focus->id) {
        send_focus(st, focus->id, TILLER_LEAVE, ev->x, ev->y, ev->mods, ev->serial, fn, user);
        focus->id = id;
        send_focus(st, id, TILLER_ENTER, ev->x, ev->y, ev->mods, ev->serial, fn, user);
    }
    local = *ev;
    local.x = lx;
    local.y = ly;
    fn(leaf, &local, user);
    return id;
}

static int on_key(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                  tiller_deliver fn, void *user)
{
    const tiller_target *t;
    int ox, oy, id;
    id = focus->id;
    if (!locate(st, id, &t, &ox, &oy)) {
        t = &st->backdrop;
        id = st->backdrop.id;
        focus->id = id;
    }
    (void)ox;
    (void)oy;
    fn(t, ev, user);
    return id;
}

static int on_source_focus(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                           tiller_deliver fn, void *user)
{
    const tiller_target *t;
    int ox, oy, id;
    id = focus->id;
    if (!locate(st, id, &t, &ox, &oy)) {
        t = &st->backdrop;
        id = st->backdrop.id;
    }
    (void)ox;
    (void)oy;
    fn(t, ev, user);
    return id;
}

static int on_MOTION(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                     tiller_deliver fn, void *user)
{
    return on_pointer(st, focus, ev, fn, user);
}

static int on_BUTTON(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                     tiller_deliver fn, void *user)
{
    return on_pointer(st, focus, ev, fn, user);
}

static int on_AXIS(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                  tiller_deliver fn, void *user)
{
    return on_pointer(st, focus, ev, fn, user);
}

static int on_KEY(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                  tiller_deliver fn, void *user)
{
    return on_key(st, focus, ev, fn, user);
}

static int on_FOCUS(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                    tiller_deliver fn, void *user)
{
    return on_source_focus(st, focus, ev, fn, user);
}

int tiller_dispatch(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                  tiller_deliver fn, void *user)
{
    if (!st || !focus || !ev || !fn || st->n < 0 || (st->n > 0 && (!st->items || !st->order))) {
        errno = EINVAL;
        return -1;
    }
    switch (ev->kind) {
#define TILLER_DISPATCH_X(name) \
    case TILLER_##name: return on_##name(st, focus, ev, fn, user);
        TILLER_KINDS(TILLER_DISPATCH_X)
#undef TILLER_DISPATCH_X
    default:
        errno = EINVAL;
        return -1;
    }
}

const char *tiller_kind_name(int kind)
{
    static const char *const names[] = {
#define TILLER_NAME_X(name) #name,
        TILLER_KINDS(TILLER_NAME_X)
#undef TILLER_NAME_X
    };
    if (kind < 0 || kind >= TILLER_KIND_COUNT) return "?";
    return names[kind];
}

void tiller_event_motion(tiller_event *ev, int x, int y)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = TILLER_MOTION;
    ev->x = x;
    ev->y = y;
}

void tiller_event_button(tiller_event *ev, int x, int y, unsigned button, int pressed)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = TILLER_BUTTON;
    ev->state = pressed ? TILLER_PRESSED : TILLER_RELEASED;
    ev->x = x;
    ev->y = y;
    ev->button = button;
}

void tiller_event_axis(tiller_event *ev, int x, int y, unsigned axis, int value, int discrete)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = TILLER_AXIS;
    ev->x = x;
    ev->y = y;
    ev->axis = axis;
    ev->value = value;
    ev->discrete = discrete;
}

void tiller_event_key(tiller_event *ev, unsigned keycode, int pressed, unsigned mods)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = TILLER_KEY;
    ev->state = pressed ? TILLER_PRESSED : TILLER_RELEASED;
    ev->keycode = keycode;
    ev->mods = mods;
}

void tiller_event_focus(tiller_event *ev, int entered)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = TILLER_FOCUS;
    ev->state = entered ? TILLER_ENTER : TILLER_LEAVE;
}

static unsigned mod_flag(unsigned keycode)
{
    switch (keycode) {
    case TILLER_KEY_LEFTSHIFT: return 1u << 0;
    case TILLER_KEY_RIGHTSHIFT: return 1u << 1;
    case TILLER_KEY_LEFTCTRL: return 1u << 2;
    case TILLER_KEY_RIGHTCTRL: return 1u << 3;
    case TILLER_KEY_LEFTALT: return 1u << 4;
    case TILLER_KEY_RIGHTALT: return 1u << 5;
    case TILLER_KEY_LEFTMETA: return 1u << 6;
    case TILLER_KEY_RIGHTMETA: return 1u << 7;
    default: return 0;
    }
}

static unsigned mods_of(unsigned down)
{
    unsigned m = 0;
    if (down & 0x03u) m |= TILLER_MOD_SHIFT;
    if (down & 0x0cu) m |= TILLER_MOD_CTRL;
    if (down & 0x30u) m |= TILLER_MOD_ALT;
    if (down & 0xc0u) m |= TILLER_MOD_LOGO;
    return m;
}

void tiller_seat_init(tiller_seat *seat)
{
    if (!seat) return;
    memset(seat, 0, sizeof *seat);
}

void tiller_seat_lift(tiller_seat *seat)
{
    if (!seat) return;
    seat->down = 0;
    seat->mods = 0;
}

void tiller_seat_note(tiller_seat *seat, unsigned keycode, int pressed)
{
    unsigned flag;
    if (!seat) return;
    flag = mod_flag(keycode);
    if (!flag) return;
    if (pressed) seat->down |= flag;
    else seat->down &= ~flag;
    seat->mods = mods_of(seat->down);
}

void tiller_seat_motion(tiller_seat *seat, tiller_event *ev, int x, int y, unsigned serial)
{
    if (!seat || !ev) return;
    seat->x = x;
    seat->y = y;
    tiller_event_motion(ev, x, y);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void tiller_seat_button(tiller_seat *seat, tiller_event *ev, unsigned button, int pressed,
                      unsigned serial)
{
    if (!seat || !ev) return;
    tiller_event_button(ev, seat->x, seat->y, button, pressed);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void tiller_seat_axis(tiller_seat *seat, tiller_event *ev, unsigned axis, int value, int discrete,
                    unsigned serial)
{
    if (!seat || !ev) return;
    tiller_event_axis(ev, seat->x, seat->y, axis, value, discrete);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void tiller_seat_key(tiller_seat *seat, tiller_event *ev, unsigned keycode, int pressed,
                   unsigned serial)
{
    unsigned flag;
    if (!seat || !ev) return;
    flag = mod_flag(keycode);
    if (flag && pressed) {
        seat->down |= flag;
        seat->mods = mods_of(seat->down);
    }
    tiller_event_key(ev, keycode, pressed, seat->mods);
    ev->x = seat->x;
    ev->y = seat->y;
    ev->serial = serial;
    if (flag && !pressed) {
        seat->down &= ~flag;
        seat->mods = mods_of(seat->down);
    }
}

void tiller_seat_focus(tiller_seat *seat, tiller_event *ev, int entered, unsigned serial)
{
    if (!seat || !ev) return;
    tiller_event_focus(ev, entered);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void tiller_queue_init(tiller_queue *q)
{
    if (!q) return;
    memset(q, 0, sizeof *q);
}

int tiller_queue_push(tiller_queue *q, const tiller_event *ev)
{
    int i;
    if (!q || !ev) {
        errno = EINVAL;
        return -1;
    }
    if (q->n >= TILLER_QUEUE_CAP) {
        errno = ENOSPC;
        return -1;
    }
    i = (q->head + q->n) % TILLER_QUEUE_CAP;
    q->ev[i] = *ev;
    q->n += 1;
    return 0;
}

int tiller_queue_pull(tiller_queue *q, tiller_event *ev)
{
    if (!q || !ev) {
        errno = EINVAL;
        return -1;
    }
    if (q->n == 0) return 0;
    *ev = q->ev[q->head];
    q->head += 1;
    if (q->head == TILLER_QUEUE_CAP) q->head = 0;
    q->n -= 1;
    return 1;
}

int tiller_queue_note_discrete(tiller_queue *q, unsigned axis, int discrete)
{
    int i;
    tiller_event *ev;
    if (!q || q->n < 1) return 0;
    i = q->head + q->n - 1;
    if (i >= TILLER_QUEUE_CAP) i -= TILLER_QUEUE_CAP;
    ev = &q->ev[i];
    if (ev->kind != TILLER_AXIS || ev->axis != axis) return 0;
    ev->discrete = discrete;
    return 1;
}

static int queue_pull(tiller_source *src, tiller_event *ev)
{
    if (!src) {
        errno = EINVAL;
        return -1;
    }
    return tiller_queue_pull(src->user, ev);
}

static void queue_close(tiller_source *src)
{
    (void)src;
}

void tiller_source_queue(tiller_source *src, tiller_queue *q, const char *name)
{
    if (!src) return;
    src->name = name ? name : "queue";
    src->pull = queue_pull;
    src->close = queue_close;
    src->user = q;
}
