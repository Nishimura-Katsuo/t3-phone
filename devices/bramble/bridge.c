// Carry one SSH byte stream over vendor-defined HID. Each host poll returns
// exactly one packet. A fresh OPEN replaces a disconnected client's session.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

enum { OPEN = 0xfe, CLOSED = 0xff, DATA = 62 };
static int connect_ssh(void) {
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) return -1;
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(2222),
                               .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    struct timeval tv = {.tv_sec = 2};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&addr, sizeof addr)) {
        perror("loopback SSH");
        close(fd);
        return -1;
    }
    return fd;
}

static void session(int usb) {
    int fd = -1;
    uint8_t in[64], out[64];
    while (read(usb, in, sizeof in) == sizeof in) {
        memset(out, 0, sizeof out);
        out[0] = in[0];
        int len = in[1];
        if (len == OPEN) {
            if (fd >= 0) close(fd);
            fd = connect_ssh();
            out[1] = fd >= 0 ? OPEN : CLOSED;
        } else {
            if (fd >= 0 && (len > DATA || (len && send(fd, in+2, len, 0) != len))) {
                close(fd);
                fd = -1;
            }
            if (fd >= 0) {
                int n = recv(fd, out+2, DATA, MSG_DONTWAIT);
                if (!n || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
                    close(fd);
                    fd = -1;
                } else if (n > 0) out[1] = n;
            }
            if (fd < 0) out[1] = CLOSED;
        }
        if (write(usb, out, sizeof out) != sizeof out) break;
    }
    if (fd >= 0) close(fd);
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    signal(SIGPIPE, SIG_IGN);
    for (;;) {
        int usb = open(argv[1], O_RDWR | O_CLOEXEC);
        if (usb >= 0) {
            session(usb);
            close(usb);
        }
        sleep(1);
    }
}
