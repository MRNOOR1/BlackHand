/* Linker wrapper for fsync(2) used by test_fsync to verify directory durability. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int __real_fsync(int fd);

int __wrap_fsync(int fd)
{
    const char *log_path = getenv("BH_FSYNC_LOG");
    if (log_path && *log_path) {
        char proc_path[64], target[1024];
        int saved = errno;
        snprintf(proc_path, sizeof(proc_path), "/proc/self/fd/%d", fd);
        ssize_t n = readlink(proc_path, target, sizeof(target) - 1);
        if (n >= 0) {
            target[n] = '\n';
            int lfd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0600);
            if (lfd >= 0) {
                ssize_t w = write(lfd, target, (size_t)(n + 1));
                (void)w;
                close(lfd);
            }
        }
        errno = saved;
    }
    return __real_fsync(fd);
}
