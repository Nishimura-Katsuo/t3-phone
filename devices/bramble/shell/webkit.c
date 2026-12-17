// Separate processes for the local shell and T3. KMS, sysfs and evdev stay in seat.c.
#define _GNU_SOURCE
#include "wire.h"
#include <libyuv/scale_argb.h>
static int app_scale = 2;
#include <wpe/wpe.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <lz4.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <unistd.h>
#include <wayland-server.h>
#include <wpe/webkit.h>
#include <wpe/fdo.h>
#include <wpe/unstable/fdo-shm.h>

#define APP_URL "http://127.0.0.1:3773/"
static int app;
static const uint8_t *gpu_pixels;
static int gpu_fd = -1;

#ifndef DIRECTORY
#define DIRECTORY "/srv/t3-shell"
#endif
#define ENTRY "file://" DIRECTORY "/index.html"
enum { CHANNEL = 3, PIXELS = 4 };
static GMainLoop *loop;
static struct wpe_view_backend_exportable_fdo *exporter;
static struct wpe_view_backend *backend;
static WebKitWebView *view;
static uint8_t *pixels;
static struct event state;
static guint refresh;
static unsigned count, scene, discarded;
static int ready, blank, pending;
static struct event frame = {.op=FRAME};
static uint8_t *queued;
// Keep ordinary, non-private WPE pages in renderer memory. The lock screen
// and the two variants of Quick Settings have separate entries. Never cache
// Notes, Camera, or anything outside this fixed set.
enum { LAUNCHER = 2, LAST_SCENE = 6, PRERENDER = 16 };
static struct { char *data; int size; } cache[LAST_SCENE+1];
static int warming, touch_down, cached_pending, queued_cached, have_wallpaper, no_cache;

static void forget_pages(void) {
    for (int i = 1; i <= LAST_SCENE; ++i) g_clear_pointer(&cache[i].data, g_free);
}

static void strip_mark(uint8_t *dst) {
    for (int y=0; y<SCALE; ++y) {
        uint8_t *line = dst+y*WIDTH*4;
        memcpy(line, line+SCALE*4, SCALE*4);
    }
}

static void copy_pixels(uint8_t *dst, const uint8_t *src, int stride, unsigned id) {
    if (stride == WIDTH*4) memcpy(dst, src, FRAME_BYTES);
    else for (int y=0; y<HEIGHT; ++y)
        memcpy(dst+y*WIDTH*4, src+y*stride, WIDTH*4);
    if (id) strip_mark(dst);
}

static void remember(unsigned id, const uint8_t *src, int stride) {
    if (no_cache || !id || id > LAST_SCENE) return;
    // The photo wallpaper exceeds the compressed page budget. Keep one
    // reusable full-resolution Home frame instead of repeatedly trying to
    // compress it. This bounds all six slots together to under 30 MiB.
    if (id == LAUNCHER) {
        if (!cache[id].data) cache[id].data = g_try_malloc(FRAME_BYTES);
        if (cache[id].data) copy_pixels((uint8_t *)cache[id].data, src, stride, id);
        return;
    }
    g_clear_pointer(&cache[id].data, g_free);
    // Keep the cache bounded even if a user replaces the shell's artwork.
    // Fall back to ordinary WebKit paints for an incompressible destination.
    g_autofree uint8_t *upright = NULL;
    if (stride == -WIDTH*4) {
        upright = g_malloc(FRAME_BYTES);
        for (int y=0; y<HEIGHT; ++y) memcpy(upright+y*WIDTH*4, src+y*stride, WIDTH*4);
        src = upright;
    } else if (stride != WIDTH*4) return;
    const int limit = 4*1024*1024;
    char *tmp = g_try_malloc(limit);
    if (!tmp) return;
    int n = LZ4_compress_fast((const char *)src, tmp, FRAME_BYTES, limit, 2);
    if (n > 0) {
        cache[id].data = g_memdup2(tmp, n);
        cache[id].size = n;
    }
    g_free(tmp);
}

