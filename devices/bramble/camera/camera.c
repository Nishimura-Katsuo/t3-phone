// Run only in the isolated camera helper. No Java, framework or network API.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <hardware/camera3.h>
#include <hardware/gralloc1.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/prctl.h>
#include "capture.h"
#include "registry.h"

static int quitting(void) { return stopping; }

int main(int argc, char **argv) {
    if ((argc != 2 && argc != 3) || !geteuid()) return 2;
    // Sensor tuning plugins use paths relative to the root.
    if (chdir("/")) return 2;
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() == 1) return 2;
    const int preview = !strcmp(argv[1], "preview");
    if (preview) {
        if (argc != 3 || strlen(argv[2]) != 1 || !strchr("012", *argv[2])) return 2;
    } else {
        if (argc != 2) return 2;
        if (!strcmp(argv[1], "buffers")) _exit(test_buffers() ? 1 : 0);
        if (strcmp(argv[1], "provider") && strcmp(argv[1], "check-rear")) return 2;
        // Never produce an image stream in either diagnostic mode.
        close(STDOUT_FILENO);
        if (open("/dev/null", O_WRONLY) != STDOUT_FILENO) return 1;
    }
    int id = preview ? argv[2][0] - '0' : !strcmp(argv[1], "provider") ? -1 : 0;
    signal(SIGTERM, stop_stream);
    signal(SIGPIPE, SIG_IGN);
    if (start_registry("/dev/vndbinder") || start_registry("/dev/binder")) return 1;
    if (id >= 0 && start_light_service()) return 1;
    void *lib = dlopen("/opt/t3-phone/camera/libt3pixel.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "HWL: %s\n", dlerror()); return 1; }
    pixel_fn create = dlsym(lib, "pixel_provider");
    if (!create) return 1;
    const struct preview_io io = {make_buffers, pool, wait_fence, deliver, release_buffers, quitting};
    // Vendor globals can have Android process-lifetime worker threads.
    _exit(create(id, preview, &io));
}
