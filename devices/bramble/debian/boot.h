// Included only in the installed/rescue PID 1. The earlier RAM experiment
// never gets this code and has no path that mounts a partition.
#include <linux/reboot.h>
#include <limits.h>

static volatile sig_atomic_t power_request;

static void on_signal(int sig) {
    power_request = sig;
}

static void shutdown_phone(int poweroff, int bootloader) {
    note("clean shutdown, poweroff=%d bootloader=%d", poweroff, bootloader);
    kill(-1, SIGTERM);
    sleep(2);
    kill(-1, SIGKILL);
    while (waitpid(-1, NULL, WNOHANG) > 0) {}
    sync();
    if (!access("/etc/t3/installed", F_OK)) {
        if (mount(NULL, "/", NULL, MS_REMOUNT|MS_RDONLY|MS_NOATIME, NULL))
            note("root remount: %s", strerror(errno));
        else
            note("root is read-only");
    }
    sync();
    if (bootloader)
        syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
                LINUX_REBOOT_CMD_RESTART2, "bootloader");
    reboot(poweroff ? RB_POWER_OFF : RB_AUTOBOOT);
}

static int run_early(const char *path, const char *a, const char *b) {
    int status;
    pid_t child = fork();
    if (!child) {
        execl(path, path, a, b, NULL);
        _exit(127);
    }
    if (child <= 0 || waitpid(child, &status, 0) != child || !WIFEXITED(status)) return 127;
    return WEXITSTATUS(status);
}

