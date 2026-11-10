/* route.c -- the scene's panels through the tiller package.
 * Headless. Does not open a display. The composite tests stay in test.c. */

#include "comp_route.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int fails;

enum { LOG_CAP = 8 };

typedef struct log_ent {
    int id;
    int kind;
    int x, y;
    int state;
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

static void log_deliver(const tiller_target *t, const tiller_event *ev, void *user)
{
    log *L = user;
    if (L->n >= LOG_CAP) {
        ++L->n;
        return;
    }
    L->e[L->n].id = t->id;
    L->e[L->n].kind = ev->kind;
    L->e[L->n].x = ev->x;
    L->e[L->n].y = ev->y;
    L->e[L->n].state = ev->state;
    L->n += 1;
}

static void test_input(void)
{
    enum { W = 64, H = 64 };
    uint32_t bg[W * H];
    comp_scene s;
    int far, near, target;
    memset(bg, 0, sizeof bg);
    expect(comp_scene_init(&s, W, H, bg, W) == 0, "input init");
    far = comp_panel_add(&s, 0, 0, 40, 40, 1, 1, 0xFFFF3030u, 0);
    near = comp_panel_add(&s, 10, 10, 10, 10, 3, 1, 0xFF3838D6u, 0);
    target = -1;
    expect(comp_input(&s, COMP_INPUT_MOTION, 12, 12, 0, &target) == 0, "motion");
    expect(target == near, "motion hits the nearer panel");
    expect(s.focus == COMP_ID_BACKDROP, "motion does not focus");
    expect(comp_input(&s, COMP_INPUT_BUTTON, 12, 12, 1, &target) == 0, "press");
    expect(target == near && s.focus == near, "press focuses the hit");
    expect(comp_input(&s, COMP_INPUT_KEY, 0, 0, 65, &target) == 0, "key");
    expect(target == near, "key follows focus, not the pointer");
    expect(comp_input(&s, COMP_INPUT_BUTTON, 50, 50, 1, &target) == 0, "backdrop press");
    expect(target == COMP_ID_BACKDROP && s.focus == COMP_ID_BACKDROP, "backdrop takes focus");
    expect(comp_input(&s, COMP_INPUT_BUTTON, 4, 4, 1, &target) == 0, "far press");
    expect(target == far && s.focus == far, "lower panel when it is the top hit");
    expect(strcmp(comp_input_name(COMP_INPUT_KEY), "KEY") == 0, "input name");
    expect(comp_input(&s, 99, 0, 0, 0, &target) < 0 && errno == EINVAL, "unknown kind");
    expect(comp_hit(&s, 12, 12) == near, "hit matches the route");
    expect(comp_hit(&s, 50, 50) == COMP_ID_BACKDROP, "hit miss is the backdrop");
    comp_scene_close(&s);
}

static void test_local(void)
{
    enum { W = 40, H = 30 };
    uint32_t bg[W * H];
    comp_scene s;
    tiller_event ev;
    tiller_focus focus;
    log L;
    int id;
    memset(bg, 0, sizeof bg);
    expect(comp_scene_init(&s, W, H, bg, W) == 0, "local init");
    expect(comp_panel_add(&s, 10, 4, 12, 8, 1, 1, 0xFF3838D6u, 0) > 0, "panel");
    focus.id = s.focus;
    memset(&L, 0, sizeof L);
    tiller_event_button(&ev, 15, 7, 272, 1);
    ev.serial = 3;
    id = comp_route(&s, &focus, &ev, log_deliver, &L);
    expect(id == focus.id && id == s.focus && id != COMP_ID_BACKDROP, "route focused the panel");
    expect(L.n == 3, "leave, enter, button");
    expect(L.e[0].kind == TILLER_FOCUS && L.e[0].state == TILLER_LEAVE && L.e[0].id == 0, "leave backdrop");
    expect(L.e[1].kind == TILLER_FOCUS && L.e[1].state == TILLER_ENTER && L.e[1].id == id, "enter panel");
    expect(L.e[1].x == 5 && L.e[1].y == 3, "enter local");
    expect(L.e[2].kind == TILLER_BUTTON && L.e[2].x == 5 && L.e[2].y == 3, "button local");
    memset(&L, 0, sizeof L);
    tiller_event_key(&ev, 30, 1, TILLER_MOD_SHIFT);
    expect(comp_route(&s, &focus, &ev, log_deliver, &L) == id, "key id");
    expect(L.n == 1 && L.e[0].kind == TILLER_KEY && L.e[0].id == id, "key to the focused panel");
    memset(&L, 0, sizeof L);
    tiller_event_axis(&ev, 11, 4, TILLER_AXIS_VERTICAL, 256, 1);
    expect(comp_route(&s, &focus, &ev, log_deliver, &L) == id, "axis id");
    expect(L.n == 1 && L.e[0].kind == TILLER_AXIS && L.e[0].x == 1 && L.e[0].y == 0, "axis local");
    expect(focus.id == id, "axis left focus alone");
    memset(&L, 0, sizeof L);
    tiller_event_button(&ev, 0, 0, 272, 1);
    expect(comp_route(&s, &focus, &ev, log_deliver, &L) == COMP_ID_BACKDROP, "backdrop route");
    expect(s.focus == COMP_ID_BACKDROP && focus.id == COMP_ID_BACKDROP, "scene focus followed");
    expect(comp_route(0, &focus, &ev, log_deliver, &L) < 0 && errno == EINVAL, "null scene");
    comp_scene_close(&s);
}

int main(void)
{
    test_input();
    test_local();
    if (fails) {
        fprintf(stderr, "comp route: %d failed\n", fails);
        return 1;
    }
    printf("comp route: all ok\n");
    return 0;
}
