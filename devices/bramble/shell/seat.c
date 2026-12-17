// Keep display ownership, input and the fixed hardware controls outside WPE.
#define _GNU_SOURCE
#include "../kms.h"
#include "wire.h"
#include "motion.h"
#include "power.h"
#include <arpa/inet.h>
#include <grp.h>
#include <linux/input.h>
#include <poll.h>
#include <pwd.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <time.h>

#define BACKLIGHT "/sys/class/backlight/panel0-backlight/brightness"
#define TORCH_LED "/sys/class/leds/led:torch_0/brightness"
#define TORCH_SWITCH "/sys/class/leds/led:switch_0/brightness"
#define BAT "/sys/class/power_supply/battery/"
#define STATE_DIR "/var/lib/t3-display"
#define RUN "/run/t3-display"
static int peer, brightness = 160, idle_seconds = 120, torch, asleep, dimmed, ignore_contact;
static uint32_t last_activity, torch_since, last_update;
static struct kms screen;
static volatile sig_atomic_t stopping;
static uint8_t *shared, *app_transition;
static struct motion motion;
static int finger_y, finger_down;
static int first_x, latest_x;
static uint32_t released_at;
static unsigned contacts;
static pid_t renderer;
static struct power_hold power_hold;
static pid_t power_worker;
struct sample {
    uint64_t time;
    uint32_t seq, copy_us, wait_us, touch_us;
    int page, effect, progress, skipped, cached;
};
static uint64_t input_time;
static int page, skipped, cached;
static struct sample history[256];
static unsigned samples;

static uint64_t micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static uint32_t millis(void) {
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

#include "viewfinder.h"

static int number(const char *path, int fallback) {
    FILE *f = fopen(path, "re");
    int result;
    if (!f) return fallback;
    if (fscanf(f, "%d", &result) != 1) result = fallback;
    fclose(f);
    return result;
}

static int write_number(const char *path, int n) {
    char buf[32];
    int len = snprintf(buf, sizeof buf, "%d\n", n);
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    int ok = write(fd, buf, len) == len;
    close(fd);
    return ok;
}

static void save_settings(void) {
    FILE *f = fopen(STATE_DIR "/settings.tmp", "we");
    if (f) {
        fprintf(f, "%d %d\n", brightness, idle_seconds);
        if (!fclose(f)) rename(STATE_DIR "/settings.tmp", STATE_DIR "/settings");
    }
}

static int toggle_torch(int on) {
    if (on && !torch && number(BAT "temp", 500) < 400 && number(BAT "capacity", 0) > 5) {
        // Continuous torch channel only. Leave the camera strobe alone.
        if (write_number(TORCH_LED, 75) && write_number(TORCH_SWITCH, 1) &&
            number(TORCH_SWITCH, 0) > 0) {
            torch_since = millis();
            return torch = 1;
        }
    } else if (on && torch) return 1;
    write_number(TORCH_SWITCH, 0);
    write_number(TORCH_LED, 0);
    return torch = 0;
}

// The CLI manages its own service and launcher PIDs. Report the actual
// listening socket, including during service restarts, without opening a session.
static int t3_listening(void) {
    static uid_t owner = (uid_t)-1;
    if (owner == (uid_t)-1) {
        struct passwd *user = getpwnam("phone");
        if (!user || !user->pw_uid) return 0;
        owner = user->pw_uid;
    }
    const char *tables[] = {"/proc/net/tcp", "/proc/net/tcp6"};
    for (size_t i = 0; i < sizeof tables / sizeof *tables; ++i) {
        FILE *f = fopen(tables[i], "re");
        if (!f) continue;
        char line[512];
        unsigned port, state, uid;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "%*u: %*32[0-9A-Fa-f]:%x %*s %x %*s %*s %*s %u",
                       &port, &state, &uid) == 3 && port == 3773 && state == 0x0a && uid == owner) {
                fclose(f);
                return 1;
            }
        }
        fclose(f);
    }
    return 0;
}