static int ours(void) {
    // The signed ramdisk carries this installation's private volume pin.
    unsigned char uuid[16];
    int pin = open("/t3/volume.uuid", O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
    if (pin < 0) return 0;
    unsigned char extra;
    int valid = read(pin, uuid, sizeof uuid) == sizeof uuid && read(pin, &extra, 1) == 0;
    close(pin);
    if (!valid) return 0;
    if (read_int("/sys/class/block/sda19/size", -1) != 228818904) return 0;
    FILE *f = fopen("/sys/class/block/sda19/uevent", "r");
    if (!f) return 0;
    char line[256];
    int ok = 0;
    while (fgets(line, sizeof line, f)) if (!strcmp(line, "PARTNAME=userdata\n")) ok = 1;
    fclose(f);
    if (!ok) return 0;
    int fd = open("/dev/sda19", O_RDONLY|O_CLOEXEC);
    if (fd < 0) return 0;
    unsigned char sb[256];
    ssize_t len = pread(fd, sb, sizeof sb, 1024);
    close(fd);
    return len == sizeof sb && sb[56] == 0x53 && sb[57] == 0xef &&
        !memcmp(sb + 104, uuid, sizeof uuid) && !memcmp(sb + 120, "T3_DEBIAN\0", 10);
}

static void boot_debian(void) {
    for (int i = 0; i < 10; ++i) {
        run_early("/t3/bin/mdev", "-s", NULL);
        if (!access("/dev/sda19", R_OK)) break;
        sleep(1);
    }
    if (!ours()) {
        note("no matching bramble Debian volume");
        return;
    }
    int check = run_early("/t3/e2fsck", "-p", "/dev/sda19");
    if (check > 1) {
        note("pre-mount check %d, leaving volume offline", check);
        return;
    }
    mkdir("/newroot", 0755);
    if (mount("/dev/sda19", "/newroot", "ext4", MS_NOATIME, "errors=remount-ro")) {
        note("mount Debian: %s", strerror(errno));
        return;
    }
    if (access("/newroot/etc/t3/installed", R_OK) ||
        access("/newroot/usr/local/sbin/t3-init", X_OK) ||
        access("/newroot/t3/bin/sh", X_OK) || access("/newroot/bin/bash", X_OK) ||
        access("/newroot/t3/bin/dropbear", X_OK) || access("/newroot/t3/host", R_OK)) {
        note("Debian root incomplete");
        umount("/newroot");
        return;
    }
    const char *mounts[] = {"/dev", "/sys", "/proc", "/run"};
    char dest[PATH_MAX];
    int moved = 0;
    note("handing off to Debian on userdata");
    for (; moved < 4; ++moved) {
        snprintf(dest, sizeof dest, "/newroot%s", mounts[moved]);
        if (mount(mounts[moved], dest, NULL, MS_MOVE, NULL)) break;
    }
    if (moved == 4)
        execl("/t3/bin/switch_root", "switch_root", "/newroot",
              "/usr/local/sbin/t3-init", "--installed", NULL);
    note("root handoff: %s", strerror(errno));
    while (moved > 0) {
        --moved;
        snprintf(dest, sizeof dest, "/newroot%s", mounts[moved]);
        mount(dest, mounts[moved], NULL, MS_MOVE, NULL);
    }
    umount("/newroot");
}

// The installed root may hand PID 1 to Debian. The ramdisk never takes this
// branch. An unconfirmed first test consumes its marker before exec, so even
// an early crash returns to the hardware-only init on the following boot.
static void enter_systemd(void) {
    const char *path = "/usr/lib/systemd/systemd";
    const char *ready = "/etc/t3/systemd-ready";
    if (access(path, X_OK) || access("/etc/systemd/system/t3-phone.target", R_OK)) return;
    if (access(ready, F_OK)) {
        if (rename("/etc/t3/systemd-once", "/etc/t3/systemd-attempt")) return;
        sync();
        pid_t guard = fork();
        if (guard < 0) return;
        if (!guard) {
            // Independent of D-Bus and the service manager during the trial.
            for (int i=0; i<180; ++i) {
                if (!access(ready, F_OK) || !access("/run/t3-trial-accepted", F_OK)) _exit(0);
                sleep(1);
            }
            note("systemd trial not confirmed, returning to recovery");
            sync();
            kill(1, SIGRTMIN+5);
            sleep(25);
            sync();
            reboot(RB_AUTOBOOT);
            _exit(1);
        }
    }
    // The RTC starts at the epoch. Seed the clock before the journal, timers
    // and user services start. timesyncd will correct it once Wi-Fi is up.
    struct stat saved;
    time_t floor = read_int("/t3/epoch", 0);
    if (!stat("/var/lib/systemd/timesync/clock", &saved) && saved.st_mtime > floor)
        floor = saved.st_mtime;
    if (floor > time(NULL) && clock_settime(CLOCK_REALTIME, &(struct timespec){.tv_sec=floor}))
        note("setting initial clock: %s", strerror(errno));
    // This kernel has tmpfs /dev, not devtmpfs. systemd 257 only subscribes
    // PID 1 to udev events on such a host if this pathname already exists at
    // exec. Reserve it on the fresh /run until systemd-udevd-control.socket
    // replaces it with the real socket. Without this, .device units time out.
    const char *control = "/run/udev/control";
    int reserved = 0;
    if (!access("/usr/lib/systemd/systemd-udevd", X_OK)) {
        mkdir("/run/udev", 0755);
        int fd = open(control, O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC, 0600);
        if (fd >= 0) {
            close(fd);
            reserved = 1;
        } else if (errno != EEXIST) note("udev control path: %s", strerror(errno));
    }
    note("starting Debian systemd");
    // Let Debian run its generators and select default.target normally.
    execl(path, path, "--system", "--crash-action=reboot", (char *)NULL);
    note("could not start Debian systemd: %s", strerror(errno));
    if (reserved) unlink(control);
}

static void start_system(int installed) {
    if (!installed) {
        setup();
        pid_t driver = fork();
        if (driver == 0) drivers();
        if (driver > 0 && waitpid(driver, NULL, 0) == driver) boot_debian();
        note("RAM recovery running");
        put("/sys/power/wake_lock", "t3-recovery");
    } else {
        kmsg = open("/dev/kmsg", O_WRONLY|O_CLOEXEC);
        note("Debian root online");
        setenv("PATH", "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin:/t3/bin", 1);
        setenv("LANG", "C.UTF-8", 1);
        put("/sys/power/wake_lock", "t3-development");
    }
    put("/sys/power/wake_unlock", "t3-trial");
    if (installed) enter_systemd();
    signal(SIGTERM, on_signal);
    signal(SIGUSR1, on_signal);
    signal(SIGUSR2, on_signal);
    signal(SIGINT, on_signal);
}
