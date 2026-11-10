/* ctrl.c -- hit-test, focus, and a fixed input queue.
 * No allocation on the route. The order index is built by ctrl_order. */

#include "ctrl.h"

#include <errno.h>
#include <string.h>

static int contains(const ctrl_target *t, int x, int y)
{
    if (!t->mapped || t->w < 1 || t->h < 1) return 0;
    /* Half-open. A negative delta becomes a large unsigned and misses. */
    return (unsigned)(x - t->x) < (unsigned)t->w &&
           (unsigned)(y - t->y) < (unsigned)t->h;
}

static int find_leaf(const ctrl_stack *st, int x, int y,
                     const ctrl_target **leaf, int *lx, int *ly)
{
    int i;
    if (!st || st->n < 0) return 0;
    if (st->n > 0 && (!st->items || !st->order)) return 0;
    for (i = 0; i < st->n; ++i) {
        const ctrl_target *t = &st->items[st->order[i]];
        int nx, ny;
        const ctrl_target *child;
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

static int find_in(const ctrl_stack *st, int id, int ax, int ay,
                   const ctrl_target **out, int *ox, int *oy)
{
    int i;
    if (!st || st->n < 1 || !st->items) return 0;
    for (i = 0; i < st->n; ++i) {
        const ctrl_target *t = &st->items[i];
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

static int locate(const ctrl_stack *st, int id, const ctrl_target **out, int *ox, int *oy)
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

int ctrl_nest(const ctrl_target *self, int x, int y,
              const ctrl_target **leaf, int *lx, int *ly)
{
    if (!self || !self->kids || !leaf || !lx || !ly) return 0;
    return find_leaf(self->kids, x, y, leaf, lx, ly);
}

static int above(const ctrl_target *a, const ctrl_target *b)
{
    if (a->z != b->z) return a->z > b->z;
    return a->id > b->id;
}

int ctrl_order(ctrl_stack *st)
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

int ctrl_hit(const ctrl_stack *st, int x, int y, int *lx, int *ly)
{
    const ctrl_target *leaf = 0;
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

static void send_focus(const ctrl_stack *st, int id, int entered, int x, int y,
                       unsigned mods, unsigned serial, ctrl_deliver fn, void *user)
{
    const ctrl_target *t;
    int ox, oy;
    ctrl_event ev;
    if (!locate(st, id, &t, &ox, &oy)) return;
    ctrl_event_focus(&ev, entered);
    ev.x = x - ox;
    ev.y = y - oy;
    ev.mods = mods;
    ev.serial = serial;
    fn(t, &ev, user);
}

static int on_pointer(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                      ctrl_deliver fn, void *user)
{
    const ctrl_target *leaf = 0;
    ctrl_event local;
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
    if (ev->kind == CTRL_BUTTON && ev->state == CTRL_PRESSED && id != focus->id) {
        send_focus(st, focus->id, CTRL_LEAVE, ev->x, ev->y, ev->mods, ev->serial, fn, user);
        focus->id = id;
        send_focus(st, id, CTRL_ENTER, ev->x, ev->y, ev->mods, ev->serial, fn, user);
    }
    local = *ev;
    local.x = lx;
    local.y = ly;
    fn(leaf, &local, user);
    return id;
}

static int on_key(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                  ctrl_deliver fn, void *user)
{
    const ctrl_target *t;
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

static int on_source_focus(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                           ctrl_deliver fn, void *user)
{
    const ctrl_target *t;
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

static int on_MOTION(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                     ctrl_deliver fn, void *user)
{
    return on_pointer(st, focus, ev, fn, user);
}

static int on_BUTTON(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                     ctrl_deliver fn, void *user)
{
    return on_pointer(st, focus, ev, fn, user);
}

static int on_AXIS(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                  ctrl_deliver fn, void *user)
{
    return on_pointer(st, focus, ev, fn, user);
}

static int on_KEY(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                  ctrl_deliver fn, void *user)
{
    return on_key(st, focus, ev, fn, user);
}

static int on_FOCUS(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                    ctrl_deliver fn, void *user)
{
    return on_source_focus(st, focus, ev, fn, user);
}

int ctrl_dispatch(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                  ctrl_deliver fn, void *user)
{
    if (!st || !focus || !ev || !fn || st->n < 0 || (st->n > 0 && (!st->items || !st->order))) {
        errno = EINVAL;
        return -1;
    }
    switch (ev->kind) {
#define CTRL_DISPATCH_X(name) \
    case CTRL_##name: return on_##name(st, focus, ev, fn, user);
        CTRL_KINDS(CTRL_DISPATCH_X)
#undef CTRL_DISPATCH_X
    default:
        errno = EINVAL;
        return -1;
    }
}

const char *ctrl_kind_name(int kind)
{
    static const char *const names[] = {
#define CTRL_NAME_X(name) #name,
        CTRL_KINDS(CTRL_NAME_X)
#undef CTRL_NAME_X
    };
    if (kind < 0 || kind >= CTRL_KIND_COUNT) return "?";
    return names[kind];
}

void ctrl_event_motion(ctrl_event *ev, int x, int y)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = CTRL_MOTION;
    ev->x = x;
    ev->y = y;
}

void ctrl_event_button(ctrl_event *ev, int x, int y, unsigned button, int pressed)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = CTRL_BUTTON;
    ev->state = pressed ? CTRL_PRESSED : CTRL_RELEASED;
    ev->x = x;
    ev->y = y;
    ev->button = button;
}

void ctrl_event_axis(ctrl_event *ev, int x, int y, unsigned axis, int value, int discrete)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = CTRL_AXIS;
    ev->x = x;
    ev->y = y;
    ev->axis = axis;
    ev->value = value;
    ev->discrete = discrete;
}

void ctrl_event_key(ctrl_event *ev, unsigned keycode, int pressed, unsigned mods)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = CTRL_KEY;
    ev->state = pressed ? CTRL_PRESSED : CTRL_RELEASED;
    ev->keycode = keycode;
    ev->mods = mods;
}

void ctrl_event_focus(ctrl_event *ev, int entered)
{
    if (!ev) return;
    memset(ev, 0, sizeof *ev);
    ev->kind = CTRL_FOCUS;
    ev->state = entered ? CTRL_ENTER : CTRL_LEAVE;
}

static unsigned mod_flag(unsigned keycode)
{
    switch (keycode) {
    case CTRL_KEY_LEFTSHIFT: return 1u << 0;
    case CTRL_KEY_RIGHTSHIFT: return 1u << 1;
    case CTRL_KEY_LEFTCTRL: return 1u << 2;
    case CTRL_KEY_RIGHTCTRL: return 1u << 3;
    case CTRL_KEY_LEFTALT: return 1u << 4;
    case CTRL_KEY_RIGHTALT: return 1u << 5;
    case CTRL_KEY_LEFTMETA: return 1u << 6;
    case CTRL_KEY_RIGHTMETA: return 1u << 7;
    default: return 0;
    }
}

static unsigned mods_of(unsigned down)
{
    unsigned m = 0;
    if (down & 0x03u) m |= CTRL_MOD_SHIFT;
    if (down & 0x0cu) m |= CTRL_MOD_CTRL;
    if (down & 0x30u) m |= CTRL_MOD_ALT;
    if (down & 0xc0u) m |= CTRL_MOD_LOGO;
    return m;
}

void ctrl_seat_init(ctrl_seat *seat)
{
    if (!seat) return;
    memset(seat, 0, sizeof *seat);
}

void ctrl_seat_lift(ctrl_seat *seat)
{
    if (!seat) return;
    seat->down = 0;
    seat->mods = 0;
}

void ctrl_seat_note(ctrl_seat *seat, unsigned keycode, int pressed)
{
    unsigned flag;
    if (!seat) return;
    flag = mod_flag(keycode);
    if (!flag) return;
    if (pressed) seat->down |= flag;
    else seat->down &= ~flag;
    seat->mods = mods_of(seat->down);
}

void ctrl_seat_motion(ctrl_seat *seat, ctrl_event *ev, int x, int y, unsigned serial)
{
    if (!seat || !ev) return;
    seat->x = x;
    seat->y = y;
    ctrl_event_motion(ev, x, y);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void ctrl_seat_button(ctrl_seat *seat, ctrl_event *ev, unsigned button, int pressed,
                      unsigned serial)
{
    if (!seat || !ev) return;
    ctrl_event_button(ev, seat->x, seat->y, button, pressed);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void ctrl_seat_axis(ctrl_seat *seat, ctrl_event *ev, unsigned axis, int value, int discrete,
                    unsigned serial)
{
    if (!seat || !ev) return;
    ctrl_event_axis(ev, seat->x, seat->y, axis, value, discrete);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void ctrl_seat_key(ctrl_seat *seat, ctrl_event *ev, unsigned keycode, int pressed,
                   unsigned serial)
{
    unsigned flag;
    if (!seat || !ev) return;
    flag = mod_flag(keycode);
    if (flag && pressed) {
        seat->down |= flag;
        seat->mods = mods_of(seat->down);
    }
    ctrl_event_key(ev, keycode, pressed, seat->mods);
    ev->x = seat->x;
    ev->y = seat->y;
    ev->serial = serial;
    if (flag && !pressed) {
        seat->down &= ~flag;
        seat->mods = mods_of(seat->down);
    }
}

void ctrl_seat_focus(ctrl_seat *seat, ctrl_event *ev, int entered, unsigned serial)
{
    if (!seat || !ev) return;
    ctrl_event_focus(ev, entered);
    ev->mods = seat->mods;
    ev->serial = serial;
}

void ctrl_queue_init(ctrl_queue *q)
{
    if (!q) return;
    memset(q, 0, sizeof *q);
}

int ctrl_queue_push(ctrl_queue *q, const ctrl_event *ev)
{
    int i;
    if (!q || !ev) {
        errno = EINVAL;
        return -1;
    }
    if (q->n >= CTRL_QUEUE_CAP) {
        errno = ENOSPC;
        return -1;
    }
    i = (q->head + q->n) % CTRL_QUEUE_CAP;
    q->ev[i] = *ev;
    q->n += 1;
    return 0;
}

int ctrl_queue_pull(ctrl_queue *q, ctrl_event *ev)
{
    if (!q || !ev) {
        errno = EINVAL;
        return -1;
    }
    if (q->n == 0) return 0;
    *ev = q->ev[q->head];
    q->head += 1;
    if (q->head == CTRL_QUEUE_CAP) q->head = 0;
    q->n -= 1;
    return 1;
}

int ctrl_queue_note_discrete(ctrl_queue *q, unsigned axis, int discrete)
{
    int i;
    ctrl_event *ev;
    if (!q || q->n < 1) return 0;
    i = q->head + q->n - 1;
    if (i >= CTRL_QUEUE_CAP) i -= CTRL_QUEUE_CAP;
    ev = &q->ev[i];
    if (ev->kind != CTRL_AXIS || ev->axis != axis) return 0;
    ev->discrete = discrete;
    return 1;
}

static int queue_pull(ctrl_source *src, ctrl_event *ev)
{
    if (!src) {
        errno = EINVAL;
        return -1;
    }
    return ctrl_queue_pull(src->user, ev);
}

static void queue_close(ctrl_source *src)
{
    (void)src;
}

void ctrl_source_queue(ctrl_source *src, ctrl_queue *q, const char *name)
{
    if (!src) return;
    src->name = name ? name : "queue";
    src->pull = queue_pull;
    src->close = queue_close;
    src->user = q;
}