static void send_state(void) {
    int available = 0;
    FILE *mem = fopen("/proc/meminfo", "re");
    if (mem) {
        char line[160];
        while (fgets(line, sizeof line, mem))
            if (sscanf(line, "MemAvailable: %d", &available) == 1) break;
        fclose(mem);
    }
    struct event e = {.op=STATE, .time=millis(), .a=number(BAT "capacity", -1),
        .b=number(BAT "current_now", 0) > 0 && number("/sys/class/power_supply/usb/online", 0),
        .c=number("/sys/class/net/wlan0/carrier", 0) && !access("/run/wlan-ip", R_OK),
        .d=t3_listening(), .e=brightness, .f=number(BAT "temp", 0),
        .g=torch, .h=idle_seconds, .i=available/1024, .j=number(BAT "current_now", 0)/1000};
    if (e.c) {
        FILE *lease = fopen("/run/wlan-ip", "re");
        struct in_addr address;
        char ip[INET_ADDRSTRLEN];
        if (lease && fscanf(lease, "%15s", ip) == 1 && inet_pton(AF_INET, ip, &address) == 1)
            e.address = ntohl(address.s_addr);
        if (lease) fclose(lease);
    }
    transmit(peer, e);
    last_update = e.time;
}

static void command(unsigned op) {
    transmit(peer, (struct event){.op=op, .time=millis()});
}

#include "app.h"

// Queue an orderly systemd shutdown. Keep the input loop alive while the
// manager responds. No renderer data becomes a command or an argument.
static void request_poweroff(void) {
    int confirmed = consume_power_hold(&power_hold, millis());
    if (power_worker) return;
    if (!confirmed || asleep || page != POWER_PAGE || motion.kind) {
        command(POWER_OFF);  // a=0 reports rejection to the shell.
        return;
    }
    pid_t pid = fork();
    if (pid < 0) { command(POWER_OFF); return; }
    if (!pid) {
        signal(SIGTERM, SIG_DFL);
        close_range(3, ~0U, 0);
        execl("/usr/bin/systemctl", "systemctl", "--no-block", "--no-ask-password", "poweroff", NULL);
        _exit(1);
    }
    power_worker = pid;
}

static void poll_poweroff(void) {
    if (power_worker <= 0) return;
    int status;
    pid_t pid = waitpid(power_worker, &status, WNOHANG);
    if (!pid || (pid < 0 && errno == EINTR)) return;
    int ok = pid > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    power_worker = ok ? -1 : 0;  // Allow retry only on failure.
    transmit(peer, (struct event){.op=POWER_OFF, .a=ok});
}

static void sleep_screen(void) {
    power_hold.state = POWER_IDLE;
    close_app();
    if (asleep) return;
    asleep = 1;
    cam.touch = 0;
    camera_close(0);
    dimmed = 0;
    write_number(BACKLIGHT, 0);
    if (motion.kind) command(PRESENTED);
    motion.kind = motion.valid = motion.dragging = motion.dirty = 0;
    free(app_transition);
    app_transition = NULL;
    finger_down = 0;
    ignore_contact = 1;
    // Never light up a stale Notes or camera frame while WPE wakes.
    struct frame *black = kms_next(&screen);
    memset(black->pixels, 0, (size_t)black->stride * HEIGHT * sizeof *black->pixels);
    if (kms_present(&screen)) stopping = 1;
    else camera_clear_marker();
    command(BLANK);
}

static void activate(void) {
    last_activity = millis();
    if (asleep || dimmed) {
        write_number(BACKLIGHT, brightness);
        if (asleep) command(WAKE);
        asleep = dimmed = 0;
        send_state();
    }
}

static void release_motion(void) {
    int dy = finger_y-motion.origin;
    int beyond = motion.kind == SHADE_DOWN ? dy > 54 : dy < -48;
    // Mirror the shell's release thresholds. WebKit can be busy with a
    // layout at lift-off and should never hold the last drag frame still.
    settle_motion(&motion, beyond && abs(dy) > abs(latest_x-first_x), micros());
}

