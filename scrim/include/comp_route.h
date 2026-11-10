#ifndef COMP_ROUTE_H
#define COMP_ROUTE_H

/* comp_route.h -- the scene's panels as a tiller stack.
 * Scrim fills a tiller_target per panel and calls tiller_dispatch.
 * A later routing program replaces tiller. This file still hands each panel
 * a tiller_event through the same deliver function. Nested buffers are a
 * tiller_target hook (tiller_nest); this scene's panels are a flat stack. */

#include "comp.h"
#include "tiller.h"

/* focus, when non-NULL, is the focus word and is updated in place. When
 * NULL, the scene's focus is used. s->focus is written back either way.
 * Returns the id that received the event, or -1 with errno. */
int comp_route(comp_scene *s, tiller_focus *focus, const tiller_event *ev,
               tiller_deliver fn, void *user);

#endif
