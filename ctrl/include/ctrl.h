#ifndef CTRL_H
#define CTRL_H

/* ctrl.h -- control routing.
 * Host-agnostic events, a pull source, and a top-to-bottom walk of the
 * panel stack. The compositor calls this. A later control-routing program
 * can replace the implementation. A panel still receives one ctrl_event,
 * in its own coordinates, through ctrl_deliver. This header is the contract.
 *
 * No Wayland, libinput, or DRM header is included here. Origin is the top
 * left of the coordinate space the event arrived in. Y grows down. A panel
 * rectangle is half-open: [x, x+w) by [y, y+h).
 *
 * ctrl_dispatch and the queue do not allocate. Call ctrl_order when a
 * stack's geometry or z changes, including a nested stack. The walk uses
 * that index and stops at the first hit. */

#include <stdint.h>

#define CTRL_KINDS(X) \
    X(MOTION)         \
    X(BUTTON)         \
    X(AXIS)           \
    X(KEY)            \
    X(FOCUS)

typedef enum ctrl_kind {
#define CTRL_KIND_X(name) CTRL_##name,
    CTRL_KINDS(CTRL_KIND_X)
#undef CTRL_KIND_X
    CTRL_KIND_COUNT
} ctrl_kind;

/* Button and key: RELEASED is up, PRESSED is down.
 * Focus uses the same two values: LEAVE is 0, ENTER is 1. */
enum {
    CTRL_RELEASED = 0,
    CTRL_PRESSED = 1,
    CTRL_LEAVE = 0,
    CTRL_ENTER = 1
};

/* Bits on ctrl_event.mods. Shift, Ctrl, Alt, Logo. */
enum {
    CTRL_MOD_SHIFT = 1u,
    CTRL_MOD_CTRL = 2u,
    CTRL_MOD_ALT = 4u,
    CTRL_MOD_LOGO = 8u
};

/* Linux evdev keycodes for the modifiers this package tracks.
 * wl_keyboard.key and a libinput key event already use these numbers.
 * The letter keys are not listed: they pass through as the raw code. */
enum {
    CTRL_KEY_LEFTCTRL = 29,
    CTRL_KEY_LEFTSHIFT = 42,
    CTRL_KEY_RIGHTSHIFT = 54,
    CTRL_KEY_LEFTALT = 56,
    CTRL_KEY_RIGHTCTRL = 97,
    CTRL_KEY_RIGHTALT = 100,
    CTRL_KEY_LEFTMETA = 125,
    CTRL_KEY_RIGHTMETA = 126
};

/* Matches wl_pointer.axis. value is a signed 24.8 fixed point: 256 per
 * surface pixel of scroll, the wl_fixed_t the host receives. A libinput
 * source converts to the same unit. discrete is the click count, or 0
 * when the source did not send one. */
enum {
    CTRL_AXIS_VERTICAL = 0,
    CTRL_AXIS_HORIZONTAL = 1
};

typedef struct ctrl_event {
    int kind;
    int state;
    int x, y;
    int value;
    int discrete;
    unsigned button;  /* evdev button, BTN_LEFT is 272; 0 if none */
    unsigned axis;
    unsigned keycode; /* evdev */
    unsigned mods;
    unsigned serial;
} ctrl_event;

typedef struct ctrl_stack ctrl_stack;
typedef struct ctrl_target ctrl_target;

/* Return 1 if a descendant should receive the event, and set *leaf to
 * that target and *lx,*ly to its local coordinates. Return 0 and the
 * panel itself receives the event. The hook does not deliver. Delivery
 * is only ctrl_deliver, so a replacement router does not change it.
 * ctrl_nest is the hook that walks self->kids with this same function. */
typedef int (*ctrl_nest_fn)(const ctrl_target *self, int x, int y,
                            const ctrl_target **leaf, int *lx, int *ly);

struct ctrl_target {
    int id;
    int x, y, w, h;
    int z; /* larger is nearer */
    int mapped;
    ctrl_stack *kids; /* child panels in this panel's local coordinates */
    ctrl_nest_fn nest;
    void *user;
};

/* items is the panel list, not including the backdrop. order has n ints,
 * indices into items, topmost first. Both are borrowed. backdrop receives
 * a pointer event when no panel contains it, and it receives keys when it
 * holds focus. Its id is 0 in the compositor. */
