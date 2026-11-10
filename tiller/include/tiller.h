#ifndef TILLER_H
#define TILLER_H

/* tiller.h -- control routing.
 * Host-agnostic events, a pull source, and a top-to-bottom walk of the
 * panel stack. Scrim calls this. A later control-routing program
 * can replace the implementation. A panel still receives one tiller_event,
 * in its own coordinates, through tiller_deliver. This header is the contract.
 *
 * No Wayland, libinput, or DRM header is included here. Origin is the top
 * left of the coordinate space the event arrived in. Y grows down. A panel
 * rectangle is half-open: [x, x+w) by [y, y+h).
 *
 * tiller_dispatch and the queue do not allocate. Call tiller_order when a
 * stack's geometry or z changes, including a nested stack. The walk uses
 * that index and stops at the first hit. */

#include <stdint.h>

#define TILLER_KINDS(X) \
    X(MOTION)         \
    X(BUTTON)         \
    X(AXIS)           \
    X(KEY)            \
    X(FOCUS)

typedef enum tiller_kind {
#define TILLER_KIND_X(name) TILLER_##name,
    TILLER_KINDS(TILLER_KIND_X)
#undef TILLER_KIND_X
    TILLER_KIND_COUNT
} tiller_kind;

/* Button and key: RELEASED is up, PRESSED is down.
 * Focus uses the same two values: LEAVE is 0, ENTER is 1. */
enum {
    TILLER_RELEASED = 0,
    TILLER_PRESSED = 1,
    TILLER_LEAVE = 0,
    TILLER_ENTER = 1
};

/* Bits on tiller_event.mods. Shift, Control, Alt, Logo. */
enum {
    TILLER_MOD_SHIFT = 1u,
    TILLER_MOD_CTRL = 2u,
    TILLER_MOD_ALT = 4u,
    TILLER_MOD_LOGO = 8u
};

/* Linux evdev keycodes for the modifiers this package tracks.
 * wl_keyboard.key and a libinput key event already use these numbers.
 * The letter keys are not listed: they pass through as the raw code. */
enum {
    TILLER_KEY_LEFTCTRL = 29,
    TILLER_KEY_LEFTSHIFT = 42,
    TILLER_KEY_RIGHTSHIFT = 54,
    TILLER_KEY_LEFTALT = 56,
    TILLER_KEY_RIGHTCTRL = 97,
    TILLER_KEY_RIGHTALT = 100,
    TILLER_KEY_LEFTMETA = 125,
    TILLER_KEY_RIGHTMETA = 126
};

/* Matches wl_pointer.axis. value is a signed 24.8 fixed point: 256 per
 * surface pixel of scroll, the wl_fixed_t the host receives. A libinput
 * source converts to the same unit. discrete is the click count, or 0
 * when the source did not send one. */
enum {
    TILLER_AXIS_VERTICAL = 0,
    TILLER_AXIS_HORIZONTAL = 1
};

typedef struct tiller_event {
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
} tiller_event;

typedef struct tiller_stack tiller_stack;
typedef struct tiller_target tiller_target;

/* Return 1 if a descendant should receive the event, and set *leaf to
 * that target and *lx,*ly to its local coordinates. Return 0 and the
 * panel itself receives the event. The hook does not deliver. Delivery
 * is only tiller_deliver, so a replacement router does not change it.
 * tiller_nest is the hook that walks self->kids with this same function. */
typedef int (*tiller_nest_fn)(const tiller_target *self, int x, int y,
                            const tiller_target **leaf, int *lx, int *ly);

struct tiller_target {
    int id;
    int x, y, w, h;
    int z; /* larger is nearer */
    int mapped;
    tiller_stack *kids; /* child panels in this panel's local coordinates */
    tiller_nest_fn nest;
    void *user;
};

/* items is the panel list, not including the backdrop. order has n ints,
 * indices into items, topmost first. Both are borrowed. backdrop receives
 * a pointer event when no panel contains it, and it receives keys when it
 * holds focus. Its id is 0 in scrim. */