static void submit_frame(int cached) {
    frame.d = scene;
    frame.e = discarded;
    frame.f = cached;
    frame.g = have_wallpaper;
    cached_pending = cached;
    discarded = 0;
    pending = transmit(CHANNEL, frame);
    frame = (struct event){.op=FRAME};
    if (!pending) g_main_loop_quit(loop);
}

static void show_cached(unsigned id) {
    if (id > LAST_SCENE || !cache[id].data) return;
    if (pending && !queued) queued = g_malloc(FRAME_BYTES);
    uint8_t *target = pending ? queued : pixels;
    if (id == LAUNCHER) memcpy(target, cache[id].data, FRAME_BYTES);
    else if (LZ4_decompress_safe(cache[id].data, (char *)target, cache[id].size, FRAME_BYTES) != FRAME_BYTES) {
        g_clear_pointer(&cache[id].data, g_free);
        g_clear_pointer(&queued, g_free);
        return;
    }
    strip_mark(target);
    if (pending) queued_cached = 1;
    else submit_frame(1);
}

static void run_js(const char *source) {
    // Only the shell sets ready. The separate app accepts the two fixed
    // cleanup calls even when the shell is switching views.
    if (!app && !ready) return;
    webkit_web_view_evaluate_javascript(view, source, -1, NULL, NULL, NULL, NULL, NULL);
}

static void update(void) {
    if (state.op != STATE) return;
    // Only the offline shell receives these numbers and fixed board labels.
    // The app has no device handler.
    struct statvfs disk;
    struct sysinfo info;
    unsigned long total = 0, avail = 0, ram = 0, uptime = state.time/1000;
    if (!statvfs("/", &disk)) {
        total = (disk.f_blocks * disk.f_frsize) >> 20;
        avail = (disk.f_bavail * disk.f_frsize) >> 20;
    }
    if (!sysinfo(&info)) {
        ram = (info.totalram * info.mem_unit) >> 20;
        uptime = info.uptime;
    }
    char source[512];
    snprintf(source, sizeof source,
        "window.deviceState?.({battery:%d,charging:%d,wifi:%d,server:%d,"
        "light:%d,temperature:%d,torch:%d,timeout:%d,free:%d,current:%d,uptime:%lu,address:%u,"
        "ramTotal:%lu,diskTotal:%lu,diskAvailable:%lu,gpu:%d,powerHoldMs:%d,"
        "model:'Pixel 4a 5G',platform:'Debian 13 · arm64',gpuName:'Adreno 620'})",
        state.a, state.b, state.c, state.d, state.e, state.f, state.g, state.h,
        state.i, state.j, uptime, state.address, ram, total, avail, gpu_pixels != NULL, POWER_HOLD_MS);
    run_js(source);
}

static gboolean reload(gpointer unused) {
    (void)unused;
    refresh = 0;
    webkit_web_view_reload_bypass_cache(view);
    return G_SOURCE_REMOVE;
}

static void changed(GFileMonitor *monitor, GFile *file, GFile *other,
                    GFileMonitorEvent type, void *unused) {
    (void)monitor; (void)other; (void)type; (void)unused;
    char *name = g_file_get_basename(file);
    if (!g_strcmp0(name, "index.html") || g_str_has_suffix(name, ".css") ||
        g_str_has_suffix(name, ".js") || g_str_has_suffix(name, ".svg")) {
        if (refresh) g_source_remove(refresh);
        refresh = g_timeout_add(250, reload, NULL);
    }
    g_free(name);
}

#include "mic-web.h"

