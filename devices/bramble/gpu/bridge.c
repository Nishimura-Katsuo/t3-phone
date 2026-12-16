// WebKit's FDO SHM backend uses Mesa's software Wayland loader. Zink
// renders its backbuffer but that loader does not export the pixels.
// Read BGRA before swap, retaining Wayland's frame pacing and releases.
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include "wire.h"

static EGLBoolean present(EGLDisplay display, EGLSurface surface) {
    static unsigned char *dst;
    const char *path = getenv("PIXEL_GPU_FRAME");
    if (!path) return eglSwapBuffers(display, surface);
    GLint view[4];
    glGetIntegerv(GL_VIEWPORT, view);
    int w = view[2], h = view[3];
    if (w < 1 || h < 1 || w > WIDTH || h > HEIGHT) return eglSwapBuffers(display,surface);
    int direct = getenv("PIXEL_DIRECT") != NULL;
    if (direct && h > APP_HEIGHT*SCALE) return eglSwapBuffers(display,surface);
    static unsigned slot;
    if (!dst) {
        int fd = open(path, O_RDWR|O_CLOEXEC);
        if (fd < 0) return eglSwapBuffers(display,surface);
        dst = mmap(NULL, SHARED_BYTES, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (dst == MAP_FAILED) { dst=NULL; return eglSwapBuffers(display,surface); }

        fprintf(stderr, "Pixel compositor: %s\n", glGetString(GL_RENDERER));
    }
    GLint alignment, row, pack, rows, columns;
    glGetIntegerv(GL_PACK_SKIP_ROWS,&rows);
    glGetIntegerv(GL_PACK_SKIP_PIXELS,&columns);
    glPixelStorei(GL_PACK_SKIP_ROWS,0);
    glPixelStorei(GL_PACK_SKIP_PIXELS,0);
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);
    glGetIntegerv(GL_PACK_ALIGNMENT,&alignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH,&row);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
    glPixelStorei(GL_PACK_ALIGNMENT,4);
    glPixelStorei(GL_PACK_ROW_LENGTH,0);
    glReadPixels(0,0,w,h,0x80E1 /* GL_BGRA_EXT */,GL_UNSIGNED_BYTE,dst+slot*FRAME_BYTES);
    __atomic_store_n((uint32_t *)(dst + SHARED_BYTES - 4), slot + 1, __ATOMIC_RELEASE);
    if (direct) slot ^= 1;
    glPixelStorei(GL_PACK_SKIP_ROWS,rows);
    glPixelStorei(GL_PACK_SKIP_PIXELS,columns);
    glPixelStorei(GL_PACK_ROW_LENGTH,row);
    glPixelStorei(GL_PACK_ALIGNMENT,alignment);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,pack);
    return eglSwapBuffers(display,surface);
}
EGLBoolean (*epoxy_eglSwapBuffers)(EGLDisplay,EGLSurface)=present;
