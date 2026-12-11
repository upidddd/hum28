/* hum28-tty - get a terminal ready for logging in, then run the next
 * program on it.
 *
 *     hum28-tty tty2 prog...
 *
 * What a getty does before login:
 *
 * 1. Become a session leader and take /dev/tty2 as our terminal.
 * 2. Give it back to root, mode 600, and hang up everyone else who still
 *    has it open (vhangup), so a program left behind by the last user
 *    cannot read what the next one types.
 * 3. Put it in a normal mode, on stdin, stdout and stderr, clear it.
 * 4. Run prog.
 */
#define _DEFAULT_SOURCE
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "util.h"

/* Open the terminal and make it our controlling terminal. */
static int
take(const char *path)
{
	int fd = open(path, O_RDWR | O_NOCTTY);

	if (fd < 0)
		die(111, "open %s:", path);
	if (!isatty(fd))
		die(100, "%s is not a terminal", path);
	if (ioctl(fd, TIOCSCTTY, 1) < 0)
		die(111, "take %s:", path);
	return fd;
}

/* Like "stty sane": line editing, echo, ^C and friends, CR to NL. */
static void
sane(int fd)
{
	struct termios t;

	if (tcgetattr(fd, &t) < 0)
		die(111, "tcgetattr:");
	t.c_iflag = BRKINT | ICRNL | IXON | IMAXBEL;
#ifdef IUTF8
	t.c_iflag |= IUTF8;
#endif
	t.c_oflag = OPOST | ONLCR;
	t.c_cflag = (t.c_cflag & ~(CSIZE | PARENB)) | CS8 | CREAD | HUPCL;
	t.c_lflag = ISIG | ICANON | ECHO | ECHOE | ECHOK | ECHOCTL | ECHOKE | IEXTEN;
	t.c_cc[VINTR] = 3;              /* ^C */
	t.c_cc[VQUIT] = 28;             /* ^\ */
	t.c_cc[VERASE] = 127;           /* backspace */
	t.c_cc[VKILL] = 21;             /* ^U */
	t.c_cc[VEOF] = 4;               /* ^D */
	t.c_cc[VSUSP] = 26;             /* ^Z */
	t.c_cc[VMIN] = 1;
	t.c_cc[VTIME] = 0;
	if (tcsetattr(fd, TCSANOW, &t) < 0)
		die(111, "tcsetattr:");
}

int
main(int argc, char *argv[])
{
	char path[64];
	int fd, status;
	pid_t pid;

	prog = "hum28-tty";
	if (argc < 3)
		die(100, "usage: hum28-tty tty prog...");
	if (snprintf(path, sizeof path, "/dev/%s", argv[1]) >= (int)sizeof path)
		die(100, "tty name too long");

	/* A process group leader cannot start a session: fork once. */
	if (setsid() < 0) {
		pid = fork();
		if (pid < 0)
			die(111, "fork:");
		if (pid > 0) {
			while (waitpid(pid, &status, 0) < 0)
				if (errno != EINTR)
					die(111, "wait:");
			return WIFEXITED(status) ? WEXITSTATUS(status) : 111;
		}
		if (setsid() < 0)
			die(111, "setsid:");
	}

	fd = take(path);
	if (fchown(fd, 0, 0) < 0 || fchmod(fd, 0600) < 0)
		die(111, "chown %s:", path);

	/* vhangup() hangs up our own descriptor too: open it again after. */
	signal(SIGHUP, SIG_IGN);
	vhangup();
	close(fd);
	fd = take(path);
	signal(SIGHUP, SIG_DFL);

	sane(fd);
	for (int i = 0; i < 3; i++)
		if (fd != i && dup2(fd, i) < 0)
			die(111, "dup2:");
	if (fd > 2)
		close(fd);

	if (write(1, "\033[H\033[2J", 7) < 0)    /* clear the screen */
		die(111, "write:");
	setenv("TERM", "linux", 0);
	execvp(argv[2], argv + 2);
	die(111, "exec %s:", argv[2]);
}
