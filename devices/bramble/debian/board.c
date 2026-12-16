// Process-local board description for the unmodified vendor programs.
// Only the camera build uses a private Binder namespace.
#include <android/log.h>
#include <stdio.h>
#include <string.h>
#include <sys/system_properties.h>

static const struct { const char *name, *value; } board[] = {
    {"ro.baseband", "msm"},
    {"ro.revision", "MP1.0"},
    {"ro.hardware", "bramble"},
    {"ro.product.device", "bramble"},
    {"ro.product.vendor.device", "bramble"},
    {"ro.boot.hardware.sku", "G025E"},
    {"ro.boot.hardware.platform", "sm7250"},
    {"ro.board.platform", "lito"},
#ifdef T3_CAMERA
    {"ro.hardware.egl", "adreno"},
    {"ro.hardware.gralloc", "lito"},
    {"ro.hardware.camera", "lito"},
    {"ro.boot.bootloader", "b5-0.6-10489838"},
    {"ro.product.board", "bramble"},
    {"ro.soc.model", "SM7250"},
    {"ro.build.version.sdk", "34"},
    {"ro.vendor.build.version.sdk", "34"},
    {"ro.product.model", "Pixel 4a (5G)"},
    {"ro.product.vendor.model", "Pixel 4a (5G)"},
    {"ro.product.first_api_level", "30"},
    {"ro.board.first_api_level", "30"},
    {"ro.product.brand", "google"},
    {"ro.product.manufacturer", "Google"},
    {"persist.camera.googfd.enable", "1"},
    {"persist.camera.google_hwl.enabled", "true"},
    {"persist.camera.google_hwl.name", "libgooglecamerahwl_impl.so"},
#endif
    {"ro.boot.hardware.radio.subtype", "0"},
    {NULL, NULL}
};

// Linux holds /dev/subsys_modem open for the lifetime of the stack. Report
// Android's optional peripheral manager as unavailable instead of waiting
// for a Binder service manager that does not exist on this system.
int pm_client_register(void) {
    return -1;
}

#ifdef T3_CAMERA
// There is no Android power HAL in this namespace. Do not block an open
// request for five seconds waiting for an optional Binder service.
struct AIBinder *AServiceManager_getService(const char *name) {
    (void)name;
    return NULL;
}
#endif

int __system_property_get(const char *name, char *value) {
    for (int i = 0; board[i].name; i++) {
        if (!strcmp(name, board[i].name))
            return (int)strlcpy(value, board[i].value, PROP_VALUE_MAX);
    }
    value[0] = '\0';
    return 0;
}

static void message(const struct __android_log_message *msg) {
#ifdef T3_CAMERA
    // Normal preview diagnostics contain only our own stream counters.
    // Vendor plugins can otherwise log scene metadata on every frame.
    (void)msg;
#else
    if (msg->priority >= ANDROID_LOG_INFO)
        fprintf(stderr, "%s: %s\n", msg->tag ? msg->tag : "vendor", msg->message);
#endif
}

__attribute__((constructor)) static void logs(void) {
    __android_log_set_logger(message);
}
