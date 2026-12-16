#pragma once
#include "../camera/size.h"
#include <jpeglib.h>
#include <libyuv.h>

#define CAMERA_RUN "/opt/t3-phone/camera/run.sh"
#define CAMERA_PATTERN "/usr/local/libexec/t3-pattern"
#define CAMERA_FLAG RUN "/camera-active"
#define TEST_SOURCE RUN "/test-pattern"
enum { VIEW_TOP=104*SCALE, VIEW_H=480*SCALE, STARTING=1, LIVE=2 };
_Static_assert(VIEW_TOP + VIEW_H < HEIGHT && WIDTH*4 == VIEW_H*3, "4:3 viewfinder");

struct camera {
    int fd, phase, id, test, pending, dirty, shutter_touch;
    uint32_t last_frame, touch, closing, frames;
    size_t received;
    pid_t child, writer;
    uint8_t *input, *portrait, *scaled;
};
static struct camera cam = {.fd=-1, .pending=-1};

static int camera_enabled(void) {
    return !access("/etc/t3/camera-enabled", F_OK) && !access(CAMERA_RUN, X_OK);
}

static void camera_state(int saved) {
    int available = !access(TEST_SOURCE, F_OK) || camera_enabled();
    transmit(peer, (struct event){.op=LENS, .a=available, .b=cam.phase, .c=cam.id, .d=saved,
        .e=cam.test, .f=PREVIEW_H, .g=PREVIEW_W});
}

static void camera_close(int phase) {
    cam.shutter_touch = 0;
    cam.touch = 0;
    if (cam.fd >= 0) close(cam.fd);
    cam.fd = -1;
    if (cam.child > 0 && !cam.closing) {
        kill(cam.child, SIGTERM);
        cam.closing = millis();
    }
    cam.pending = -1;
    cam.phase = phase;
    cam.dirty = cam.received = 0;
    free(cam.input); free(cam.portrait); free(cam.scaled);
    cam.input = cam.portrait = cam.scaled = NULL;
    camera_state(0);
}

// The marker is also checked by the host screenshot tool. Remove it only
// when a new, non-camera frame has actually reached the panel.
static void camera_clear_marker(void) {
    if (cam.phase != LIVE || cam.test) unlink(CAMERA_FLAG);
}

static void camera_launch(int id) {
    int ends[2];
    cam.id = id;
    cam.phase = STARTING;
    cam.last_frame = millis();
    cam.frames = 0;
    if (pipe2(ends, O_CLOEXEC)) { camera_close(-1); return; }
    cam.input = malloc(PREVIEW_BYTES);
    cam.portrait = malloc(PREVIEW_BYTES);
    cam.scaled = malloc(WIDTH*VIEW_H*3/2);
    if (!cam.input || !cam.portrait || !cam.scaled) {
        close(ends[0]); close(ends[1]); camera_close(-1); return;
    }
    cam.child = fork();
    if (cam.child == 0) {
        char name[] = {(char)('0'+id), '\0'};
        signal(SIGTERM, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() == 1) _exit(1);
        int log = open(RUN "/camera.log", O_CREAT|O_TRUNC|O_WRONLY|O_CLOEXEC, 0600);
        if (log < 0 || dup2(log, 2) < 0 || dup2(ends[1], 1) < 0) _exit(1);
        if (cam.test) {
            if (setgroups(0, NULL) || setgid(65534) || setuid(65534)) _exit(1);
            execl(CAMERA_PATTERN, CAMERA_PATTERN, NULL);
        } else execl("/bin/bash", "bash", CAMERA_RUN, "preview", name, NULL);
        _exit(1);
    }
    close(ends[1]);
    cam.fd = ends[0];
    if (cam.child < 0 || fcntl(cam.fd, F_SETFL, O_NONBLOCK) < 0) { camera_close(-1); return; }
    camera_state(0);
}

static int recently_touched(void) {
    int ok = cam.touch && millis()-cam.touch < 1500;
    cam.touch = 0;
    return ok;
}

static void camera_request(int id) {
    if (id == -1) { camera_close(0); return; }
    if (asleep || id < 0 || id > 2) return;
    int test = !access(TEST_SOURCE, F_OK);
    if (!test && (!recently_touched() || !camera_enabled())) { camera_close(-1); return; }
    camera_close(STARTING);
    cam.test = test;
    if (cam.child > 0) cam.pending = id;
    else camera_launch(id);
}

