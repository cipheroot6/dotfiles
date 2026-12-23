#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include "layer-shell-client-protocol.h"

/* This process owns all synthetic layer surfaces. Commands are newline-delimited;
 * a frame callback follows each committed pattern and is not an output receipt. */
struct client;
struct layer {
    struct client *client;
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *role;
    unsigned width, height;
    char pattern;
    int configured;
};
struct client {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct zwlr_layer_shell_v1 *shell;
    struct layer bg, bottom, protected;
};
struct buffer {
    struct wl_buffer *object;
    void *memory;
    size_t size;
    struct buffer *next;
};
static struct buffer *buffers;
static void die(const char *message) { fprintf(stderr, "post-wallpaper-layer-client: %s\n", message); exit(1); }
static void buffer_release(void *data, struct wl_buffer *object) {
    /* Retain released protocol objects so A/B server identities cannot be
     * recycled before the checkpoint receipts have been compared. */
    (void)data; (void)object;
}
static const struct wl_buffer_listener buffer_listener = { .release = buffer_release };
static void frame_done(void *data, struct wl_callback *callback, uint32_t time) {
    struct layer *layer = data;
    (void)time;
    printf("frame %c\n", layer->pattern);
    fflush(stdout);
    wl_callback_destroy(callback);
}
static const struct wl_callback_listener frame_listener = { .done = frame_done };

/* Both generations vary on both axes and all three channels; the formulas are
 * independent of the adapter's two-tap shader and reproduced in the oracle. */
