/* backend_wayland.c -- wayland-host stub.
 * This slice does not link libwayland and does not open a socket.
 * A later build connects with wl_display_connect(NULL), one xdg-shell
 * toplevel, and wl_shm. Solomon runs that by hand as an ordinary window
 * of the GNOME session. It does not replace the session compositor.
 * See compositor/DESIGN.md. */

#include "comp_backend.h"

#include <errno.h>

int comp_backend_wayland_open(comp_backend *b)
{
    (void)b;
    errno = ENOTSUP;
    return -1;
}