static gboolean receive(gint fd, GIOCondition reason, gpointer unused) {
    (void)unused;
    struct event e;
    if (reason & (G_IO_ERR|G_IO_HUP) || recv(fd, &e, sizeof e, 0) != sizeof e) {
        g_main_loop_quit(loop);
        return G_SOURCE_REMOVE;
    }
    switch (e.op) {
    case APP_MIC:
        if (app) {
            last_app_touch = 0;
            webkit_web_view_set_microphone_capture_state(view, WEBKIT_MEDIA_CAPTURE_STATE_NONE);
            run_js("window.pixelStopMic?.()");
        } else run_js(e.a ? "document.body.classList.add('recording')" :
                             "document.body.classList.remove('recording')");
        break;
    case APP_KEY:
        if (!app) {
            run_js(e.a ? "window.t3Keyboard?.(true)" : "window.t3Keyboard?.(false)");
        } else if (e.a >= 0 && e.a < 128) {
            if (!e.a) {
                run_js("window.pixelHideKeyboard?.()");
                wpe_view_backend_dispatch_set_size(backend, WIDTH/SCALE, APP_HEIGHT);
                break;
            }
            uint32_t code = e.a == 8 ? WPE_KEY_BackSpace : (e.a == 13 || e.a == 10) ? WPE_KEY_Return :
                e.a == 28 ? WPE_KEY_Left : e.a == 29 ? WPE_KEY_Right :
                e.a == 9 ? WPE_KEY_Tab : e.a == 27 ? WPE_KEY_Escape : (uint32_t)e.a;
            struct wpe_input_keyboard_event key = {e.time, code, 0, true, e.a == 10 ? wpe_input_keyboard_modifier_shift : 0};
            wpe_view_backend_dispatch_keyboard_event(backend, &key);
            key.pressed = false;
            wpe_view_backend_dispatch_keyboard_event(backend, &key);
        }
        break;
    case POWER_OFF:
        if (!app) run_js(e.a ? "window.powerResult?.(true)" : "window.powerResult?.(false)");
        break;
    case STATE:
        state = e;
        update();
        break;
    case LENS: {
        char source[224];
        snprintf(source, sizeof source,
            "window.cameraState?.({available:%d,phase:%d,lens:%d,saved:%d,test:%d,width:%d,height:%d})",
            e.a, e.b, e.c, e.d, e.e, e.f, e.g);
        run_js(source);
        break;
    }
    case DOWN: case MOVE: case UP: {
        if (app && e.op == UP) last_app_touch = g_get_monotonic_time();
        touch_down = e.op != UP;
        if (warming && e.op == DOWN) {
            warming = 0;
            run_js("endWarmup()");
        }
        enum wpe_input_touch_event_type type = e.op == DOWN ? wpe_input_touch_event_type_down :
            e.op == MOVE ? wpe_input_touch_event_type_motion : wpe_input_touch_event_type_up;
        // libwpe expects panel pixels and applies the device scale itself.
        struct wpe_input_touch_event_raw point = {type, e.time, 0, e.a * (app ? app_scale : SCALE), e.b * (app ? app_scale : SCALE)};
        struct wpe_input_touch_event touch = {&point, 1, type, 0, e.time, 0};
        wpe_view_backend_dispatch_touch_event(backend, &touch);
        break;
    }
    case PRESENTED:
        if (pending) {
            pending = 0;
            if (!cached_pending) wpe_view_backend_exportable_fdo_dispatch_frame_complete(exporter);
            if (queued) {
                memcpy(pixels, queued, FRAME_BYTES);
                g_clear_pointer(&queued, g_free);
                submit_frame(queued_cached);
            }
        }
        break;
    case BLANK:
        blank = 1;
        touch_down = warming = 0;
        scene = 1;
        frame = (struct event){.op=FRAME};
        g_clear_pointer(&queued, g_free);
        run_js("window.phoneAction?.('lock')");
        wpe_view_backend_remove_activity_state(backend, wpe_view_activity_state_visible);
        break;
    case WAKE:
        blank = 0;
        wpe_view_backend_add_activity_state(backend, wpe_view_activity_state_visible);
        run_js("window.phoneAction?.('wake')");
        break;
    case HOME: run_js("window.phoneAction?.('home')"); break;
    case RELOAD: webkit_web_view_reload_bypass_cache(view); break;
    default: break;
    }
    return G_SOURCE_CONTINUE;
}

