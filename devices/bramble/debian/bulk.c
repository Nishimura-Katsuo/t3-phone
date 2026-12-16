// Additional USB transport for pinned SSH. Descriptor layout follows the
// Linux FunctionFS v2 ABI. This target is always little-endian ARM64.
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usb/functionfs.h>
#include <pthread.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define PACKED __attribute__((packed))
#define GUID "{7BA28C50-9472-44C5-84E3-48338B292489}"
#define PROPERTY "DeviceInterfaceGUID"
#define LABEL "T3 SSH"
struct speed {
    struct usb_interface_descriptor iface;
    struct usb_endpoint_descriptor_no_audio out, in;
} PACKED;
struct prop {
    struct usb_ext_prop_desc h;
    char name[sizeof PROPERTY];
    uint32_t length;
    char value[sizeof GUID];
} PACKED;
static const struct descriptors {
    struct usb_functionfs_descs_head_v2 h;
    uint32_t fs, hs, os;
    struct speed full, high;
    struct usb_os_desc_header compat;
    struct usb_ext_compat_desc win;
    struct usb_os_desc_header ext;
    struct prop prop;
} PACKED desc = {
    .h = {FUNCTIONFS_DESCRIPTORS_MAGIC_V2, sizeof(struct descriptors),
          FUNCTIONFS_HAS_FS_DESC|FUNCTIONFS_HAS_HS_DESC|FUNCTIONFS_HAS_MS_OS_DESC},
    .fs = 3, .hs = 3, .os = 2,
    .full = {{9, USB_DT_INTERFACE, 0, 0, 2, USB_CLASS_VENDOR_SPEC, 0x54, 1, 1},
             {7, USB_DT_ENDPOINT, 1, USB_ENDPOINT_XFER_BULK, 64, 0},
             {7, USB_DT_ENDPOINT, 0x82, USB_ENDPOINT_XFER_BULK, 64, 0}},
    .high = {{9, USB_DT_INTERFACE, 0, 0, 2, USB_CLASS_VENDOR_SPEC, 0x54, 1, 1},
             {7, USB_DT_ENDPOINT, 1, USB_ENDPOINT_XFER_BULK, 512, 0},
             {7, USB_DT_ENDPOINT, 0x82, USB_ENDPOINT_XFER_BULK, 512, 0}},
    .compat = {.dwLength=sizeof(struct usb_os_desc_header)+sizeof(struct usb_ext_compat_desc),
               .bcdVersion=1, .wIndex=4, .bCount=1},
    .win = {.Reserved1=1, .CompatibleID="WINUSB"},
    .ext = {.dwLength=sizeof(struct usb_os_desc_header)+sizeof(struct prop),
            .bcdVersion=1, .wIndex=5, .wCount=1},
    .prop = {{sizeof(struct prop), 1, sizeof PROPERTY}, PROPERTY, sizeof GUID, GUID},
};
static const struct strings {
    struct usb_functionfs_strings_head h;
    uint16_t lang;
    char label[sizeof LABEL];
} PACKED names = {
    {FUNCTIONFS_STRINGS_MAGIC, sizeof(struct strings), 1, 1}, 0x409, LABEL
};

enum { OPEN = 0xfffe, CLOSED = 0xffff, MAX_DATA = 16380 };
struct packet { uint16_t seq, size; char data[MAX_DATA]; };

static int connect_ssh(void) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) return -1;
    struct sockaddr_in address = {.sin_family=AF_INET, .sin_port=htons(2222),
                                  .sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    struct timeval timeout = {.tv_sec = 3};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    if (!connect(fd, (struct sockaddr *)&address, sizeof address)) return fd;
    close(fd);
    return -1;
}

// A transaction must end in a short packet or fill the 16 KiB buffer.
static void *forward(void *arg) {
    (void)arg;
    int out = open("ep1", O_RDONLY|O_CLOEXEC);
    int in = open("ep2", O_WRONLY|O_CLOEXEC);
    if (out < 0 || in < 0) { perror("bulk endpoints"); _exit(2); }
    int fd = -1;
    for (;;) {
        struct packet req, res;
        ssize_t n = read(out, &req, sizeof req);
        if (n < 4) {
            if (fd >= 0) close(fd);
            fd = -1;
            usleep(100000);
            continue;
        }
        res.seq = req.seq;
        res.size = 0;
        if (req.size == OPEN) {
            if (fd >= 0) close(fd);
            fd = connect_ssh();
            res.size = fd < 0 ? CLOSED : OPEN;
        } else if (fd >= 0) {
            if (req.size > n - 4 || (req.size && send(fd, req.data, req.size, MSG_NOSIGNAL) != req.size)) {
                close(fd);
                fd = -1;
            } else {
                int got = recv(fd, res.data, sizeof res.data, MSG_DONTWAIT);
                if (!got || (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    close(fd);
                    fd = -1;
                } else if (got > 0) res.size = got;
            }
        }
        if (fd < 0) res.size = CLOSED;
        size_t count = 4 + (res.size <= MAX_DATA ? res.size : 0);
        if (count % 64 == 0 && count < sizeof res) ((char *)&res)[count++] = 0;
        if (write(in, &res, count) != (ssize_t)count && fd >= 0) {
            close(fd);
            fd = -1;
        }
    }
    return NULL;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    if (chdir("/run/ffs")) return 1;
    int ep = open("ep0", O_RDWR|O_CLOEXEC);
    if (ep < 0 || write(ep, &desc, sizeof desc) != sizeof desc ||
        write(ep, &names, sizeof names) != sizeof names) {
        perror("USB descriptors");
        return 1;
    }
    pthread_t tid;
    if (pthread_create(&tid, NULL, forward, NULL)) return 2;
    struct usb_functionfs_event event;
    while (read(ep, &event, sizeof event) == sizeof event) {
        if (event.type == FUNCTIONFS_SETUP) {
            // Stall unsolicited class and vendor requests.
            ssize_t rc = event.u.setup.bRequestType & USB_DIR_IN
                ? read(ep, NULL, 0) : write(ep, NULL, 0);
            if (rc < 0 && errno != EL2HLT) perror("USB setup");
        }
    }
    return 1;
}
