#ifndef COMP_BACKEND_H
#define COMP_BACKEND_H

/* comp_backend.h -- the Rosetta Stone present pipe.
 * One C99 struct. Wayland-host, DRM/KMS, X11, and headless are backends.
 * The core does not include a platform header. present copies one finished
 * ARGB8888 frame. close does not free the caller's pixels. */

#include <stdint.h>

typedef struct comp_backend comp_backend;

struct comp_backend {
    const char *name;
    int (*present)(comp_backend *b, const uint32_t *px, int w, int h, int stride);
    void (*close)(comp_backend *b);
    void *user;
    uint32_t *dst; /* borrowed present target; the backend does not free it */
    int w, h, stride;
};

/* dst is borrowed for the life of the backend. */
int comp_backend_headless_open(comp_backend *b, uint32_t *dst, int w, int h, int stride);

/* Stub. Returns -1, errno ENOTSUP. Does not connect to a display. */
int comp_backend_wayland_open(comp_backend *b);

#endif
