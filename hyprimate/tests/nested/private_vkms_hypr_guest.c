/* Minimal VM init. The only host export is the staged read-only runtime. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static void die(const char *what) {
    perror(what);
    fflush(NULL);
    reboot(RB_POWER_OFF);
    _exit(1);
}
static void load(const char *name) {
    int fd = open(name, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || syscall(SYS_finit_module, fd, "", 0)) die(name);
    close(fd);
}
int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    mkdir("/proc", 0755); mkdir("/sys", 0755); mkdir("/dev", 0755);
    mkdir("/mnt", 0755); mkdir("/usr", 0755); mkdir("/tmp", 01777); mkdir("/etc", 0755);
    if (mount("proc", "/proc", "proc", 0, NULL) || mount("sysfs", "/sys", "sysfs", 0, NULL) ||
        mount("devtmpfs", "/dev", "devtmpfs", 0, NULL)) die("mount guest filesystems");
    mkdir("/dev/shm", 01777);
    if (mount("tmpfs", "/dev/shm", "tmpfs", 0, "mode=1777")) die("mount shared memory");
    mkdir("/dev/pts", 0755);
    if (mount("devpts", "/dev/pts", "devpts", 0, "mode=620,ptmxmode=666"))
        die("mount guest pseudoterminals");
    mkdir("/dev/input", 0755);
    if (mount("tmpfs", "/dev/input", "tmpfs", 0, "mode=0755")) die("isolate guest input");
    load("/netfs.ko"); load("/9pnet.ko"); load("/9pnet_virtio.ko"); load("/9p.ko"); load("/vkms.ko");
    if (mount("runtime", "/mnt", "9p", MS_RDONLY, "trans=virtio,version=9p2000.L") ||
        mount("/mnt/usr", "/usr", NULL, MS_BIND | MS_RDONLY, NULL)) die("mount staged runtime");
    if (!access("/mnt/swarm-mode", F_OK) || !access("/mnt/smoke-manifest", F_OK) ||
        !access("/mnt/bubble-manifest", F_OK) || !access("/mnt/worker-proof", F_OK) ||
        !access("/mnt/paper-mode", F_OK) || !access("/mnt/liquid-mode", F_OK) ||
        !access("/mnt/lava-mode", F_OK) || !access("/mnt/cube-mode", F_OK) ||
        !access("/mnt/rotation-pairs", F_OK) || !access("/mnt/retained-close", F_OK)) {
        int worker = !access("/mnt/worker-proof", F_OK);
        mkdir("/evidence", 0755);
        mkdir("/etc/fonts", 0755);
        if (worker) {
            mkdir("/evidence-export", 0755);
            if (mount("tmpfs", "/evidence", "tmpfs", 0, "mode=1777") ||
                mount("evidence", "/evidence-export", "9p", 0, "trans=virtio,version=9p2000.L"))
                die("mount worker evidence filesystems");
        } else if (mount("evidence", "/evidence", "9p", 0, "trans=virtio,version=9p2000.L"))
            die("mount evidence export");
        if (mount("/mnt/etc/fonts", "/etc/fonts", NULL, MS_BIND | MS_RDONLY, NULL))
            die("mount staged fonts");
    }
    if (!access("/mnt/worker-proof", F_OK)) {
        char self[128];
        ssize_t len = readlink("/proc/self/exe", self, sizeof(self) - 1);
        if (len < 0) die("authenticate guest init");
        self[len] = '\0';
        if (strcmp(self, "/init")) die("unexpected guest init");
        int marker = open("/worker-init-auth", O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0444);
        if (marker < 0 || write(marker, "hyprimate-vkms-init-v1\n", 23) != 23 || close(marker))
            die("authenticate worker guest");
        if (mkdir("/opt", 0755) || symlink("/mnt/project/tests/nested", "/opt/nested"))
            die("private witness paths");
    }
    if (!access("/mnt/nix", F_OK)) {
        if (mkdir("/nix", 0755) || mount("/mnt/nix", "/nix", NULL, MS_BIND | MS_RDONLY, NULL))
            die("mount staged private runtime dependencies");
    }
    symlink("usr/lib", "/lib"); symlink("usr/lib", "/lib64");
    if (mkdir("/bin", 0755) || symlink("/usr/bin/bash", "/bin/sh")) die("guest shell");
    if (chmod("/dev/dri/card0", 0666) || chmod("/tmp", 01777)) die("guest permissions");
    FILE *passwd = fopen("/etc/passwd", "w");
    if (!passwd) die("guest passwd");
    fputs("root:x:0:0:root:/root:/usr/bin/bash\nguest:x:1000:1000:guest:/tmp/home:/usr/bin/bash\n", passwd);
    fclose(passwd);
    if (mkdir("/tmp/home", 0700) || chown("/tmp/home", 1000, 1000) ||
        mkdir("/tmp/runtime", 0700) || chown("/tmp/runtime", 1000, 1000)) die("guest runtime");
    pid_t child = fork();
    if (child < 0) die("fork guest smoke");
    if (!child) {
        if (setgid(1000) || setuid(1000)) die("drop guest privileges");
        execl("/usr/bin/bash", "bash", "/mnt/smoke.sh", NULL);
        die("start guest smoke");
    }
    int status;
    if (waitpid(child, &status, 0) < 0) die("wait guest smoke");
    printf("HYPR_GUEST_EXIT %d\n", WIFEXITED(status) ? WEXITSTATUS(status) : 128);
    fflush(NULL);
    reboot(RB_POWER_OFF);
    _exit(0);
}