static void paint(void *unused, struct wpe_fdo_shm_exported_buffer *buffer) {
    (void)unused;
    struct wl_shm_buffer *shm = wpe_fdo_shm_exported_buffer_get_shm_buffer(buffer);
    int width = wl_shm_buffer_get_width(shm), height = wl_shm_buffer_get_height(shm);
    int stride = wl_shm_buffer_get_stride(shm);
    uint32_t format = wl_shm_buffer_get_format(shm);
    int scale = app ? app_scale : SCALE;
    if (width != WIDTH/SCALE*scale || stride < width*4 ||
        (app ? (height != APP_HEIGHT*scale && height != (APP_HEIGHT-KEY_HEIGHT)*scale) : height != HEIGHT) ||
        (format != WL_SHM_FORMAT_ARGB8888 && format != WL_SHM_FORMAT_XRGB8888)) {
        fprintf(stderr, "Unexpected WPE buffer %dx%d, format=%u\n", width, height, format);
        g_main_loop_quit(loop);
        return;
    }
    // The unused tail of the mapping holds the completed slot plus one.
    unsigned ready = gpu_pixels ? __atomic_load_n((const uint32_t *)(gpu_pixels + SHARED_BYTES - 4), __ATOMIC_ACQUIRE) : 0;
    if (gpu_pixels && (!ready || ready > 2)) {
        fprintf(stderr, "GPU bridge failed to deliver a frame\n");
        g_main_loop_quit(loop);
        return;
    }
    wl_shm_buffer_begin_access(shm);
    const uint8_t *src = wl_shm_buffer_get_data(shm);
    if (gpu_pixels && !app) {
        stride = -width*4;
        src = gpu_pixels - (height-1)*stride;
    }
    if (app) {
        if (!pending) {
            static unsigned slot;
            frame.b = ready ? ready - 1 : slot;
            slot ^= 1;
            // GPU readback goes directly into the inactive shared page.
            // A negative orientation flag tells the seat to reverse the rows.
            frame.a = height/app_scale;
            if (gpu_pixels) frame.c = 1;
            else ARGBScale(src, stride, width, height, pixels+frame.b*FRAME_BYTES,
                           WIDTH*4, WIDTH, frame.a*SCALE, kFilterBilinear);
            submit_frame(0);
        }
        wl_shm_buffer_end_access(shm);
        wpe_view_backend_exportable_fdo_dispatch_release_shm_exported_buffer(exporter, buffer);
        return;
    }
    // SHM is BGRA. The shell stamps a single logical pixel outside the
    // rounded panel at top left. Never use a late paint as a new page.
    unsigned id = src[2] == 19 && src[1] == 227 ? src[0] : 0;
    if ((id > PRERENDER && id <= PRERENDER+LAST_SCENE) || id == PRERENDER+10) {
        unsigned target = id-PRERENDER;
        if (target == 10) {
            copy_pixels(pixels+FRAME_BYTES, src, stride, id);
            have_wallpaper = 1;
        } else remember(target, src, stride);
        wl_shm_buffer_end_access(shm);
        wpe_view_backend_exportable_fdo_dispatch_release_shm_exported_buffer(exporter, buffer);
        wpe_view_backend_exportable_fdo_dispatch_frame_complete(exporter);
        if (warming && !blank) {
            char js[48];
            snprintf(js, sizeof js, "window.warmNext?.(%u)", target);
            run_js(js);
        }
        return;
    }
    if ((scene && id && scene != id) || blank) {
        discarded++;
        wl_shm_buffer_end_access(shm);
        wpe_view_backend_exportable_fdo_dispatch_release_shm_exported_buffer(exporter, buffer);
        wpe_view_backend_exportable_fdo_dispatch_frame_complete(exporter);
        return;
    }
    if (!scene) scene = id;
    if (pending && !queued) queued = g_malloc(FRAME_BYTES);
    uint8_t *target = pending ? queued : pixels;
    copy_pixels(target, src, stride, id);
    if (pending) queued_cached = 0;
    else submit_frame(0);
    // Use the already upright copy. A running clock updates frequently and
    // must always open with a fresh reading, never a cached lap or timer.
    if (!touch_down) remember(id, target, WIDTH*4);
    wl_shm_buffer_end_access(shm);
    wpe_view_backend_exportable_fdo_dispatch_release_shm_exported_buffer(exporter, buffer);
    if (!count++) fprintf(stderr, "WPE output %dx%d, stride %d\n", width, height, stride);
}

