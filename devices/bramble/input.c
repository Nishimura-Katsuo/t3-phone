// Read only the panel and volume keys. Emit a single coordinate per contact.
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(void) {
    struct pollfd fds[2] = {{-1, POLLIN, 0}, {-1, POLLIN, 0}};
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (int i = 0; i < 32; ++i) {
        char name[80] = {0}, path[64];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (!strcmp(name, "fts")) fds[0].fd = fd;
        else if (!strcmp(name, "gpio-keys")) fds[1].fd = fd;
        else { close(fd); continue; }
        printf("%s %s\n", path, name);
    }
    if (fds[0].fd < 0) return 1;
    for (int axis = ABS_MT_POSITION_X; axis <= ABS_MT_POSITION_Y; ++axis) {
        struct input_absinfo abs;
        if (!ioctl(fds[0].fd, EVIOCGABS(axis), &abs))
            printf("axis %d: %d..%d\n", axis, abs.minimum, abs.maximum);
    }
    int x = -1, y = -1, first = 0, slot = 0;
    while (poll(fds, 2, -1) > 0) {
        for (int i = 0; i < 2; ++i) {
            if (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) return 2;
            if (!(fds[i].revents & POLLIN)) continue;
            struct input_event e;
            while (read(fds[i].fd, &e, sizeof e) == sizeof e) {
                if (i == 1 && e.type == EV_KEY && e.value == 1 &&
                    (e.code == KEY_VOLUMEUP || e.code == KEY_VOLUMEDOWN))
                    printf("volume %s\n", e.code == KEY_VOLUMEUP ? "up" : "down");
                if (i != 0) continue;
                if (e.type == EV_ABS) {
                    if (e.code == ABS_MT_SLOT) slot = e.value;
                    if (slot != 0) continue;
                    if (e.code == ABS_MT_TRACKING_ID) first = e.value >= 0;
                    if (e.code == ABS_MT_POSITION_X) x = e.value;
                    if (e.code == ABS_MT_POSITION_Y) y = e.value;
                }
                if (e.type == EV_SYN && e.code == SYN_REPORT && first && x >= 0 && y >= 0) {
                    printf("touch %d %d\n", x, y);
                    FILE *point = fopen("/run/point.tmp", "w");
                    if (point) {
                        fprintf(point, "%d %d\n", x, y);
                        fclose(point);
                        rename("/run/point.tmp", "/run/point");
                    }
                    first = 0;
                }
            }
        }
    }
    return 0;
}
