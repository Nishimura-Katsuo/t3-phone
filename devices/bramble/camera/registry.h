#pragma once
#include <linux/android/binder.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>

// Per-session, private binderfs. The only supported service is the Pixel's
// own rear light sensor. Handle the Android 14 IServiceManager ping, add,
// get and check calls for this one name. Decline other platform services.
static int light_request(const struct binder_transaction_data *req) {
    static const uint16_t key[] = {'r','l','s','s','e','r','v','i','c','e',0};
    if (req->data_size > 1024 || req->data_size < sizeof key) return 0;
    return memmem((const void *)req->data.ptr.buffer, req->data_size, key, sizeof key) != NULL;
}
static void registry(const char *device, int ready, pid_t parent) {
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent) _exit(2);
    int fd = open(device, O_RDWR | O_CLOEXEC);
    int zero = 0;
    if (fd < 0 || mmap(NULL, 128*1024, PROT_READ, MAP_PRIVATE, fd, 0) == MAP_FAILED ||
        ioctl(fd, BINDER_SET_CONTEXT_MGR, &zero) < 0 || write(ready, "1", 1) != 1) {
        perror(device); _exit(1);
    }
    close(ready);
    uint8_t in[1024], out[4096];
    int32_t absent = -ENOSYS;
    uint32_t handle = 0;
    binder_size_t offset = sizeof(int32_t);
    // Android 14 parcels append a 32-bit stability field to the flat object.
    // Preserve the registering process's actual stability level.
    uint8_t service[sizeof(int32_t)+sizeof(struct flat_binder_object)+sizeof(int32_t)] = {0};
    uint32_t command = BC_ENTER_LOOPER;
    memcpy(out, &command, sizeof command);
    size_t used = sizeof command;
    for (;;) {
        struct binder_write_read bwr = {
            .read_size=sizeof in, .read_buffer=(uintptr_t)in,
            .write_size=used, .write_buffer=(uintptr_t)out,
        };
        if (ioctl(fd, BINDER_WRITE_READ, &bwr) < 0) {
            if (errno == EINTR) continue;
            _exit(1);
        }
        if (bwr.write_consumed != used || bwr.read_consumed > sizeof in) _exit(1);
        used = 0;
        for (size_t pos=0; pos+sizeof command<=bwr.read_consumed; ) {
            memcpy(&command, in+pos, sizeof command);
            pos += sizeof command;
            size_t size = _IOC_SIZE(command);
            if (pos+size > bwr.read_consumed) _exit(1);
            if (command == BR_TRANSACTION) {
                struct binder_transaction_data request;
                memcpy(&request, in+pos, sizeof request);
                if (used+sizeof request+32 > sizeof out) _exit(1);
                int light = light_request(&request), added = 0;
                if (light && request.code == 3 && !handle &&
                    request.offsets_size == sizeof(binder_size_t)) {
                    binder_size_t where;
                    memcpy(&where, (void *)request.data.ptr.offsets, sizeof where);
                    struct flat_binder_object object;
                    if (where <= request.data_size && request.data_size-where >= sizeof service-offset) {
                        memcpy(&object, (uint8_t *)request.data.ptr.buffer+where, sizeof object);
                        if (object.hdr.type == BINDER_TYPE_HANDLE && object.handle) {
                            handle = object.handle;
                            memcpy(service+offset, (uint8_t *)request.data.ptr.buffer+where, sizeof service-offset);
                            uint32_t get = BC_ACQUIRE;
                            memcpy(out+used, &get, sizeof get); used += sizeof get;
                            memcpy(out+used, &handle, sizeof handle); used += sizeof handle;
                            added = 1;
                            fprintf(stderr, "Light sensor registered on %s\n", device);
                        }
                    }
                }
                uint32_t op = BC_FREE_BUFFER;
                memcpy(out+used, &op, sizeof op); used += sizeof op;
                memcpy(out+used, &request.data.ptr.buffer, sizeof(binder_uintptr_t));
                used += sizeof(binder_uintptr_t);
                if (!(request.flags & TF_ONE_WAY)) {
                    struct binder_transaction_data response = {0};
                    if (added) {
                        response.data_size = sizeof zero;
                        response.data.ptr.buffer = (uintptr_t)&zero;
                    } else if (light && handle && (request.code == 1 || request.code == 2)) {
                        fprintf(stderr, "Light sensor lookup on %s\n", device);
                        response.data_size = sizeof service;
                        response.data.ptr.buffer = (uintptr_t)service;
                        response.offsets_size = sizeof offset;
                        response.data.ptr.offsets = (uintptr_t)&offset;
                    } else if (request.code != 0x5f504e47) { // PING_TRANSACTION
                        response.flags = TF_STATUS_CODE;
                        response.data_size = sizeof absent;
                        response.data.ptr.buffer = (uintptr_t)&absent;
                    }
                    op = BC_REPLY;
                    memcpy(out+used, &op, sizeof op); used += sizeof op;
                    memcpy(out+used, &response, sizeof response); used += sizeof response;
                }
            }
            pos += size;
        }
    }
}

static int start_registry(const char *path) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) return -1;
    pid_t parent = getpid(), id = fork();
    if (!id) {
        close(fds[0]);
        registry(path, fds[1], parent);
        _exit(1);
    }
    close(fds[1]);
    char ok;
    int result = read(fds[0], &ok, 1) == 1 && ok == '1';
    close(fds[0]);
    return result ? 0 : -1;
}

static int start_light_service(void) {
    pid_t parent = getpid(), id = fork();
    if (!id) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent || dup2(2, 1) < 0) _exit(1);
        execl("/t3/native/linker64", "linker64", "/opt/t3-phone/camera/rlsservice", NULL);
        _exit(1);
    }
    return id < 0 ? -1 : 0;
}
