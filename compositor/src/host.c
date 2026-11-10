/* host.c -- xdg-shell client of the current Wayland session.
 * Built only by `make host`. Not linked into the tests, and this file is
 * not run by them. One ordinary window. It does not replace GNOME.
 * wl_shm is the present path. --dmabuf asks for the sigl_gpu dma-buf export
 * and, in this build, falls back to wl_shm after saying so. */

#include "comp_slice2.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-decoration-client-protocol.h"
#include "xdg-shell-client-protocol.h"

struct host {
    struct wl_display *dpy;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *wm;
    struct zxdg_decoration_manager_v1 *deco_mgr;
    struct wl_surface *surface;
    struct xdg_surface *xdg_surface;
    struct xdg_toplevel *toplevel;
    struct zxdg_toplevel_decoration_v1 *deco;
    struct wl_shm_pool *pool;
    struct wl_buffer *bufs[2];
    uint32_t *mem;
    int fd;
    int w, h;
    int slot;
    int busy[2];
    int configured;
    int closed;
    int frame_pending;
    int dmabuf;
    comp_slice2 view;
};

static void wm_ping(void *data, struct xdg_wm_base *wm, uint32_t serial)
{
    (void)data;
    xdg_wm_base_pong(wm, serial);
}

static const struct xdg_wm_base_listener wm_listener = { wm_ping };

static void buffer_release(void *data, struct wl_buffer *buffer)
{
    struct host *h = data;
    if (buffer == h->bufs[0]) h->busy[0] = 0;
    if (buffer == h->bufs[1]) h->busy[1] = 0;
}

static const struct wl_buffer_listener buffer_listener = { buffer_release };

static const struct wl_callback_listener frame_listener;

static void redraw(struct host *h)
{
    struct wl_callback *cb;
    int slot, x0, y0, rw, rh, y;
    uint32_t *dst;
    if (h->closed || h->frame_pending || h->busy[h->slot]) return;
    if (comp_slice2_step(&h->view) != 0) {
        fprintf(stderr, "comp_host: composite failed\n");
        h->closed = 1;
        return;
    }
    slot = h->slot;
    dst = h->mem + (size_t)slot * (size_t)h->h * (size_t)h->w;
    if (h->view.scene.damage_full || h->view.frame == 0) {
        x0 = 0;
        y0 = 0;
        rw = h->w;
        rh = h->h;
    } else {
        x0 = h->view.scene.damage_x;
        y0 = h->view.scene.damage_y;
        rw = h->view.scene.damage_w;
        rh = h->view.scene.damage_h;
    }
    for (y = y0; y < y0 + rh; ++y)
        memcpy(dst + (size_t)y * (size_t)h->w + (size_t)x0,
               h->view.present + (size_t)y * (size_t)h->w + (size_t)x0,
               (size_t)rw * sizeof(uint32_t));
    wl_surface_attach(h->surface, h->bufs[slot], 0, 0);
    wl_surface_damage(h->surface, x0, y0, rw, rh);
    cb = wl_surface_frame(h->surface);
    wl_callback_add_listener(cb, &frame_listener, h);
    h->frame_pending = 1;
    wl_surface_commit(h->surface);
    h->busy[slot] = 1;
    h->slot ^= 1;
    fprintf(stderr, "comp_host: frame %d composite %.1f us, present copy %dx%d at %d,%d\n",
            h->view.frame, h->view.us, rw, rh, x0, y0);
}

static void frame_done(void *data, struct wl_callback *cb, uint32_t time_ms)
{
    struct host *h = data;
    (void)time_ms;
    wl_callback_destroy(cb);
    h->frame_pending = 0;
    if (!h->closed) redraw(h);
}

static const struct wl_callback_listener frame_listener = { frame_done };

static void xdg_surface_configure(void *data, struct xdg_surface *surface, uint32_t serial)
{
    struct host *h = data;
    xdg_surface_ack_configure(surface, serial);
    h->configured = 1;
    redraw(h);
}

static const struct xdg_surface_listener xdg_surface_listener = { xdg_surface_configure };

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel, int32_t width,
                               int32_t height, struct wl_array *states)
{
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
    (void)states;
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
    struct host *h = data;
    (void)toplevel;
    h->closed = 1;
}

static void toplevel_bounds(void *data, struct xdg_toplevel *toplevel, int32_t width, int32_t height)
{
    (void)data;
    (void)toplevel;
    (void)width;
    (void)height;
}

static void toplevel_capabilities(void *data, struct xdg_toplevel *toplevel, struct wl_array *capabilities)
{
    (void)data;
    (void)toplevel;
    (void)capabilities;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    toplevel_configure, toplevel_close, toplevel_bounds, toplevel_capabilities
};

static void deco_configure(void *data, struct zxdg_toplevel_decoration_v1 *deco, uint32_t mode)
{
    (void)data;
    (void)deco;
    (void)mode;
}