static uint32_t pixel(char pattern, unsigned x, unsigned y) {
    if (pattern == 'S') return 0xffd92873U;
    if (pattern == 'C') return 0xff143357U;
    unsigned r, g, b;
    if (pattern == 'A') {
        r = (17 + 3*x + 5*y) & 255; g = (41 + 7*x + 2*y) & 255; b = (89 + x + 11*y) & 255;
    } else if (pattern == 'B') {
        r = (93 + 5*x + 9*y) & 255; g = (11 + 3*x + 7*y) & 255; b = (203 + 13*x + y) & 255;
    } else die("invalid background pattern");
    return 0xff000000U | r << 16 | g << 8 | b;
}
static void commit_pattern(struct layer *layer, char pattern) {
    if (!layer->configured || !layer->width || !layer->height) die("surface not configured");
    size_t size = (size_t)layer->width * layer->height * 4;
    if (layer->width > 8192 || layer->height > 8192 || size > INT32_MAX) die("invalid dimensions");
    int fd = memfd_create("post-wallpaper-pattern", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)size)) die("cannot allocate shared memory");
    struct buffer *buffer = calloc(1, sizeof(*buffer));
    if (!buffer) die("allocation failure");
    buffer->size = size;
    buffer->memory = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (buffer->memory == MAP_FAILED) die("cannot map shared memory");
    uint32_t *pixels = buffer->memory;
    for (unsigned y = 0; y < layer->height; ++y)
        for (unsigned x = 0; x < layer->width; ++x)
            pixels[(size_t)y * layer->width + x] = pixel(pattern, x, y);
    struct wl_shm_pool *pool = wl_shm_create_pool(layer->client->shm, fd, (int32_t)size);
    close(fd);
    if (!pool) die("cannot create shm pool");
    buffer->object = wl_shm_pool_create_buffer(pool, 0, layer->width, layer->height, layer->width * 4, WL_SHM_FORMAT_XRGB8888);
    struct wl_region *opaque = wl_compositor_create_region(layer->client->compositor);
    if (!opaque) die("cannot create opaque region");
    wl_region_add(opaque, 0, 0, layer->width, layer->height);
    wl_surface_set_opaque_region(layer->surface, opaque);
    wl_region_destroy(opaque);
    wl_shm_pool_destroy(pool);
    if (!buffer->object) die("cannot create shm buffer");
    buffer->next = buffers;
    buffers = buffer;
    wl_buffer_add_listener(buffer->object, &buffer_listener, buffer);
    layer->pattern = pattern;
    wl_surface_attach(layer->surface, buffer->object, 0, 0);
    wl_surface_damage_buffer(layer->surface, 0, 0, layer->width, layer->height);
    struct wl_callback *callback = wl_surface_frame(layer->surface);
    wl_callback_add_listener(callback, &frame_listener, layer);
    wl_surface_commit(layer->surface);
    printf("committed %c %u %u\n", pattern, layer->width, layer->height);
    fflush(stdout);
}
static void configured(void *data, struct zwlr_layer_surface_v1 *role, uint32_t serial, uint32_t width, uint32_t height) {
    struct layer *layer = data;
    zwlr_layer_surface_v1_ack_configure(role, serial);
    if (!width || !height) die("compositor returned zero-size layer");
    layer->width = width; layer->height = height; layer->configured = 1;
    printf("configured %c %u %u\n", layer->pattern, width, height);
    fflush(stdout);
}
static void closed(void *data, struct zwlr_layer_surface_v1 *role) { (void)data; (void)role; die("layer was closed"); }
static const struct zwlr_layer_surface_v1_listener role_listener = { .configure = configured, .closed = closed };
static void global(void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
    struct client *client = data;
    if (!strcmp(interface, wl_compositor_interface.name))
        client->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, version < 4 ? version : 4);
    else if (!strcmp(interface, wl_shm_interface.name))
        client->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    else if (!strcmp(interface, zwlr_layer_shell_v1_interface.name))
        client->shell = wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface, version < 4 ? version : 4);
}
static void removed(void *data, struct wl_registry *registry, uint32_t name) { (void)data; (void)registry; (void)name; }
static const struct wl_registry_listener registry_listener = { .global = global, .global_remove = removed };
static void init_layer(struct client *client, struct layer *layer, const char *name, uint32_t kind, char pattern) {
    layer->client = client; layer->pattern = pattern;
    layer->surface = wl_compositor_create_surface(client->compositor);
    layer->role = zwlr_layer_shell_v1_get_layer_surface(client->shell, layer->surface, NULL, kind, name);
    if (!layer->surface || !layer->role) die("cannot create layer");
    zwlr_layer_surface_v1_add_listener(layer->role, &role_listener, layer);
    if (pattern == 'S') {
        zwlr_layer_surface_v1_set_anchor(layer->role, ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
        zwlr_layer_surface_v1_set_size(layer->role, 96, 0);
        zwlr_layer_surface_v1_set_margin(layer->role, 0, 0, 0, 96);
    } else {
        zwlr_layer_surface_v1_set_anchor(layer->role, ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT |
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
        zwlr_layer_surface_v1_set_size(layer->role, 0, 0);
    }
    zwlr_layer_surface_v1_set_exclusive_zone(layer->role, -1);
    wl_surface_commit(layer->surface);
}
static void sync_layer(struct client *client, struct layer *layer) {
    while (!layer->configured) if (wl_display_dispatch(client->display) < 0) die("configure failed");
}
static void command(struct client *client, const char *text) {
    if (!strcmp(text, "A") || !strcmp(text, "B")) commit_pattern(&client->bg, *text);
    else if (!strcmp(text, "protect")) {
        if (client->protected.surface) die("protected layer already exists");
        init_layer(client, &client->protected, "hyprimate-post-wallpaper-protected", ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, 'C');
        sync_layer(client, &client->protected);
        commit_pattern(&client->protected, 'C');
    } else if (!strcmp(text, "unprotect")) {
        if (!client->protected.surface) die("no protected layer");
        zwlr_layer_surface_v1_destroy(client->protected.role);
        wl_surface_destroy(client->protected.surface);
        memset(&client->protected, 0, sizeof(client->protected));
        puts("unmapped C"); fflush(stdout);
    } else if (!strcmp(text, "quit")) exit(0);
    else die("unknown command");
}
int main(void) {
    struct client client = {0};
    client.display = wl_display_connect(NULL);
    if (!client.display) die("cannot connect");
    client.registry = wl_display_get_registry(client.display);
    wl_registry_add_listener(client.registry, &registry_listener, &client);
    if (wl_display_roundtrip(client.display) < 0 || !client.compositor || !client.shm || !client.shell) die("required globals missing");
    init_layer(&client, &client.bg, "hyprimate-post-wallpaper-background", ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, 'A');
    init_layer(&client, &client.bottom, "hyprimate-post-wallpaper-bottom", ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, 'S');
    sync_layer(&client, &client.bg); sync_layer(&client, &client.bottom);
    commit_pattern(&client.bg, 'A'); commit_pattern(&client.bottom, 'S');
    char line[128]; size_t used = 0;
    for (;;) {
        if (wl_display_dispatch_pending(client.display) < 0 || wl_display_flush(client.display) < 0) die("display failed");
        struct pollfd fds[2] = {{STDIN_FILENO, POLLIN, 0}, {wl_display_get_fd(client.display), POLLIN, 0}};
        int result; do result = poll(fds, 2, -1); while (result < 0 && errno == EINTR);
        if (result < 0 || fds[1].revents & (POLLERR | POLLHUP | POLLNVAL)) die("poll failed");
        if (fds[1].revents & POLLIN) if (wl_display_dispatch(client.display) < 0) die("display disconnected");
        if (fds[0].revents & (POLLIN | POLLHUP)) {
            char ch; ssize_t count = read(STDIN_FILENO, &ch, 1);
            if (count <= 0) break;
            if (ch == '\n') { line[used] = 0; command(&client, line); used = 0; }
            else if (used + 1 < sizeof(line)) line[used++] = ch;
            else die("command too long");
        }
    }
    while (buffers) {
        struct buffer *next = buffers->next;
        wl_buffer_destroy(buffers->object);
        munmap(buffers->memory, buffers->size);
        free(buffers);
        buffers = next;
    }
    wl_display_disconnect(client.display);
    return 0;
}
