// Adaptor for bramble's one kernel-exported "rmtfs" UIO region. No /dev/mem.
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "rmtfs.h"

struct rmtfs_mem {
    uint64_t addr, size;
    char *ptr;
};

static int read_hex(const char *path, uint64_t *value) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int ok = fscanf(f, "%" SCNx64, value);
    fclose(f);
    return ok == 1;
}

struct rmtfs_mem *rmtfs_mem_open(void) {
    struct rmtfs_mem *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    char name[32] = {0};
    FILE *f = fopen("/sys/class/uio/uio0/name", "r");
    if (f) {
        if (!fgets(name, sizeof name, f)) name[0] = '\0';
        fclose(f);
    }
    if (strcmp(name, "rmtfs\n") ||
        !read_hex("/sys/class/uio/uio0/maps/map0/addr", &m->addr) ||
        !read_hex("/sys/class/uio/uio0/maps/map0/size", &m->size) ||
        m->size != 0x280000 || !m->addr || m->addr > UINT32_MAX) goto fail;
    int fd = open("/dev/uio0", O_RDWR|O_CLOEXEC|O_SYNC);
    if (fd < 0) goto fail;
    m->ptr = mmap(NULL, m->size, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m->ptr != MAP_FAILED) return m;
fail:
    free(m);
    fprintf(stderr, "Cannot map bramble rmtfs UIO\n");
    return NULL;
}

void rmtfs_mem_close(struct rmtfs_mem *m) {
    if (!m) return;
    munmap(m->ptr, m->size);
    free(m);
}

int64_t rmtfs_mem_alloc(struct rmtfs_mem *m, size_t size) {
    return size > m->size ? -EINVAL : (int64_t)m->addr;
}

void rmtfs_mem_free(struct rmtfs_mem *m) {
    (void)m;
}

static char *resolve(struct rmtfs_mem *m, unsigned long addr, ssize_t n) {
    if (n < 0 || (uint64_t)n > m->size || addr < m->addr || addr - m->addr > m->size - n)
        return NULL;
    return m->ptr + (addr - m->addr);
}

ssize_t rmtfs_mem_read(struct rmtfs_mem *m, unsigned long addr, void *buf, ssize_t n) {
    char *p = resolve(m, addr, n);
    if (!p) return -EINVAL;
    memcpy(buf, p, n);
    return n;
}

ssize_t rmtfs_mem_write(struct rmtfs_mem *m, unsigned long addr, const void *buf, ssize_t n) {
    char *p = resolve(m, addr, n);
    if (!p) return -EINVAL;
    memcpy(p, buf, n);
    return n;
}
