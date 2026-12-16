// SPDX-FileCopyrightText: 2026 Phosphor Works Team
// SPDX-License-Identifier: GPL-3.0-or-later
//
// untiledclient: a Wayland test client for the nested-KWin probes.
//
// Usage: untiledclient APP_ID MODE
//   MODE ignore  takes the size of a configure only when the configure carries a tiled, maximized
//                or fullscreen state, as winewayland.drv does. Other configures are acked, and the
//                client keeps committing its own size.
//   MODE obey    takes the size of every configure, as a normal client does.
//   MODE aspect  answers every configure that names a width W with a frame of its own at a fixed
//                16:9 aspect, as the Picture-in-Picture window of Firefox does: it takes only an
//                odd width, so an even W gives W + 1, and its height is that width * 9 / 16. For
//                an even column, the answer is one pixel wider, which the compositor treats as
//                rounding, and much shorter than the column. A configure of its own size gives
//                that size again.
// The window starts at 640x480, and the app id is also its title.
//   SIGUSR1      the client commits 640x480 again with no configure: it resizes itself.
//   SIGUSR2      the client asks to be maximized (xdg_toplevel.set_maximized).
// Each configure is logged on stderr.
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"

enum { OwnWidth = 640, OwnHeight = 480 };

static struct wl_compositor* compositor;
static struct wl_shm* shm;
static struct xdg_wm_base* wmBase;
static struct wl_surface* surface;
static struct xdg_toplevel* toplevel;
static int width = OwnWidth;
static int height = OwnHeight;
static int pendingWidth;
static int pendingHeight;
static int pendingStateful;
static int obey;
static int aspect;
static int running = 1;
static volatile sig_atomic_t selfResizeAsked;
static volatile sig_atomic_t maximizeAsked;