#define PLANES(p,w,h) (p), (w), (p)+(w)*(h), (w)/2, (p)+(w)*(h)*5/4, (w)/2
static int rotate_frame(void) {
    int front = cam.id == 1;
    if (I420Rotate(PLANES(cam.input,PREVIEW_W,PREVIEW_H), PLANES(cam.portrait,PREVIEW_H,PREVIEW_W),
            PREVIEW_W, PREVIEW_H, front ? kRotate270 : kRotate90)) return -1;
    if (front) {
        if (I420Mirror(PLANES(cam.portrait,PREVIEW_H,PREVIEW_W), PLANES(cam.input,PREVIEW_H,PREVIEW_W),
                PREVIEW_H, PREVIEW_W)) return -1;
        uint8_t *swap = cam.input; cam.input = cam.portrait; cam.portrait = swap;
    }
    return I420Scale(PLANES(cam.portrait,PREVIEW_H,PREVIEW_W), PREVIEW_H, PREVIEW_W,
                     PLANES(cam.scaled,WIDTH,VIEW_H), WIDTH, VIEW_H, kFilterBilinear);
}

static void camera_read(void) {
    while (cam.fd >= 0) {
        ssize_t n = read(cam.fd, cam.input+cam.received, PREVIEW_BYTES-cam.received);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) return;
        if (n <= 0) { camera_close(-1); return; }
        cam.received += (size_t)n;
        if (cam.received != PREVIEW_BYTES) continue;
        cam.received = 0;
        if (rotate_frame()) { camera_close(-1); return; }
        if (cam.phase != LIVE) {
            if (!cam.test) {
                int flag = open(CAMERA_FLAG, O_WRONLY|O_CREAT|O_CLOEXEC, 0600);
                if (flag < 0) { camera_close(-1); return; }
                close(flag);
            }
            cam.phase = LIVE;
            camera_state(0);
        }
        cam.last_frame = millis();
        cam.frames++;
        cam.dirty = 1;
        return;
    }
}

static void camera_overlay(struct frame *f) {
    if (cam.phase == LIVE) {
        I420ToARGB(PLANES(cam.scaled,WIDTH,VIEW_H), (uint8_t *)(f->pixels+VIEW_TOP*f->stride),
                   f->stride*4, WIDTH, VIEW_H);
        cam.dirty = 0;
    }
}

// Save a single upright image only on a separate physical shutter press.
// Drop credentials before resolving any path beneath the user's home.
static int write_photo(void) {
    struct passwd *user = getpwnam("phone");
    if (!user || !user->pw_uid || setgroups(0, NULL) || setgid(user->pw_gid) ||
        setuid(user->pw_uid) || chdir("/home/phone")) return 1;
    umask(077);
    if (mkdir("Pictures", 0700) && errno != EEXIST) return 1;
    if (chdir("Pictures")) return 1;
    uint8_t *rgb = malloc(PREVIEW_W*PREVIEW_H*4);
    if (!rgb || I420ToARGB(PLANES(cam.portrait,PREVIEW_H,PREVIEW_W), rgb, PREVIEW_H*4,
            PREVIEW_H, PREVIEW_W)) return 1;
    time_t t = time(NULL);
    char name[72];
    if (!strftime(name, sizeof name, "T3_%Y%m%d_%H%M%S", localtime(&t))) return 1;
    char dest[112];
    snprintf(dest, sizeof dest, "%s_%03u.jpg", name, millis()%1000);
    FILE *file = fopen(dest, "wbx");
    if (!file) return 1;
    struct jpeg_compress_struct c = {0};
    struct jpeg_error_mgr err;
    c.err = jpeg_std_error(&err);
    jpeg_create_compress(&c);
    jpeg_stdio_dest(&c, file);
    c.image_width = PREVIEW_H;
    c.image_height = PREVIEW_W;
    c.input_components = 4;
    c.in_color_space = JCS_EXT_BGRA;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, 93, TRUE);
    jpeg_start_compress(&c, TRUE);
    while (c.next_scanline < c.image_height) {
        JSAMPROW row = rgb + c.next_scanline*PREVIEW_H*4;
        jpeg_write_scanlines(&c, &row, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    return fclose(file) != 0;
}
#undef PLANES

static void camera_shutter(void) {
    if (asleep || cam.phase != LIVE || cam.test || cam.writer > 0 ||
            !cam.shutter_touch || !recently_touched()) return;
    cam.shutter_touch = 0;
    cam.writer = fork();
    if (cam.writer == 0) _exit(write_photo());
    if (cam.writer < 0) camera_state(-1);
}

static void camera_poll(void) {
    int status;
    if (cam.writer > 0 && waitpid(cam.writer, &status, WNOHANG) == cam.writer) {
        cam.writer = 0;
        camera_state(WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 1 : -1);
    }
    if (cam.child > 0 && waitpid(cam.child, &status, WNOHANG) == cam.child) {
        cam.child = cam.closing = 0;
        if (cam.pending >= 0 && !asleep) {
            int id = cam.pending;
            cam.pending = -1;
            camera_launch(id);
        } else if (cam.fd >= 0) camera_close(-1);
    }
    uint32_t now = millis();
    if (cam.child > 0 && cam.closing && now - cam.closing > 1250)
        kill(cam.child, SIGKILL);
    if (cam.fd >= 0 && now - cam.last_frame > (cam.phase == LIVE ? 4000u : 22000u))
        camera_close(-1);
}
