#ifndef BLACKHAND_KMSG_LOG_H
#define BLACKHAND_KMSG_LOG_H

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>

/* Log `<6>prefix: ...` to /dev/kmsg (lazily opened if *kmsg_fd == -2) with
 * fallback to stderr (stripping the 3-byte syslog priority prefix). */
__attribute__((format(printf, 3, 4)))
static inline void kmsg_log(int *kmsg_fd, const char *prefix, const char *fmt, ...)
{
	char buf[320];
	int p = snprintf(buf, sizeof(buf), "<6>%s: ", prefix);
	va_list ap;

	if (p < 0 || p >= (int)sizeof(buf))
		return;
	int n = p;
	va_start(ap, fmt);
	int m = vsnprintf(buf + n, sizeof(buf) - (size_t)n, fmt, ap);
	va_end(ap);
	if (m < 0)
		return;
	n += m;
	if (n >= (int)sizeof(buf))
		n = (int)sizeof(buf) - 1;
	if (*kmsg_fd == -2)
		*kmsg_fd = open("/dev/kmsg", O_WRONLY | O_CLOEXEC);
	if (*kmsg_fd < 0 || write(*kmsg_fd, buf, (size_t)n) < 0)
		(void)!write(STDERR_FILENO, buf + 3, (size_t)(n - 3));
}

#endif