struct tiller_stack {
    tiller_target *items;
    int *order;
    int n;
    int w, h;
    tiller_target backdrop;
};

typedef struct tiller_focus {
    int id;
} tiller_focus;

typedef void (*tiller_deliver)(const tiller_target *target, const tiller_event *ev, void *user);

/* Sort order top to bottom. Equal z: the higher id is nearer. No allocation. */
int tiller_order(tiller_stack *st);

/* Panel id under x,y, or the backdrop id. Writes local coordinates when
 * lx and ly are non-NULL. order must be current. */
int tiller_hit(const tiller_stack *st, int x, int y, int *lx, int *ly);

/* Route one event. Pointer events (motion, button, axis) hit-test top to
 * bottom and are delivered in the hit panel's local coordinates. A button
 * press focuses that panel: focus leave to the old id, focus enter to the
 * new one, then the button. Motion and axis do not move focus. A release
 * does not move focus. A key is delivered to the focused panel and is not
 * hit-tested. A focus event from the source is forwarded to the focused
 * panel and does not change which panel is focused.
 * Returns the id that received the motion, button, axis, key, or source
 * focus event. Returns -1 and sets errno on a bad argument. */
int tiller_dispatch(const tiller_stack *st, tiller_focus *focus, const tiller_event *ev,
                  tiller_deliver fn, void *user);

int tiller_nest(const tiller_target *self, int x, int y,
              const tiller_target **leaf, int *lx, int *ly);

const char *tiller_kind_name(int kind);

void tiller_event_motion(tiller_event *ev, int x, int y);
void tiller_event_button(tiller_event *ev, int x, int y, unsigned button, int pressed);
void tiller_event_axis(tiller_event *ev, int x, int y, unsigned axis, int value, int discrete);
void tiller_event_key(tiller_event *ev, unsigned keycode, int pressed, unsigned mods);
void tiller_event_focus(tiller_event *ev, int entered);

/* Modifier bookkeeping shared by the host window and, later, libinput.
 * down is private: one bit per modifier key, so a repeat does not stick
 * and releasing one Shift leaves the other in the mask. */
typedef struct tiller_seat {
    int x, y;
    unsigned mods;
    unsigned down;
} tiller_seat;

void tiller_seat_init(tiller_seat *seat);
void tiller_seat_lift(tiller_seat *seat);
void tiller_seat_note(tiller_seat *seat, unsigned keycode, int pressed);
void tiller_seat_motion(tiller_seat *seat, tiller_event *ev, int x, int y, unsigned serial);
void tiller_seat_button(tiller_seat *seat, tiller_event *ev, unsigned button, int pressed,
                      unsigned serial);
void tiller_seat_axis(tiller_seat *seat, tiller_event *ev, unsigned axis, int value, int discrete,
                    unsigned serial);
void tiller_seat_key(tiller_seat *seat, tiller_event *ev, unsigned keycode, int pressed,
                   unsigned serial);
void tiller_seat_focus(tiller_seat *seat, tiller_event *ev, int entered, unsigned serial);

enum { TILLER_QUEUE_CAP = 128 };

typedef struct tiller_queue {
    tiller_event ev[TILLER_QUEUE_CAP];
    int head;
    int n;
} tiller_queue;

void tiller_queue_init(tiller_queue *q);
int tiller_queue_push(tiller_queue *q, const tiller_event *ev);
int tiller_queue_pull(tiller_queue *q, tiller_event *ev);

/* If the newest queued event is TILLER_AXIS on this axis, set discrete.
 * Returns 1 when it did, 0 when there was nothing to patch. */
int tiller_queue_note_discrete(tiller_queue *q, unsigned axis, int discrete);

typedef struct tiller_source tiller_source;

struct tiller_source {
    const char *name;
    int (*pull)(tiller_source *src, tiller_event *ev); /* 1 event, 0 none, -1 error */
    void (*close)(tiller_source *src);
    void *user;
};

/* pull reads q. close does not free q. name may be NULL ("queue"). */
void tiller_source_queue(tiller_source *src, tiller_queue *q, const char *name);

#endif
