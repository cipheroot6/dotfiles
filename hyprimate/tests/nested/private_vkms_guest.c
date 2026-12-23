/* PID 1 in a disposable VM: draw into alternating vkms dumb buffers and
 * record the DRM page-flip events. This is not compositor or hardware timing. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

static void fail(const char *what) {
    fprintf(stderr, "VKMS_ERROR %s: %s\n", what, strerror(errno));
    fflush(stderr);
    reboot(RB_POWER_OFF);
    _exit(1);
}

struct buffer { uint32_t handle, fb, pitch; uint64_t size; void *map; };
static struct buffer make_buffer(int fd, unsigned width, unsigned height) {
    struct drm_mode_create_dumb create = { .width = width, .height = height, .bpp = 32 };
    if (ioctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &create)) fail("create dumb buffer");
    struct buffer b = { .handle = create.handle, .pitch = create.pitch, .size = create.size };
    if (drmModeAddFB(fd, width, height, 24, 32, b.pitch, b.handle, &b.fb)) fail("add framebuffer");
    struct drm_mode_map_dumb map = { .handle = b.handle };
    if (ioctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &map)) fail("map dumb buffer");
    b.map = mmap(NULL, b.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, map.offset);
    if (b.map == MAP_FAILED) fail("mmap framebuffer");
    return b;
}

static uint64_t clock_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) fail("clock_gettime");
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static unsigned received;
static uint64_t last_ns;
static void flipped(int fd, unsigned sequence, unsigned sec, unsigned usec, void *data) {
    (void)fd;
    uint64_t stamp = (uint64_t)sec * 1000000000 + (uint64_t)usec * 1000;
    uint64_t requested = *(uint64_t *)data;
    if (!stamp || stamp <= last_ns || stamp < requested || stamp > clock_ns()) {
        errno = EPROTO;
        fail("invalid page-flip monotonic timestamp");
    }
    printf("VKMS_FLIP {\"index\":%u,\"sequence\":%u,\"request_ns\":%llu,\"present_ns\":%llu}\n",
           received, sequence, (unsigned long long)requested, (unsigned long long)stamp);
    fflush(stdout);
    last_ns = stamp;
    ++received;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/dev", 0755);
    if (mount("proc", "/proc", "proc", 0, NULL) || mount("sysfs", "/sys", "sysfs", 0, NULL) ||
        mount("devtmpfs", "/dev", "devtmpfs", 0, NULL)) fail("mount guest filesystems");
    int module = open("/vkms.ko", O_RDONLY | O_CLOEXEC);
    if (module < 0 || syscall(SYS_finit_module, module, "", 0)) fail("load guest vkms");
    close(module);
    int fd = open("/dev/dri/card0", O_RDWR | O_CLOEXEC);
    if (fd < 0) fail("open guest vkms card");
    drmVersionPtr version = drmGetVersion(fd);
    if (!version || strcmp(version->name, "vkms")) { errno = ENODEV; fail("guest card is not vkms"); }
    drmFreeVersion(version);
    uint64_t cap = 0;
    if (drmGetCap(fd, DRM_CAP_TIMESTAMP_MONOTONIC, &cap) || !cap) { errno = ENOTSUP; fail("monotonic timestamp capability"); }
    drmModeRes *res = drmModeGetResources(fd);
    if (!res) fail("get resources");
    drmModeConnector *connector = NULL;
    for (int i = 0; i < res->count_connectors; ++i) {
        connector = drmModeGetConnector(fd, res->connectors[i]);
        if (connector && connector->connection == DRM_MODE_CONNECTED && connector->count_modes) break;
        if (connector) drmModeFreeConnector(connector);
        connector = NULL;
    }
    if (!connector) { errno = ENODEV; fail("no connected vkms output"); }
    drmModeEncoder *encoder = drmModeGetEncoder(fd, connector->encoder_id);
    if (!encoder || !encoder->crtc_id) { errno = ENODEV; fail("no vkms CRTC"); }
    drmModeModeInfo mode = connector->modes[0];
    struct buffer buffers[2] = { make_buffer(fd, mode.hdisplay, mode.vdisplay), make_buffer(fd, mode.hdisplay, mode.vdisplay) };
    if (drmModeSetCrtc(fd, encoder->crtc_id, buffers[0].fb, 0, 0, &connector->connector_id, 1, &mode)) fail("initial modeset");
    printf("VKMS_DEVICE {\"driver\":\"vkms\",\"width\":%u,\"height\":%u,\"clock\":\"CLOCK_MONOTONIC\"}\n", mode.hdisplay, mode.vdisplay);
    drmEventContext context = { .version = DRM_EVENT_CONTEXT_VERSION, .page_flip_handler = flipped };
    for (unsigned i = 0; i < 12; ++i) {
        struct buffer *b = &buffers[(i + 1) % 2];
        /* A visible moving colored bar, written before the corresponding flip. */
        for (unsigned y = 0; y < mode.vdisplay; ++y) {
            uint32_t *row = (uint32_t *)((char *)b->map + y * b->pitch);
            for (unsigned x = 0; x < mode.hdisplay; ++x)
                row[x] = ((x + i * 37) % mode.hdisplay < mode.hdisplay / 3) ? 0x00f05020 : 0x002040c0;
        }
        uint64_t requested = clock_ns();
        if (drmModePageFlip(fd, encoder->crtc_id, b->fb, DRM_MODE_PAGE_FLIP_EVENT, &requested)) fail("request page flip");
        struct pollfd p = { .fd = fd, .events = POLLIN };
        int ready;
        do { ready = poll(&p, 1, 5000); } while (ready < 0 && errno == EINTR);
        if (ready != 1 || !(p.revents & POLLIN)) { errno = ETIMEDOUT; fail("page flip event"); }
        if (drmHandleEvent(fd, &context)) fail("handle page flip");
        if (received != i + 1) { errno = EPROTO; fail("unexpected page flip event count"); }
    }
    printf("VKMS_COMPLETE {\"flips\":%u,\"scope\":\"guest kernel vkms page-flips only; no compositor or hardware qualification\"}\n", received);
    sync();
    reboot(RB_POWER_OFF);
    _exit(0);
}
