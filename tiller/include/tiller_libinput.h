#ifndef TILLER_LIBINPUT_H
#define TILLER_LIBINPUT_H

/* tiller_libinput.h -- the garden-box seat, as a tiller_source.
 * Not built on this machine. libinput is not included. The function
 * below is the whole stub: it returns -1 and sets errno to ENOTSUP.
 * It does not open a device.
 *
 * The real source, later, opens the seat on the garden box beside the
 * DRM backend, translates evdev through tiller_seat, and pulls as a
 * tiller_source. The router and the panel delivery do not change. */

#include "tiller.h"

int tiller_source_libinput_open(tiller_source *src, const char *seat);

#endif
