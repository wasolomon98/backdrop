#ifndef COMP_ROUTE_H
#define COMP_ROUTE_H

/* comp_route.h -- the scene's panels as a ctrl stack.
 * The compositor fills a ctrl_target per panel and calls ctrl_dispatch.
 * A later routing program replaces ctrl. This file still hands each panel
 * a ctrl_event through the same deliver function. Nested buffers are a
 * ctrl_target hook (ctrl_nest); this scene's panels are a flat stack. */

#include "comp.h"
#include "ctrl.h"

/* focus, when non-NULL, is the focus word and is updated in place. When
 * NULL, the scene's focus is used. s->focus is written back either way.
 * Returns the id that received the event, or -1 with errno. */
int comp_route(comp_scene *s, ctrl_focus *focus, const ctrl_event *ev,
               ctrl_deliver fn, void *user);

#endif