static void registryGlobal(void* data, struct wl_registry* registry, uint32_t name, const char* interface,
                           uint32_t version)
{
    (void)data;
    (void)version;
    if (!strcmp(interface, wl_compositor_interface.name)) {
        compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
    } else if (!strcmp(interface, wl_shm_interface.name)) {
        shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (!strcmp(interface, xdg_wm_base_interface.name)) {
        wmBase = wl_registry_bind(registry, name, &xdg_wm_base_interface, 2);
    }
}

static void registryGlobalRemove(void* data, struct wl_registry* registry, uint32_t name)
{
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registryListener = {registryGlobal, registryGlobalRemove};

static void wmBasePing(void* data, struct xdg_wm_base* base, uint32_t serial)
{
    (void)data;
    xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wmBaseListener = {wmBasePing};

static void bufferRelease(void* data, struct wl_buffer* buffer)
{
    (void)data;
    wl_buffer_destroy(buffer);
}

static const struct wl_buffer_listener bufferListener = {bufferRelease};

static struct wl_buffer* makeBuffer(int w, int h)
{
    const int stride = w * 4;
    const int size = stride * h;
    const int fd = memfd_create("untiledclient", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) {
        perror("buffer");
        exit(1);
    }
    uint32_t* pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) {
        perror("mmap");
        exit(1);
    }
    for (int i = 0; i < w * h; ++i) {
        pixels[i] = 0xff3060a0;
    }
    munmap(pixels, size);
    struct wl_shm_pool* pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer* buffer = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(buffer, &bufferListener, NULL);
    return buffer;
}

static void commitFrame(void)
{
    wl_surface_attach(surface, makeBuffer(width, height), 0, 0);
    wl_surface_damage_buffer(surface, 0, 0, width, height);
    wl_surface_commit(surface);
}

static void toplevelConfigure(void* data, struct xdg_toplevel* t, int32_t w, int32_t h, struct wl_array* states)
{
    (void)data;
    (void)t;
    pendingWidth = w;
    pendingHeight = h;
    pendingStateful = 0;
    uint32_t* state;
    wl_array_for_each(state, states)
    {
        switch (*state) {
        case XDG_TOPLEVEL_STATE_TILED_LEFT:
        case XDG_TOPLEVEL_STATE_TILED_RIGHT:
        case XDG_TOPLEVEL_STATE_TILED_TOP:
        case XDG_TOPLEVEL_STATE_TILED_BOTTOM:
        case XDG_TOPLEVEL_STATE_MAXIMIZED:
        case XDG_TOPLEVEL_STATE_FULLSCREEN:
            pendingStateful = 1;
            break;
        default:
            break;
        }
    }
}

static void toplevelClose(void* data, struct xdg_toplevel* t)
{
    (void)data;
    (void)t;
    running = 0;
}

static void toplevelBounds(void* data, struct xdg_toplevel* t, int32_t w, int32_t h)
{
    (void)data;
    (void)t;
    (void)w;
    (void)h;
}

static void toplevelCapabilities(void* data, struct xdg_toplevel* t, struct wl_array* capabilities)
{
    (void)data;
    (void)t;
    (void)capabilities;
}

static const struct xdg_toplevel_listener toplevelListener = {toplevelConfigure, toplevelClose, toplevelBounds,
                                                              toplevelCapabilities};

static void surfaceConfigure(void* data, struct xdg_surface* xdgSurface, uint32_t serial)
{
    (void)data;
    const int take = pendingWidth > 0 && pendingHeight > 0 && (pendingStateful || obey);
    const int derive = aspect && pendingWidth > 0;
    fprintf(stderr, "configure %dx%d stateful=%d -> %s\n", pendingWidth, pendingHeight, pendingStateful,
            derive ? "aspect" : (take ? "take" : "keep"));
    if (derive) {
        width = pendingWidth | 1;
        height = width * 9 / 16 > 0 ? width * 9 / 16 : 1;
    } else if (take) {
        width = pendingWidth;
        height = pendingHeight;
    }
    xdg_surface_ack_configure(xdgSurface, serial);
    commitFrame();
}

static const struct xdg_surface_listener surfaceListener = {surfaceConfigure};

static void onSignal(int sig)
{
    if (sig == SIGUSR1) {
        selfResizeAsked = 1;
    } else if (sig == SIGUSR2) {
        maximizeAsked = 1;
    }
}

int main(int argc, char** argv)
{
    if (argc != 3 || (strcmp(argv[2], "ignore") && strcmp(argv[2], "obey") && strcmp(argv[2], "aspect"))) {
        fprintf(stderr, "usage: %s APP_ID ignore|obey|aspect\n", argv[0]);
        return 2;
    }
    obey = !strcmp(argv[2], "obey");
    aspect = !strcmp(argv[2], "aspect");
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_handler = onSignal;
    sigaction(SIGUSR1, &action, NULL);
    sigaction(SIGUSR2, &action, NULL);

    struct wl_display* display = wl_display_connect(NULL);
    if (!display) {
        fprintf(stderr, "no Wayland display\n");
        return 1;
    }
    struct wl_registry* registry = wl_display_get_registry(display);
    wl_registry_add_listener(registry, &registryListener, NULL);
    wl_display_roundtrip(display);
    if (!compositor || !shm || !wmBase) {
        fprintf(stderr, "the compositor lacks wl_compositor, wl_shm or xdg_wm_base\n");
        return 1;
    }
    xdg_wm_base_add_listener(wmBase, &wmBaseListener, NULL);
    surface = wl_compositor_create_surface(compositor);
    struct xdg_surface* xdgSurface = xdg_wm_base_get_xdg_surface(wmBase, surface);
    xdg_surface_add_listener(xdgSurface, &surfaceListener, NULL);
    toplevel = xdg_surface_get_toplevel(xdgSurface);
    xdg_toplevel_add_listener(toplevel, &toplevelListener, NULL);
    xdg_toplevel_set_app_id(toplevel, argv[1]);
    xdg_toplevel_set_title(toplevel, argv[1]);
    wl_surface_commit(surface);

    struct pollfd pfd = {wl_display_get_fd(display), POLLIN, 0};
    while (running) {
        if (selfResizeAsked) {
            selfResizeAsked = 0;
            fprintf(stderr, "self-resize to %dx%d\n", OwnWidth, OwnHeight);
            width = OwnWidth;
            height = OwnHeight;
            commitFrame();
        }
        if (maximizeAsked) {
            maximizeAsked = 0;
            fprintf(stderr, "set_maximized\n");
            xdg_toplevel_set_maximized(toplevel);
        }
        while (wl_display_prepare_read(display) != 0) {
            wl_display_dispatch_pending(display);
        }
        wl_display_flush(display);
        const int ready = poll(&pfd, 1, 100);
        if (ready > 0) {
            if (wl_display_read_events(display) < 0) {
                break;
            }
        } else {
            wl_display_cancel_read(display);
            if (ready < 0 && errno != EINTR) {
                break;
            }
        }
        if (wl_display_dispatch_pending(display) < 0) {
            break;
        }
    }
    wl_display_disconnect(display);
    return 0;
}
