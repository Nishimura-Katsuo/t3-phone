// Verify WPE rendering and JavaScriptCore together, without a display server.
#include <wpe/webkit.h>
#include <wpe/fdo.h>
#include <wpe/unstable/fdo-shm.h>
#include <wayland-server.h>
#include <stdio.h>

static GMainLoop *loop;
static struct wpe_view_backend_exportable_fdo *exporter;
static int frames, js;

static void paint(void *data, struct wpe_fdo_shm_exported_buffer *buffer) {
    (void)data;
    struct wl_shm_buffer *shm = wpe_fdo_shm_exported_buffer_get_shm_buffer(buffer);
    wl_shm_buffer_begin_access(shm);
    const uint32_t *pixels = wl_shm_buffer_get_data(shm);
    int width = wl_shm_buffer_get_width(shm), height = wl_shm_buffer_get_height(shm);
    uint32_t rgb = pixels[width/2 + (height/2) * wl_shm_buffer_get_stride(shm)/4] & 0xffffff;
    fprintf(stderr, "paint %d %dx%d %06x\n", ++frames, width, height, rgb);
    wl_shm_buffer_end_access(shm);
    wpe_view_backend_exportable_fdo_dispatch_release_shm_exported_buffer(exporter, buffer);
    wpe_view_backend_exportable_fdo_dispatch_frame_complete(exporter);
    if (rgb == 0x2acfa9) { js = 1; g_main_loop_quit(loop); }
}

static void loaded(WebKitWebView *view, WebKitLoadEvent event, void *data) {
    (void)data;
    fprintf(stderr, "load=%d title=%s\n", event, webkit_web_view_get_title(view));
}

static void stopped(WebKitWebView *view, WebKitWebProcessTerminationReason reason, void *data) {
    (void)view; (void)data;
    fprintf(stderr, "renderer terminated (%d)\n", reason);
    g_main_loop_quit(loop);
}

static gboolean stop(gpointer data) {
    (void)data;
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

int main(void) {
    fprintf(stderr, "WPE WebKit %u.%u.%u\n", webkit_get_major_version(),
            webkit_get_minor_version(), webkit_get_micro_version());
    if (!wpe_loader_init("libWPEBackend-fdo-1.0.so.1") || !wpe_fdo_initialize_shm()) return 2;
    loop = g_main_loop_new(NULL, FALSE);
    const struct wpe_view_backend_exportable_fdo_client client = {.export_shm_buffer=paint};
    exporter = wpe_view_backend_exportable_fdo_create(&client, NULL, 360, 780);
    if (!exporter) return 3;
    struct wpe_view_backend *backend = wpe_view_backend_exportable_fdo_get_view_backend(exporter);
    WebKitWebViewBackend *config = webkit_web_view_backend_new(backend, NULL, NULL);
    WebKitWebView *view = webkit_web_view_new(config);
    g_signal_connect(view, "load-changed", G_CALLBACK(loaded), NULL);
    g_signal_connect(view, "web-process-terminated", G_CALLBACK(stopped), NULL);
    wpe_view_backend_add_activity_state(backend, wpe_view_activity_state_visible |
        wpe_view_activity_state_focused | wpe_view_activity_state_in_window);
    webkit_web_view_load_html(view,
        "<!doctype html><html><body style='background:#152638'><script>"
        "setTimeout(()=>{ document.title='JSC '+(6*7);"
        "document.body.style.backgroundColor='rgb(42,207,169)'; },150);"
        "</script></body></html>", "about:blank");
    g_timeout_add_seconds(8, stop, NULL);
    g_main_loop_run(loop);
    if (js) fprintf(stderr, "PASS JavaScriptCore changed rendered pixels\n");
    return js ? 0 : 1;
}