static void message(WebKitUserContentManager *manager, JSCValue *value, void *unused) {
    (void)manager; (void)unused;
    if (!ready || !jsc_value_is_string(value)) return;
    char *s = jsc_value_to_string(value);
    struct event e = {0};
    int n;
    guint64 target;
    if (!strcmp(s, "lock")) e.op = LOCK;
    else if (!strcmp(s, "poweroff") && scene == POWER_PAGE && !blank) e.op = POWER_OFF;
    else if (!strcmp(s, "wallpaper")) {
        have_wallpaper = 0;
        g_clear_pointer(&cache[1].data, g_free);
        g_clear_pointer(&cache[2].data, g_free);
    }
    else if (!strcmp(s, "warm")) warming = 1;
    else if (!strcmp(s, "invalidate")) forget_pages();
    // IDs 1-11 are already assigned. Let local pages use 12-15 without
    // touching the cache policy or colliding with warm-up frames.
    else if (g_str_has_prefix(s, "scene:") &&
             g_ascii_string_to_unsigned(s+6, 10, 1, PRERENDER-1, &target, NULL)) {
        unsigned id = (unsigned)target;
        warming = 0;
        if (scene != id && queued) {
            if (!queued_cached) wpe_view_backend_exportable_fdo_dispatch_frame_complete(exporter);
            g_clear_pointer(&queued, g_free);
        }
        scene = id;
        if (frame.a && !blank) show_cached(scene);
    }
    else if (g_str_has_prefix(s, "key:") && g_ascii_string_to_unsigned(s+4, 10, 0, 127, &target, NULL)) {
        e.op = APP_KEY; e.a = (int)target;
    }
    else if (!strcmp(s, "reconnect")) e.op = RECONNECT;
    else if (!strcmp(s, "camera:off")) { e.op = CAMERA; e.a = -1; }
    else if (!strcmp(s, "shutter")) e.op = SHUTTER;
    else if (strlen(s) == 8 && !strncmp(s, "camera:", 7) && s[7] >= '0' && s[7] <= '2') {
        e.op = CAMERA; e.a = s[7]-'0';
    }
    else if (!strcmp(s, "torch:1") || !strcmp(s, "torch:0")) {
        e.op = TORCH; e.a = s[6] - '0';
    } else if (sscanf(s, "preview-light:%5d", &n) == 1) {
        e.op = BRIGHTNESS; e.a = n; e.b = 1;
    } else if (sscanf(s, "light:%5d", &n) == 1) {
        e.op = BRIGHTNESS; e.a = n;
    } else if (sscanf(s, "timeout:%4d", &n) == 1) {
        e.op = TIMEOUT; e.a = n;
    } else if (!strcmp(s, "settle:0") || !strcmp(s, "settle:1")) {
        int commit = s[7] == '1';
        if (frame.c) {
            // A fast release can arrive before WebKit's first updated frame.
            if (!commit) frame = (struct event){.op=FRAME};
            else frame.c = 0;
        } else {
            e.op = SETTLE;
            e.a = commit;
        }
    } else if (!strncmp(s, "motion:", 7)) {
        static const char *names[] = {"none", "down", "up", "open", "close", "unlock", "fade"};
        char name[12];
        int origin = 0;
        if (!blank && sscanf(s + 7, "%11[a-z]:%3d:%3d", name, &n, &origin) >= 2)
            for (int k=0; k<TRANSITIONS; ++k)
                if (!strcmp(name, names[k])) frame = (struct event){.op=FRAME, .a=k, .b=n, .c=origin};
    } else if (!strcmp(s, "ready")) {
        fprintf(stderr, "local shell ready\n"); e.op = ACTIVE;
    }
    if (e.op) transmit(CHANNEL, e);
    g_free(s);
}