struct ctrl_stack {
    ctrl_target *items;
    int *order;
    int n;
    int w, h;
    ctrl_target backdrop;
};

typedef struct ctrl_focus {
    int id;
} ctrl_focus;

typedef void (*ctrl_deliver)(const ctrl_target *target, const ctrl_event *ev, void *user);

/* Sort order top to bottom. Equal z: the higher id is nearer. No allocation. */
int ctrl_order(ctrl_stack *st);

/* Panel id under x,y, or the backdrop id. Writes local coordinates when
 * lx and ly are non-NULL. order must be current. */
int ctrl_hit(const ctrl_stack *st, int x, int y, int *lx, int *ly);

/* Route one event. Pointer events (motion, button, axis) hit-test top to
 * bottom and are delivered in the hit panel's local coordinates. A button
 * press focuses that panel: focus leave to the old id, focus enter to the
 * new one, then the button. Motion and axis do not move focus. A release
 * does not move focus. A key is delivered to the focused panel and is not
 * hit-tested. A focus event from the source is forwarded to the focused
 * panel and does not change which panel is focused.
 * Returns the id that received the motion, button, axis, key, or source
 * focus event. Returns -1 and sets errno on a bad argument. */
int ctrl_dispatch(const ctrl_stack *st, ctrl_focus *focus, const ctrl_event *ev,
                  ctrl_deliver fn, void *user);

int ctrl_nest(const ctrl_target *self, int x, int y,
              const ctrl_target **leaf, int *lx, int *ly);

const char *ctrl_kind_name(int kind);

void ctrl_event_motion(ctrl_event *ev, int x, int y);
void ctrl_event_button(ctrl_event *ev, int x, int y, unsigned button, int pressed);
void ctrl_event_axis(ctrl_event *ev, int x, int y, unsigned axis, int value, int discrete);
void ctrl_event_key(ctrl_event *ev, unsigned keycode, int pressed, unsigned mods);
void ctrl_event_focus(ctrl_event *ev, int entered);

/* Modifier bookkeeping shared by the host window and, later, libinput.
 * down is private: one bit per modifier key, so a repeat does not stick
 * and releasing one Shift leaves the other in the mask. */
typedef struct ctrl_seat {
    int x, y;
    unsigned mods;
    unsigned down;
} ctrl_seat;

void ctrl_seat_init(ctrl_seat *seat);
void ctrl_seat_lift(ctrl_seat *seat);
void ctrl_seat_note(ctrl_seat *seat, unsigned keycode, int pressed);
void ctrl_seat_motion(ctrl_seat *seat, ctrl_event *ev, int x, int y, unsigned serial);
void ctrl_seat_button(ctrl_seat *seat, ctrl_event *ev, unsigned button, int pressed,
                      unsigned serial);
void ctrl_seat_axis(ctrl_seat *seat, ctrl_event *ev, unsigned axis, int value, int discrete,
                    unsigned serial);
void ctrl_seat_key(ctrl_seat *seat, ctrl_event *ev, unsigned keycode, int pressed,
                   unsigned serial);
void ctrl_seat_focus(ctrl_seat *seat, ctrl_event *ev, int entered, unsigned serial);

enum { CTRL_QUEUE_CAP = 128 };

typedef struct ctrl_queue {
    ctrl_event ev[CTRL_QUEUE_CAP];
    int head;
    int n;
} ctrl_queue;

void ctrl_queue_init(ctrl_queue *q);
int ctrl_queue_push(ctrl_queue *q, const ctrl_event *ev);
int ctrl_queue_pull(ctrl_queue *q, ctrl_event *ev);

/* If the newest queued event is CTRL_AXIS on this axis, set discrete.
 * Returns 1 when it did, 0 when there was nothing to patch. */
int ctrl_queue_note_discrete(ctrl_queue *q, unsigned axis, int discrete);

typedef struct ctrl_source ctrl_source;

struct ctrl_source {
    const char *name;
    int (*pull)(ctrl_source *src, ctrl_event *ev); /* 1 event, 0 none, -1 error */
    void (*close)(ctrl_source *src);
    void *user;
};

/* pull reads q. close does not free q. name may be NULL ("queue"). */
void ctrl_source_queue(ctrl_source *src, ctrl_queue *q, const char *name);

#endif
