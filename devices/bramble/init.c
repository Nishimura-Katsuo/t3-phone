// PID 1 for bramble. Only the T3_DEBIAN build can mount the installed OS.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int kmsg = -1;

static void note(const char *fmt, ...) {
    char buf[384];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    dprintf(2, "%s\n", buf);
    if (kmsg >= 0) dprintf(kmsg, "<5>t3-linux: %s\n", buf);
}

static void put(const char *path, const char *s) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        if (write(fd, s, strlen(s)) < 0) note("%s: %s", path, strerror(errno));
        close(fd);
    }
}

static void node(const char *path, int major, int minor, mode_t mode) {
    mknod(path, S_IFCHR | mode, makedev(major, minor));
}

static void setup(void) {
#ifdef T3_DEBIAN
    mount("tmpfs", "/run", "tmpfs", MS_NOSUID|MS_NODEV, "mode=0755,size=1536m");
#endif
    umask(0);
    mount("tmpfs", "/dev", "tmpfs", MS_NOSUID, "mode=0755");
    node("/dev/null", 1, 3, 0666);
    node("/dev/zero", 1, 5, 0666);
    node("/dev/random", 1, 8, 0666);
    node("/dev/urandom", 1, 9, 0666);
    node("/dev/kmsg", 1, 11, 0600);
    node("/dev/tty", 5, 0, 0666);
    node("/dev/console", 5, 1, 0600);
    node("/dev/ptmx", 5, 2, 0666);
    mkdir("/dev/pts", 0755);
    mkdir("/dev/shm", 01777);
    umask(022);
    for (int i = 0; i < 3; i++) close(i);
    open("/dev/null", O_RDONLY);
    open("/run/boot.log", O_CREAT | O_WRONLY | O_APPEND, 0600);
    dup2(1, 2);
    kmsg = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    note("bramble standalone init pid=%d", getpid());
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    mount("devpts", "/dev/pts", "devpts", 0, "mode=0620,gid=0");
    mount("configfs", "/sys/kernel/config", "configfs", 0, NULL);
    mount("pstore", "/sys/fs/pstore", "pstore", 0, NULL);
    if (symlink("/proc/self/fd", "/dev/fd")) note("fd link: %s", strerror(errno));
    put("/proc/sys/kernel/hostname", "t3-bramble");
    put("/proc/sys/kernel/panic", "5");
    // There is no Android ueventd here. Only use the bundled firmware files.
    put("/sys/class/firmware/timeout", "2");
    put("/sys/module/firmware_class/parameters/path", "/lib/firmware");
    put("/sys/power/wake_lock", "t3-trial");
    setenv("PATH", "/t3/bin", 1);
    setenv("HOME", "/root", 1);
    setenv("TERM", "linux", 1);
}

// finit_module doesn't pick up the bootloader's module parameters on its own.
static char cmdline[8192];
static const char *module_args(const char *path) {
    const char *name = strrchr(path, '/') + 1;
    size_t len = strcspn(name, ".");
    for (const char *p = cmdline; *p; p += strlen(p) + 1) {
        if (!strncmp(p, name, len) && p[len] == '.') {
            const char *arg = p + len + 1;
            if (!strcmp(arg, "async_probe=1") ||
                (!strcmp(name, "msm_drm.ko") && !strncmp(arg, "dsi_display0=", 13)))
                return arg;
        }
    }
    return "";
}

static int load(const char *path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        note("open %s: %s", path, strerror(errno));
        return 0;
    }
    int rc = syscall(SYS_finit_module, fd, module_args(path), 0);
    if (rc && errno != EEXIST) note("load %s: %s", path, strerror(errno));
    close(fd);
    return !rc;
}

static void drivers(void) {
    char line[200];
    FILE *cmd = fopen("/proc/cmdline", "r");
    if (cmd) {
        if (fgets(cmdline, sizeof cmdline - 1, cmd)) {
            for (char *p = cmdline; *p; ++p)
                if (*p == ' ' || *p == '\n') *p = 0;
        }
        fclose(cmd);
    }
    FILE *fp = fopen("/t3/modules", "r");
    int n = 0;
    if (!fp) _exit(2);
    while (fgets(line, sizeof line, fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "/lib/modules/", 13)) n += load(line);
    }
    fclose(fp);
    note("loaded %d vendor boot modules", n);
    load("/t3/touch_offload.ko");
    load("/t3/heatmap.ko");
    load("/t3/ftm5.ko");
    note("driver pass done");
    _exit(0);
}

static long uptime_sec(void) {
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec;
}

static int read_int(const char *path, int fallback) {
    FILE *f = fopen(path, "r");
    int value;
    if (!f) return fallback;
    if (fscanf(f, "%d", &value) != 1) value = fallback;
    fclose(f);
    return value;
}

#ifdef T3_DEBIAN
#include "debian/boot.h"
int main(int argc, char **argv) {
    if (getpid() != 1) return 1;
    int installed = argc == 2 && !strcmp(argv[1], "--installed");
    start_system(installed);
    long start = uptime_sec();
#else
int main(void) {
    if (getpid() != 1) return 1;
    setup();
    if (fork() == 0) drivers();
    long start = uptime_sec(), deadline = start + 180;
#endif
    pid_t usb = 0;
    for (;;) {
        int status;
        pid_t pid;
        while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
            if (pid == usb) {
                note("USB helper exit %d", status);
                usb = 0;
            }
        }
        if (!usb) {
            usb = fork();
            if (!usb) {
                execl("/t3/bin/sh", "sh", "/t3/usb.sh", NULL);
                _exit(127);
            }
            if (usb < 0) usb = 0;
        }
        long now = uptime_sec();
        int temp = read_int("/sys/class/power_supply/battery/temp", -1);
        int level = read_int("/sys/class/power_supply/battery/capacity", -1);
#ifdef T3_DEBIAN
        int charging = read_int("/sys/class/power_supply/usb/online", 0);
        if ((now - start) % 60 == 0)
            note("uptime=%ld battery=%d temp=%d usb=%d", now, level, temp, charging);
        int stop = temp >= 430 || (level >= 0 && level <= 5 && !charging && now > start + 30);
        int loader = power_request == SIGUSR2 || !access("/run/bootloader", F_OK);
        if (stop || power_request || loader || !access("/run/return", F_OK))
            shutdown_phone(stop || power_request == SIGUSR1, loader && !stop);
#else
        // Only a logged-in client can extend the trial, in ten-minute increments.
        if (!unlink("/run/extend")) {
            deadline = now + 600;
            note("SSH operator extended trial");
        }
        if ((now - start) % 30 == 0)
            note("uptime=%ld battery=%d temp=%d return_at=%ld", now, level, temp, deadline);
        if (now >= deadline || temp >= 430 || (level >= 0 && level <= 5 && now > start + 30)
            || !access("/run/return", F_OK)) {
            note("returning to installed boot");
            reboot(RB_AUTOBOOT);
        }
#endif
        sleep(1);
    }
}