static void send_input(unsigned op, int x, int y) {
    if (op == DOWN) {
        if (motion.dragging) settle_motion(&motion, 1, micros());
        contacts++;
        ignore_contact = asleep;
        first_x = x;
    }
    if (ignore_contact && op != DOWN) return;
    activate();
    if (ignore_contact) return;
    if (op != MOVE) input_time = micros();
    finger_down = op != UP;
    finger_y = y;
    latest_x = x;
    if (op == UP) released_at = millis();
    track_motion(&motion, y);
    if (op == UP && motion.dragging) release_motion();
    if (op == DOWN)
        app_touch = page == APP_PAGE && app_ready && y >= APP_TOP && y < APP_TOP+app_height;
    if (app_touch) {
        if (op == UP) app_touched = millis();
        transmit(app_fd, (struct event){.op=op, .time=millis(), .a=x, .b=y-APP_TOP});
        if (op == UP) app_touch = 0;
        return;
    }
    transmit(peer, (struct event){.op=op, .time=millis(), .a=x, .b=y});
}

static void input_events(int fd) {
    static int x = -1, y = -1, slot, active, pending, dirty;
    struct input_event ev;
    while (read(fd, &ev, sizeof ev) == sizeof ev) {
        if (ev.type == EV_KEY && ev.value == 1) {
            if (ev.code == KEY_POWER) {
                if (asleep) activate(); else sleep_screen();
            }
            if (ev.code == KEY_VOLUMEUP || ev.code == KEY_VOLUMEDOWN) {
                activate();
                brightness += ev.code == KEY_VOLUMEUP ? 50 : -50;
                if (brightness < 12) brightness = 12;
                if (brightness > 1023) brightness = 1023;
                write_number(BACKLIGHT, brightness);
                save_settings();
                send_state();
            }
        } else if (ev.type == EV_SYN && ev.code == SYN_DROPPED) {
            power_hold.state = POWER_IDLE;
        } else if (ev.type == EV_ABS) {
            if (ev.code == ABS_MT_SLOT) slot = ev.value;
            if (slot && ev.code == ABS_MT_TRACKING_ID) power_hold.state = POWER_IDLE;
            if (slot != 0) continue;
            if (ev.code == ABS_MT_TRACKING_ID) pending = ev.value >= 0 ? DOWN : UP;
            if (ev.code == ABS_MT_POSITION_X) { x = ev.value; dirty = 1; }
            if (ev.code == ABS_MT_POSITION_Y) { y = ev.value; dirty = 1; }
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
            // Diagnostic input goes directly to send_input(), bypassing this gate.
            if (page == POWER_PAGE && !asleep && !motion.kind && (pending || (active && dirty)))
                power_touch(&power_hold, pending ? pending : MOVE, x / SCALE, y / SCALE, millis());
            if (x >= 0 && x < WIDTH && y >= 0 && y < HEIGHT) {
                if (pending) {
                    if (pending == DOWN) cam.touch = cam.shutter_touch = 0;
                    if (pending == UP && active && !ignore_contact && !asleep) {
                        cam.touch = millis();
                        // Require a distinct physical release over the shutter.
                        // Root diagnostic touch messages never reach this path.
                        int dx = x/SCALE-180, dy = y/SCALE-694;
                        cam.shutter_touch = cam.phase == LIVE && dx*dx + dy*dy <= 42*42;
                    }
                    send_input(pending, x / SCALE, y / SCALE);
                    active = pending == DOWN;
                } else if (active && dirty) send_input(MOVE, x / SCALE, y / SCALE);
            }
            pending = dirty = 0;
        }
    }
}

static void render_process(int channel, int pixels) {
    // On bramble CPUs 6 and 7 have twice the capacity of the little cores.
    cpu_set_t big;
    CPU_ZERO(&big);
    CPU_SET(6, &big);
    CPU_SET(7, &big);
    sched_setaffinity(0, sizeof big, &big);
    // PID and user namespaces are missing on this kernel. Keep this local-only
    // view in its own network namespace with no path to the server or the LAN.
    struct passwd *user = getpwnam("shellui");
    if (!user || !user->pw_uid || unshare(CLONE_NEWNET) ||
        setgroups(0, NULL) || setgid(user->pw_gid) || setuid(user->pw_uid) ||
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
        prctl(PR_SET_PDEATHSIG, SIGTERM) || chdir("/var/lib/shellui")) {
        perror("isolate WPE");
        _exit(1);
    }
    if (dup2(channel, 3) != 3 || dup2(pixels, 4) != 4 ||
        fcntl(3, F_SETFD, 0) || fcntl(4, F_SETFD, 0)) _exit(1);
    char *env[] = {"PATH=/usr/bin:/bin", "LANG=C.UTF-8", "HOME=/var/lib/shellui",
        "USER=shellui", "XDG_RUNTIME_DIR=/run/shellui", "WEBKIT_DISABLE_COMPOSITING_MODE=1",
        "WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1", "GIO_USE_VFS=local", NULL};
    char *args[] = {"/usr/local/libexec/t3-webkit", NULL};
    execve(args[0], args, env);
    perror("exec webkit");
    _exit(1);
}

