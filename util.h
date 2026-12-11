/* util.h - error helpers shared by the hum28 programs.
 *
 * Exit codes:
 *   100  wrong usage
 *   111  system call failed
 *     1  bad password (hum28-login)
 */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *prog;

/* die(code, fmt, ...): print "prog: fatal: message" and exit.
 * A trailing ':' in fmt appends strerror(errno). */
static void
die(int code, const char *fmt, ...)
{
	va_list ap;
	int e = errno;
	size_t n = strlen(fmt);

	fprintf(stderr, "%s: fatal: ", prog);
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	if (n && fmt[n - 1] == ':')
		fprintf(stderr, " %s", strerror(e));
	fputc('\n', stderr);
	exit(code);
}
