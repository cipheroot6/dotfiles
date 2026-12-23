#define _GNU_SOURCE
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <wayland-client.h>
#include "ext-session-lock-v1-client-protocol.h"

struct output {
    struct wl_output *proxy;
    struct wl_surface *surface;
    struct ext_session_lock_surface_v1 *role;
    struct wl_buffer *buffer;
    struct client *client;
    struct output *next;
};

struct client {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct ext_session_lock_manager_v1 *manager;
    struct ext_session_lock_v1 *lock;
    struct output *outputs;
};

static void die(const char *message) {
    fprintf(stderr, "session-lock-client: %s\n", message);
    exit(EXIT_FAILURE);
}

static int anonymous_file(size_t size) {
    int fd = (int)syscall(SYS_memfd_create, "session-lock-surface", 1U);
    if (fd < 0 || ftruncate(fd, (off_t)size) < 0) die("memfd_create/ftruncate failed");
    return fd;
}

static struct wl_buffer *solid_buffer(struct client *client, uint32_t width, uint32_t height) {
    if (!width || !height || width > (uint32_t)(INT32_MAX / 4) ||
        height > (uint32_t)INT32_MAX || (size_t)height > SIZE_MAX / ((size_t)width * 4U))
        die("invalid lock surface extent");
    const uint32_t stride = width * 4U;
    const size_t bytes = (size_t)stride * height;
    if (bytes > INT32_MAX) die("lock surface exceeds wl_shm pool size");
    const int fd = anonymous_file(bytes);
    uint32_t *pixels = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (pixels == MAP_FAILED) die("mmap failed");
    /* XRGB8888: opaque blue/green sentinel unlike the Swarm source fixture. */
    const uint32_t pixel = 0xff442f10U;
    for (size_t i = 0; i < bytes / sizeof(*pixels); ++i) pixels[i] = pixel;
    if (munmap(pixels, bytes) < 0) die("munmap failed");

    struct wl_shm_pool *pool = wl_shm_create_pool(client->shm, fd, (int32_t)bytes);
    close(fd);
    if (!pool) die("wl_shm_create_pool failed");
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, (int32_t)width,
        (int32_t)height, (int32_t)stride, WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    if (!buffer) die("wl_shm_pool_create_buffer failed");
    return buffer;
}

static void surface_configure(void *data, struct ext_session_lock_surface_v1 *role,
                              uint32_t serial, uint32_t width, uint32_t height) {
    /* add_listener stores data as the role proxy's user-data, overwriting any
     * wl_proxy_set_user_data(role, surface) made earlier. Use data directly. */
    struct output *output = data;
    if (!output || !output->surface || !output->client || output->role != role)
        die("missing lock surface state");
    ext_session_lock_surface_v1_ack_configure(role, serial);
    if (output->buffer) wl_buffer_destroy(output->buffer);
    output->buffer = solid_buffer(output->client, width, height);
    wl_surface_attach(output->surface, output->buffer, 0, 0);
    wl_surface_damage(output->surface, 0, 0, (int32_t)width, (int32_t)height);
    wl_surface_commit(output->surface);
}

static const struct ext_session_lock_surface_v1_listener surface_listener = {
    .configure = surface_configure,
};

static void locked(void *data, struct ext_session_lock_v1 *lock) {
    (void)data;
    (void)lock;
    puts("LOCKED");
    fflush(stdout);
}

static void finished(void *data, struct ext_session_lock_v1 *lock) {
    (void)data;
    (void)lock;
    die("compositor refused or finished the lock");
}

static const struct ext_session_lock_v1_listener lock_listener = {
    .locked = locked,
    .finished = finished,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version) {
    struct client *client = data;
    if (!strcmp(interface, wl_compositor_interface.name)) {
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface,
                                             version < 4 ? version : 4);
    } else if (!strcmp(interface, wl_shm_interface.name)) {
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (!strcmp(interface, wl_output_interface.name)) {
        struct output *output = calloc(1, sizeof(*output));
        if (!output) die("out of memory for output");
        output->proxy = wl_registry_bind(registry, name, &wl_output_interface,
                                         version < 2 ? version : 2);
        output->next = client->outputs;
        client->outputs = output;
    } else if (!strcmp(interface, ext_session_lock_manager_v1_interface.name)) {
        client->manager = wl_registry_bind(registry, name,
            &ext_session_lock_manager_v1_interface, 1);
    }
}

static void registry_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data;
    (void)registry;
    (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_remove,
};

static void create_lock_surfaces(struct client *client) {
    for (struct output *output = client->outputs; output; output = output->next) {
        output->client = client;
        output->surface = wl_compositor_create_surface(client->compositor);
        if (!output->surface) die("wl_compositor_create_surface failed");
        output->role = ext_session_lock_v1_get_lock_surface(client->lock, output->surface,
                                                            output->proxy);
        if (!output->role) die("get_lock_surface failed");
        ext_session_lock_surface_v1_add_listener(output->role, &surface_listener, output);
    }
}

int main(void) {
    struct client client = {0};
    client.display = wl_display_connect(NULL);
    if (!client.display) die("cannot connect to private Wayland display");
    client.registry = wl_display_get_registry(client.display);
    if (!client.registry) die("wl_display_get_registry failed");
    wl_registry_add_listener(client.registry, &registry_listener, &client);
    if (wl_display_roundtrip(client.display) < 0) die("registry roundtrip failed");
    if (!client.compositor || !client.shm || !client.manager || !client.outputs)
        die("required compositor, shm, output, or session-lock global unavailable");

    client.lock = ext_session_lock_manager_v1_lock(client.manager);
    if (!client.lock) die("session lock request failed");
    ext_session_lock_v1_add_listener(client.lock, &lock_listener, &client);
    create_lock_surfaces(&client);

    /* Only the compositor's locked event reports success. Stay locked until
     * the disposable compositor session tears down; never request an unlock. */
    while (wl_display_dispatch(client.display) >= 0) { }
    wl_display_disconnect(client.display);
    return EXIT_SUCCESS;
}