static const struct zxdg_toplevel_decoration_v1_listener deco_listener = { deco_configure };

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version)
{
    struct host *h = data;
    (void)version;
    if (strcmp(interface, wl_compositor_interface.name) == 0 && version >= 4)
        h->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    else if (strcmp(interface, wl_shm_interface.name) == 0 && version >= 1)
        h->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    else if (strcmp(interface, xdg_wm_base_interface.name) == 0 && version >= 1)
        h->wm = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
    else if (strcmp(interface, zxdg_decoration_manager_v1_interface.name) == 0 && version >= 1)
        h->deco_mgr = wl_registry_bind(registry, name, &zxdg_decoration_manager_v1_interface, 1);
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = { registry_global, registry_remove };

static int anon_file(size_t bytes)
{
    char path[] = "/dev/shm/comp-host-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) return -1;
    unlink(path);
    if (ftruncate(fd, (off_t)bytes) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int make_buffers(struct host *h)
{
    size_t bytes = (size_t)h->w * (size_t)h->h * 4u;
    struct wl_shm_pool *pool;
    int i;
    h->fd = anon_file(bytes * 2u);
    if (h->fd < 0) return -1;
    h->mem = mmap(0, bytes * 2u, PROT_READ | PROT_WRITE, MAP_SHARED, h->fd, 0);
    if (h->mem == MAP_FAILED) return -1;
    pool = wl_shm_create_pool(h->shm, h->fd, (int32_t)(bytes * 2u));
    h->pool = pool;
    for (i = 0; i < 2; ++i) {
        h->bufs[i] = wl_shm_pool_create_buffer(pool, (int32_t)(bytes * (size_t)i), h->w, h->h,
                                               h->w * 4, WL_SHM_FORMAT_XRGB8888);
        wl_buffer_add_listener(h->bufs[i], &buffer_listener, h);
    }
    return 0;
}

static int usage(void)
{
    fputs("usage: comp_host [--dmabuf]\n"
          "  ordinary xdg-shell window of the current Wayland session\n"
          "  does not replace GNOME; close the window to exit\n"
          "  --dmabuf  ask for a dma-buf present; this build uses wl_shm\n",
          stdout);
    return 0;
}

int main(int argc, char **argv)
{
    struct host h;
    struct wl_registry *reg;
    struct wl_region *region;
    int i;
    memset(&h, 0, sizeof h);
    h.fd = -1;
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) return usage();
        if (!strcmp(argv[i], "--dmabuf")) {
            h.dmabuf = 1;
            continue;
        }
        fprintf(stderr, "comp_host: unknown flag '%s'\n", argv[i]);
        return 1;
    }
    if (h.dmabuf)
        fprintf(stderr, "comp_host: dma-buf present is not linked "
                        "(sigl/gpu/egl_gbm.c); using wl_shm\n");
    if (comp_slice2_open(&h.view) != 0) {
        fprintf(stderr, "comp_host: cannot build the scene\n");
        return 1;
    }
    h.w = COMP_SLICE2_W;
    h.h = COMP_SLICE2_H;
    h.dpy = wl_display_connect(NULL);
    if (!h.dpy) {
        fprintf(stderr, "comp_host: cannot open display\n");
        comp_slice2_close(&h.view);
        return 1;
    }
    reg = wl_display_get_registry(h.dpy);
    wl_registry_add_listener(reg, &registry_listener, &h);
    wl_display_roundtrip(h.dpy);
    if (!h.compositor || !h.shm || !h.wm) {
        fprintf(stderr, "comp_host: compositor, shm, or xdg_wm_base missing\n");
        comp_slice2_close(&h.view);
        wl_display_disconnect(h.dpy);
        return 1;
    }
    xdg_wm_base_add_listener(h.wm, &wm_listener, &h);
    if (make_buffers(&h) != 0) {
        fprintf(stderr, "comp_host: cannot allocate wl_shm buffers\n");
        comp_slice2_close(&h.view);
        wl_display_disconnect(h.dpy);
        return 1;
    }
    h.surface = wl_compositor_create_surface(h.compositor);
    region = wl_compositor_create_region(h.compositor);
    wl_region_add(region, 0, 0, h.w, h.h);
    wl_surface_set_opaque_region(h.surface, region);
    wl_region_destroy(region);
    h.xdg_surface = xdg_wm_base_get_xdg_surface(h.wm, h.surface);
    xdg_surface_add_listener(h.xdg_surface, &xdg_surface_listener, &h);
    h.toplevel = xdg_surface_get_toplevel(h.xdg_surface);
    xdg_toplevel_add_listener(h.toplevel, &toplevel_listener, &h);
    xdg_toplevel_set_title(h.toplevel, "comp_host");
    xdg_toplevel_set_app_id(h.toplevel, "comp_host");
    if (h.deco_mgr) {
        h.deco = zxdg_decoration_manager_v1_get_toplevel_decoration(h.deco_mgr, h.toplevel);
        zxdg_toplevel_decoration_v1_add_listener(h.deco, &deco_listener, &h);
        zxdg_toplevel_decoration_v1_set_mode(h.deco, ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }
    wl_surface_commit(h.surface);
    while (!h.closed && wl_display_dispatch(h.dpy) != -1) {
    }
    comp_slice2_close(&h.view);
    wl_display_disconnect(h.dpy);
    if (h.fd >= 0) close(h.fd);
    return 0;
}