static int paint(void) {
    struct frame *f = kms_next(&screen);
    uint64_t start = micros();
    int effect = motion.kind;
    int complete = !motion.kind || advance_motion(&motion, start);
    int cancelled = complete && motion.kind && motion.reverse;
    compose(&motion, f, app_transition ? app_transition : shared, motion.kind ? motion.position : 1);
    if (complete) motion.kind = STILL;
    if (!motion.kind) camera_overlay(f);
    if (!motion.kind) overlay_app(f);
    uint64_t copied = micros();
    if (kms_present(&screen)) return 0;
    camera_clear_marker();
    if (screen.flips) {
        // The downstream driver emits 0:0 timestamps on this DSI connector.
        uint64_t finished = micros();
        history[samples++ % 256] = (struct sample){finished, screen.sequence,
            (uint32_t)(copied-start), (uint32_t)(finished-copied),
            (uint32_t)(finished-input_time), page, effect,
            effect ? (int)(1000*motion.position+.5) : 1000, skipped, cached};
        skipped = 0;
    }
    if (screen.tick == 1 && !asleep) write_number(BACKLIGHT, brightness);
    if (!motion.kind) {
        free(app_transition);
        app_transition = NULL;
        if (!cancelled) memcpy(motion.previous, shared, FRAME_BYTES);
        motion.valid = 1;
        command(PRESENTED);
    }
    return 1;
}

static int receive(void) {
    struct event m;
    if (recv(peer, &m, sizeof m, 0) != sizeof m) return 0;
    switch (m.op) {
    case FRAME:
        if (m.d == APP_PAGE && page != APP_PAGE && !asleep && app_fd < 0 && !open_app())
            command(HOME);
        if (page == APP_PAGE && m.d != APP_PAGE) {
            // Capture just once for the outgoing animation. The WebKit shell
            // cannot read the app or receive a copy of its private pixels.
            if (m.a && motion.valid && !asleep && m.d != 1) {
                struct frame old = {.pixels=(uint32_t *)motion.previous, .stride=WIDTH};
                overlay_app(&old);
            }
            stop_mic();
            app_touched = 0;
            if (app_fd >= 0) transmit(app_fd, (struct event){.op=APP_MIC});
        }
        if (page != m.d) power_hold.state = POWER_IDLE;
        page = m.d;
        if (page == 1) close_app();
        motion.wallpaper = m.g == 1 ? shared + FRAME_BYTES : NULL;
        skipped = m.e;
        cached = m.f;
        if (asleep) { command(PRESENTED); return 1; }
        if (motion.kind) return 0;
        if (motion.valid && m.a > STILL && m.a < TRANSITIONS && m.b >= 80 && m.b <= 450) {
            if (page == APP_PAGE && app_ready) {
                app_transition = malloc(FRAME_BYTES);
                if (app_transition) {
                    memcpy(app_transition, shared, FRAME_BYTES);
                    struct frame next = {.pixels=(uint32_t *)app_transition, .stride=WIDTH};
                    overlay_app(&next);
                }
            }
            start_motion(&motion, &m, micros());
            track_motion(&motion, finger_y);
            if (motion.dragging && !finger_down) release_motion();
            return 1;
        }
        return paint();
    case APP_KEY:
        if (page == APP_PAGE && app_ready && !asleep && app_height < APP_HEIGHT)
            transmit(app_fd, (struct event){.op=APP_KEY, .a=m.a, .time=millis()});
        return 1;
    case SETTLE:
        settle_motion(&motion, m.a == 1, micros());
        return 1;
    case BRIGHTNESS:
        // Preview while dragging. Only the release updates persistent settings.
        if (m.b == 1) {
            if (!asleep && m.a >= 12 && m.a <= 1023) write_number(BACKLIGHT, m.a);
            return 1;
        }
        if (m.a >= 12 && m.a <= 1023 && !asleep && write_number(BACKLIGHT, m.a)) {
            brightness = m.a;
            save_settings();
        }
        break;
    case LOCK: sleep_screen(); break;
    case POWER_OFF: request_poweroff(); return 1;
    case CAMERA:
        if (m.a >= 0 && torch) toggle_torch(0);
        camera_request(m.a);
        break;
    case SHUTTER: camera_shutter(); return 1;
    case RECONNECT:
        if (!asleep && recently_touched()) {
            int fd = open("/run/t3-wifi-retry", O_WRONLY|O_CREAT|O_CLOEXEC, 0600);
            if (fd >= 0) close(fd);
        }
        break;
    case TORCH: toggle_torch(m.a == 1 && cam.phase <= 0 && !cam.child); break;
    case TIMEOUT:
        if (m.a == 30 || m.a == 60 || m.a == 120 || m.a == 300) {
            idle_seconds = m.a;
            save_settings();
        }
        break;
    case ACTIVE: power_hold.state = POWER_IDLE; camera_state(0); break;
    default: return 1;
    }
    send_state();
    return 1;
}

