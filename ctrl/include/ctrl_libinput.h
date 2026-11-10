#ifndef CTRL_LIBINPUT_H
#define CTRL_LIBINPUT_H

/* ctrl_libinput.h -- the garden-box seat, as a ctrl_source.
 * Not built on this machine. libinput is not included. The function
 * below is the whole stub: it returns -1 and sets errno to ENOTSUP.
 * It does not open a device.
 *
 * The real source, later, opens the seat on the garden box beside the
 * DRM backend, translates evdev through ctrl_seat, and pulls as a
 * ctrl_source. The router and the panel delivery do not change. */

#include "ctrl.h"

int ctrl_source_libinput_open(ctrl_source *src, const char *seat);

#endif