static gboolean policy(WebKitWebView *web, WebKitPolicyDecision *decision,
                       WebKitPolicyDecisionType type, void *unused) {
    (void)web; (void)unused;
    if (type == WEBKIT_POLICY_DECISION_TYPE_RESPONSE) return FALSE;
    if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
        WebKitNavigationAction *a = webkit_navigation_policy_decision_get_navigation_action(
            WEBKIT_NAVIGATION_POLICY_DECISION(decision));
        const char *uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
        if (app ? (uri && g_str_has_prefix(uri, APP_URL)) : !g_strcmp0(uri, ENTRY)) return FALSE;
    }
    webkit_policy_decision_ignore(decision);
    return TRUE;
}

static void loaded(WebKitWebView *web, WebKitLoadEvent event, void *unused) {
    (void)unused;
    if (event == WEBKIT_LOAD_STARTED) {
        have_wallpaper = 0;
        warming = touch_down = 0;
        forget_pages();
        scene = 0;
        g_clear_pointer(&queued, g_free);
        frame = (struct event){.op=FRAME};
        if (ready) {
            transmit(CHANNEL, (struct event){.op=SETTLE, .a=0});
            transmit(CHANNEL, (struct event){.op=CAMERA, .a=-1});
        }
        ready = 0;
    }
    if (event != WEBKIT_LOAD_FINISHED || g_strcmp0(webkit_web_view_get_uri(web), ENTRY)) return;
    ready = 1;
    update();
    run_js("window.shellReady?.()");
    if (blank) run_js("window.phoneAction?.('lock')");
}

static void terminated(WebKitWebView *web, WebKitWebProcessTerminationReason reason, void *unused) {
    (void)web; (void)unused;
    fprintf(stderr, "renderer stopped (%d)\n", reason);
    g_main_loop_quit(loop);
}

#include "appview.h"