// Local root-only controls for diagnostics, including testing without fingers.
static void control(int fd) {
    char line[80] = {0};
    if (read(fd, line, sizeof line - 1) <= 0) return;
    int x, y;
    char action[16] = {0};
    int count = sscanf(line, "%15s %d %d", action, &x, &y);
    if (count == 3 && x >= 0 && x < WIDTH/SCALE && y >= 0 && y < HEIGHT/SCALE) {
        power_hold.state = POWER_IDLE;
        if (!strcmp(action, "down")) send_input(DOWN, x, y);
        if (!strcmp(action, "move")) send_input(MOVE, x, y);
        if (!strcmp(action, "up")) send_input(UP, x, y);
    } else if (!strcmp(action, "home")) { activate(); command(HOME); }
    else if (!strcmp(action, "lock")) sleep_screen();
    else if (!strcmp(action, "wake")) activate();
    else if (!strcmp(action, "reload")) command(RELOAD);
    else if (!strcmp(action, "reset")) samples = 0;
    else if (!strcmp(action, "stats")) {
        FILE *out = fopen(RUN "/stats", "we");
        if (out) {
            fprintf(out, "frames=%u flips=%u contacts=%u asleep=%d light=%d torch=%d fb=%u pid=%d camera=%d previews=%u page=%d\n",
                screen.tick, screen.flips, contacts, asleep, brightness, torch,
                screen.tick ? screen.frames[(screen.tick - 1) % 2].id : 0, renderer, cam.phase, cam.frames, page);
            fclose(out);
        }
        out = fopen(RUN "/frames", "we");
        if (out) {
            for (unsigned i = samples > 256 ? samples-256 : 0; i < samples; ++i) {
                const struct sample *s = &history[i % 256];
                fprintf(out, "%llu %u %u %u %u %d %d %d %d %d\n", (unsigned long long)s->time, s->seq,
                    s->copy_us, s->wait_us, s->touch_us, s->page, s->effect, s->progress, s->skipped, s->cached);
            }
            fclose(out);
        }
    }
}

static void stop(int unused) { (void)unused; stopping = 1; }

