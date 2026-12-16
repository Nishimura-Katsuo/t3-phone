// T3 supplies pixels only. Its socket never enters the device command parser.
static int app_height = APP_HEIGHT;
static int app_fd = -1, app_ready, app_touch;
static pid_t app_pid;
static uint8_t *app_pixels, *app_last;
static int app_flipped;

#include "mic-seat.h"
static void close_app(void) {
    stop_mic();
    if (app_fd < 0) return;
    transmit(peer, (struct event){.op=APP_KEY});
    close(app_fd);
    app_fd = -1;
    app_ready = app_touch = 0;
    kill(-app_pid, SIGTERM);
    waitpid(app_pid, NULL, 0);
    munmap(app_pixels, SHARED_BYTES);
    app_last = NULL;
}

static int open_app(void) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET|SOCK_CLOEXEC, 0, pair)) return 0;
    int fd = memfd_create("t3-app", MFD_CLOEXEC|MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, SHARED_BYTES) ||
        fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL)) goto fail;
    app_pixels = mmap(NULL, SHARED_BYTES, PROT_READ, MAP_SHARED, fd, 0);
    if (app_pixels == MAP_FAILED) goto fail;
    if ((app_pid = fork()) < 0) {
        app_last = NULL;
        munmap(app_pixels, SHARED_BYTES);
        goto fail;
    }
    if (!app_pid) {
        setpgid(0, 0);
        signal(SIGTERM, SIG_DFL);
        if (dup2(pair[1], 3) < 0 || dup2(fd, 4) < 0 ||
            fcntl(3, F_SETFD, 0) || fcntl(4, F_SETFD, 0) ||
            prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) _exit(1);
        close_range(5, ~0U, 0);
        execl("/usr/bin/python3", "python3", "-I", "/opt/t3-phone/shell/t3-view.py", NULL);
        _exit(1);
    }
    setpgid(app_pid, app_pid);
    app_fd = pair[0];
    close(pair[1]);
    close(fd);
    return 1;
fail:
    if (fd >= 0) close(fd);
    close(pair[0]);
    close(pair[1]);
    return 0;
}

static void overlay_app(struct frame *f) {
    if (!app_ready || page != APP_PAGE || asleep) return;
    for (int y = 0; y < app_height*SCALE; ++y)
        memcpy(f->pixels+(y+APP_TOP*SCALE)*f->stride, app_last+(app_flipped ? app_height*SCALE-1-y : y)*WIDTH*4, WIDTH*4);
}

static void app_frame(void) {
    struct event e;
    ssize_t size = recv(app_fd, &e, sizeof e, MSG_DONTWAIT);
    if (size == sizeof e && e.op == APP_MIC) {
        set_mic(e.a == 1);
        return;
    }
    if (size != sizeof e || e.op != FRAME) {
        close_app();
        if (page == APP_PAGE && !asleep) command(HOME);
        return;
    }
    int height = e.a == APP_HEIGHT-KEY_HEIGHT ? e.a : APP_HEIGHT;
    if (!app_ready || app_height != height)
        transmit(peer, (struct event){.op=APP_KEY, .a=height != APP_HEIGHT});
    app_height = height;
    app_last = app_pixels + (e.b == 1 ? FRAME_BYTES : 0);
    app_flipped = e.c == 1;
    app_ready = 1;
    transmit(app_fd, (struct event){.op=PRESENTED});
    if (page != APP_PAGE || asleep || motion.kind || !motion.valid) return;
    struct frame *f = kms_next(&screen);
    // Only the chrome and optional keyboard are visible behind the app.
    for (int y = 0; y < HEIGHT; ++y) {
        if (y == APP_TOP*SCALE) y += app_height*SCALE;
        memcpy(f->pixels+y*f->stride, motion.previous+y*WIDTH*4, WIDTH*4);
    }
    overlay_app(f);
    if (kms_present(&screen)) stopping = 1;
}