int main(int argc, char **argv) {
    app = argc == 2 && !strcmp(argv[1], "app");
    if (!access("/run/t3-gpu-ready", F_OK) && !access("/dev/kgsl-3d0", R_OK|W_OK)
        && access("/run/t3-gpu-off", F_OK) && !getenv("PIXEL_CPU_ONLY")) {
        gpu_fd = app ? fcntl(PIXELS, F_DUPFD_CLOEXEC, 6) : memfd_create("shell-gpu", MFD_CLOEXEC);
        if (gpu_fd >= 0 && (app || !ftruncate(gpu_fd, SHARED_BYTES))) {
            void *buf = mmap(NULL, SHARED_BYTES, PROT_READ, MAP_SHARED, gpu_fd, 0);
            if (buf != MAP_FAILED) gpu_pixels = buf;
        }
        if (gpu_pixels) {
            if (app) {
                app_scale = SCALE;
                g_setenv("PIXEL_DIRECT", "1", TRUE);
            }
            g_setenv("VK_DRIVER_FILES", "/opt/t3-phone/gpu/turnip.json", TRUE);
            g_setenv("MESA_LOADER_DRIVER_OVERRIDE", "zink", TRUE);
            g_setenv("GALLIUM_DRIVER", "zink", TRUE);
            g_setenv("EGL_PLATFORM", "surfaceless", TRUE);
            char proc[80];
            snprintf(proc, sizeof proc, "/proc/%d/fd/%d", getpid(), gpu_fd);
            g_setenv("PIXEL_GPU_FRAME", proc, TRUE);
            g_setenv("LD_PRELOAD", "/opt/t3-phone/gpu/bridge.so", TRUE);
            g_unsetenv("WEBKIT_DISABLE_COMPOSITING_MODE");
        }
    }
    if (!geteuid() || fcntl(CHANNEL, F_SETFD, FD_CLOEXEC)) return 1;
    if (app && fcntl(5, F_SETFD, FD_CLOEXEC)) return 1;
    no_cache = g_getenv("T3_SHELL_NO_CACHE") != NULL;
    pixels = mmap(NULL, SHARED_BYTES, PROT_READ|PROT_WRITE, MAP_SHARED, PIXELS, 0);
    close(PIXELS);
    if (pixels == MAP_FAILED) return 1;
    fprintf(stderr, "WPE %u.%u.%u under uid %u\n", webkit_get_major_version(),
            webkit_get_minor_version(), webkit_get_micro_version(), geteuid());
    if (!wpe_loader_init("libWPEBackend-fdo-1.0.so.1") || !wpe_fdo_initialize_shm()) return 2;
    loop = g_main_loop_new(NULL, FALSE);
    const struct wpe_view_backend_exportable_fdo_client client = {.export_shm_buffer=paint};
    exporter = wpe_view_backend_exportable_fdo_create(&client, NULL, WIDTH/SCALE, app ? APP_HEIGHT : HEIGHT/SCALE);
    if (!exporter) return 3;
    backend = wpe_view_backend_exportable_fdo_get_view_backend(exporter);
    view = webkit_web_view_new(webkit_web_view_backend_new(backend, NULL, NULL));
    wpe_view_backend_dispatch_set_device_scale_factor(backend, app ? app_scale : SCALE);
    WebKitSettings *settings = webkit_web_view_get_settings(view);
    webkit_settings_set_enable_developer_extras(settings, FALSE);
    webkit_settings_set_enable_write_console_messages_to_stdout(settings, !app);
    WebKitUserContentManager *manager = webkit_web_view_get_user_content_manager(view);
    if (app) {
        webkit_settings_set_enable_media_stream(settings, TRUE);
        g_signal_connect(view, "permission-request", G_CALLBACK(permission), NULL);
        g_signal_connect(view, "notify::microphone-capture-state", G_CALLBACK(capture_state), NULL);
        setup_app(manager);
        g_signal_connect(view, "load-failed", G_CALLBACK(app_failed), NULL);
    }
    else {
        g_signal_connect(manager, "script-message-received::device", G_CALLBACK(message), NULL);
        webkit_user_content_manager_register_script_message_handler(manager, "device", NULL);
    }
    g_signal_connect(view, "decide-policy", G_CALLBACK(policy), NULL);
    if (!app) g_signal_connect(view, "load-changed", G_CALLBACK(loaded), NULL);
    g_signal_connect(view, "web-process-terminated", G_CALLBACK(terminated), NULL);
    wpe_view_backend_add_activity_state(backend, wpe_view_activity_state_visible |
        wpe_view_activity_state_focused | wpe_view_activity_state_in_window);
    if (!app) {
        GFile *folder = g_file_new_for_path(DIRECTORY);
        GFileMonitor *monitor = g_file_monitor_directory(folder, G_FILE_MONITOR_NONE, NULL, NULL);
        if (monitor) g_signal_connect(monitor, "changed", G_CALLBACK(changed), NULL);
    }
    g_unix_fd_add(CHANNEL, G_IO_IN|G_IO_ERR|G_IO_HUP, receive, NULL);
    webkit_web_view_load_uri(view, app ? APP_URL : ENTRY);
    g_main_loop_run(loop);
    return 1;
}