int main(void) {
    umask(077);
    if (geteuid() != 0 || kms_open(&screen)) return 1;
    mkdir(STATE_DIR, 0700);
    mkdir(RUN, 0700);
    FILE *opts = fopen(STATE_DIR "/settings", "re");
    if (opts) {
        int level, idle;
        if (fscanf(opts, "%d%d", &level, &idle) == 2 &&
            level >= 12 && level <= 1023 && idle >= 30 && idle <= 300) {
            brightness = level;
            idle_seconds = idle;
        }
        fclose(opts);
    }
    int pixels = memfd_create("t3-frame", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (pixels < 0 || ftruncate(pixels, SHARED_BYTES) ||
        fcntl(pixels, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) return 1;
    shared = mmap(NULL, SHARED_BYTES, PROT_READ, MAP_SHARED, pixels, 0);
    motion.previous = malloc(FRAME_BYTES);
    if (!motion.previous) return 1;
    int sv[2];
    if (shared == MAP_FAILED || socketpair(AF_UNIX, SOCK_SEQPACKET|SOCK_CLOEXEC, 0, sv)) return 1;
    renderer = fork();
    if (renderer < 0) return 1;
    if (!renderer) render_process(sv[1], pixels);
    cpu_set_t display_cpu;
    CPU_ZERO(&display_cpu);
    CPU_SET(7, &display_cpu);
    // Ordinary scheduling only. A failed affinity hint is harmless.
    sched_setaffinity(0, sizeof display_cpu, &display_cpu);
    setpriority(PRIO_PROCESS, 0, -4);
    close(sv[1]);
    close(pixels);
    peer = sv[0];
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    signal(SIGPIPE, SIG_IGN);
    unlink(RUN "/control");
    if (mkfifo(RUN "/control", 0600)) return 1;
    struct pollfd fds[7] = {{peer, POLLIN, 0}, {open(RUN "/control", O_RDWR|O_NONBLOCK|O_CLOEXEC), POLLIN, 0}};
    int n = 2;
    for (int i = 0; i < 16 && n < 5; i++) {
        char name[80] = {0}, path[64];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY|O_NONBLOCK|O_CLOEXEC);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (strcmp(name,"fts") && strcmp(name,"gpio-keys") && strcmp(name,"qpnp_pon")) close(fd);
        else fds[n++] = (struct pollfd){fd, POLLIN, 0};
    }
    fprintf(stderr, "DSI %s, %d input devices\n", screen.mode.name, n - 2);
    last_activity = millis();
    send_state();
    while (!stopping) {
        fds[n] = (struct pollfd){cam.fd, POLLIN, 0};
        fds[n+1] = (struct pollfd){app_fd, POLLIN, 0};
        int animating = motion.kind && (!motion.dragging || motion.dirty);
        int busy = motion.dragging || cam.child > 0 || cam.writer > 0 || power_worker > 0;
        int rc = poll(fds, n+2, animating ? 0 : busy ? 80 : 1000);
        if (rc < 0 && errno != EINTR) break;
        if (app_fd >= 0 && fds[n+1].revents) app_frame();
        if (fds[0].revents & (POLLHUP | POLLERR)) break;
        if ((fds[0].revents & POLLIN) && !receive()) break;
        if (fds[1].revents & POLLIN) control(fds[1].fd);
        for (int i = 2; i < n; ++i)
            if (fds[i].revents & POLLIN) input_events(fds[i].fd);
        if (cam.fd >= 0 && fds[n].fd == cam.fd && fds[n].revents) camera_read();
        camera_poll();
        mic_poll();
        poll_poweroff();
        if (motion.dragging && !finger_down && millis()-released_at > 600)
            settle_motion(&motion, 1, micros());
        if (motion.kind && (!motion.dragging || motion.dirty) && !paint()) break;
        if (cam.dirty && !motion.kind && motion.valid && !asleep) {
            struct frame *f = kms_next(&screen);
            compose(&motion, f, motion.previous, 1);
            camera_overlay(f);
            if (kms_present(&screen)) break;
        }
        uint32_t now = millis(), idle = now - last_activity;
        if (torch && (now - torch_since >= 120000 || number(BAT "temp", 500) >= 400 ||
            number(BAT "capacity", 0) <= 5)) { toggle_torch(0); send_state(); }
        if (!asleep && idle > (uint32_t)idle_seconds * 1000) sleep_screen();
        if (!asleep && !dimmed && idle > (uint32_t)idle_seconds * 1000 - 12000) {
            dimmed = 1;
            write_number(BACKLIGHT, brightness > 35 ? 35 : brightness);
        }
        if (!asleep && now - last_update > 5000) send_state();
    }
    if (torch) toggle_torch(0);
    camera_close(0);
    if (cam.child > 0) kill(cam.child, SIGKILL);
    close_app();
    kill(renderer, SIGTERM);
    waitpid(renderer, NULL, 0);
    fprintf(stderr, "display stopped after %u frames\n", screen.tick);
    return stopping ? 0 : 1;
}
