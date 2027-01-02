/* hum28 - the login screen.
 *
 *     hum28 prog...
 *
 * Three lines in the middle of the screen:
 *
 *        login  upid
 *     password  ****
 *      session  < bspwm >
 *
 * Type the user name and the password. Left and right change the
 * session from any line. Tab, up and down move between lines. Enter
 * goes to the next line, and on the last ones logs in.
 *
 * hum28 checks nothing itself. On login it runs prog with
 * "user\0password\0" on fd 3 (like checkpassword) and the chosen
 * session in HUM28_SESSION, HUM28_TYPE and HUM28_EXEC.
 */
#define _DEFAULT_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "util.h"
#include "conf.h"

#define MAX_SESSIONS 64

/* Last session of each user, inside their home. Written by hum28-session. */
#define LAST_SESSION ".local/state/hum28/last"

struct session {
	char id[64];            /* file name without .desktop */
	char name[64];          /* Name= line, what we show */
	char exec[512];         /* Exec= line, what we run */
	const char *type;       /* "x11", "wayland" or "tty" */
};

static struct session sessions[MAX_SESSIONS];
static int nsessions, current;

enum { LOGIN, PASSWORD, SESSION };
static int field = LOGIN;
static char user[64], pass[256];
static char sessions_for[512] = "?";    /* home the list was loaded for */
static char picked[64];                 /* session chosen with the arrows */

static struct termios saved;
static int message_row, message_col;    /* where hum28-login prints */
static int bad_line;                    /* in hum28.conf, 0 if none */


/* ---- sessions ---------------------------------------------------------- */

/* Copy src into dst of the given size, cutting it if it does not fit,
 * but not in the middle of a UTF-8 character. */
static void
copy(char *dst, size_t size, const char *src)
{
	size_t n = strlen(src);

	if (n > size - 1)
		for (n = size - 1; n && (src[n] & 0xC0) == 0x80; n--)
			;
	snprintf(dst, size, "%.*s", (int)n, src);
}

/* Keep only printable characters, so a session name from a user's own
 * .desktop file cannot send escape sequences to the console. */
static void
printable(char *s)
{
	for (; *s; s++)
		if ((unsigned char)*s < 32 || *s == 127)
			*s = '?';
}

/* Open a file for reading, but only if it is a plain file. Some of the
 * files we read are in the user's home, and we are root: a FIFO there
 * would hang the login screen forever. */
static FILE *
open_file(const char *path)
{
	struct stat st;
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);

	if (fd < 0)
		return NULL;
	if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
		close(fd);
		return NULL;
	}
	return fdopen(fd, "r");
}

/* Add a session, or replace the one with the same id. */
static void
add_session(const char *id, const char *name, const char *exec, const char *type)
{
	int i;

	for (i = 0; i < nsessions; i++)
		if (!strcmp(sessions[i].id, id))
			break;
	if (i == MAX_SESSIONS)
		return;
	if (i == nsessions)
		nsessions++;
	copy(sessions[i].id, sizeof sessions[i].id, id);
	copy(sessions[i].name, sizeof sessions[i].name, name);
	printable(sessions[i].name);
	copy(sessions[i].exec, sizeof sessions[i].exec, exec);
	sessions[i].type = type;
}

/* Read Name= and Exec= from one .desktop file. Hidden ones are skipped. */
static void
read_desktop_file(const char *dir, const char *file, const char *type)
{
	char path[1024], line[600], id[256], name[64] = "", exec[512] = "";
	int lines = 0;
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", dir, file);
	if (!(f = open_file(path)))
		return;
	while (lines++ < 500 && fgets(line, sizeof line, f)) {   /* no endless files */
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "Name=", 5) && !*name)
			copy(name, sizeof name, line + 5);
		if (!strncmp(line, "Exec=", 5) && !*exec)
			copy(exec, sizeof exec, line + 5);
		if (!strcmp(line, "Hidden=true") || !strcmp(line, "NoDisplay=true")) {
			fclose(f);
			return;
		}
	}
	fclose(f);

	copy(id, sizeof id, file);
	*strrchr(id, '.') = 0;                  /* drop ".desktop" */
	if (*exec)
		add_session(id, *name ? name : id, exec, type);
}

/* Read every .desktop file in dir. "~/" means the user's home. */
static void
read_dir(const char *dir, const char *home, const char *type)
{
	char path[512];
	struct dirent *e;
	size_t n;
	DIR *d;

	if (!strncmp(dir, "~/", 2)) {
		if (!*home)
			return;
		snprintf(path, sizeof path, "%s/%s", home, dir + 2);
	} else {
		copy(path, sizeof path, dir);
	}
	if (!(d = opendir(path)))
		return;
	while (nsessions < MAX_SESSIONS - 1 && (e = readdir(d))) {
		n = strlen(e->d_name);
		if (n > 8 && !strcmp(e->d_name + n - 8, ".desktop"))
			read_desktop_file(path, e->d_name, type);
	}
	closedir(d);
}

static int
by_name(const void *a, const void *b)
{
	return strcasecmp(((const struct session *)a)->name,
	                  ((const struct session *)b)->name);
}

/* Home of the typed user, "" if there is no such user. */
static void
typed_home(char *home, size_t size)
{
	struct passwd *pw = *user ? getpwnam(user) : NULL;

	copy(home, size, pw ? pw->pw_dir : "");
}

/* Home of whoever started a session last, "" if nobody did. */
static void
latest_home(char *home, size_t size)
{
	char path[512];
	struct passwd *pw;
	struct stat st;
	time_t newest = 0;

	*home = 0;
	setpwent();
	while ((pw = getpwent())) {
		snprintf(path, sizeof path, "%s/%s", pw->pw_dir, LAST_SESSION);
		if (stat(path, &st) < 0 || !S_ISREG(st.st_mode) || st.st_mtime <= newest)
			continue;
		newest = st.st_mtime;
		copy(home, size, pw->pw_dir);
	}
	endpwent();
}

static void
select_session(const char *id)
{
	int i;

	for (i = 0; i < nsessions; i++)
		if (!strcmp(sessions[i].id, id))
			current = i;
}

/* Load the sessions of the user with this home. Select the one picked
 * by hand, else the user's last one. */
static void
load_sessions(const char *home)
{
	char path[512], last[64] = "";
	FILE *f;
	int i;

	if (!strcmp(sessions_for, home))
		return;
	copy(sessions_for, sizeof sessions_for, home);

	nsessions = current = 0;
	for (i = 0; x11_dirs[i]; i++)
		read_dir(x11_dirs[i], home, "x11");
	for (i = 0; wayland_dirs[i]; i++)
		read_dir(wayland_dirs[i], home, "wayland");
	qsort(sessions, nsessions, sizeof *sessions, by_name);
	if (*shell_session)
		add_session(shell_session, shell_session, "", "tty");

	if (*home) {
		snprintf(path, sizeof path, "%s/%s", home, LAST_SESSION);
		if ((f = open_file(path))) {
			if (fgets(last, sizeof last, f))
				last[strcspn(last, "\n")] = 0;
			fclose(f);
		}
	}
	select_session(last);
	select_session(picked);
}

/* Until the name is a real one, show the sessions of the latest user:
 * most likely the same person is back, and nothing changes on enter. */
static void
update_sessions(void)
{
	char home[512];

	typed_home(home, sizeof home);
	if (!*home)
		latest_home(home, sizeof home);
	load_sessions(home);
}


/* ---- screen ------------------------------------------------------------ */

static void
move_to(int row, int col)
{
	printf("\033[%d;%dH", row, col < 1 ? 1 : col);
}

/* Characters in a UTF-8 string: bytes that are not continuation bytes. */
static size_t
nchars(const char *s)
{
	size_t n = 0;

	for (; *s; s++)
		if ((*s & 0xC0) != 0x80)
			n++;
	return n;
}

static void
draw(void)
{
	struct winsize ws = { 0 };
	int rows, cols, top, left, col;
	size_t i;

	ioctl(1, TIOCGWINSZ, &ws);
	rows = ws.ws_row ? ws.ws_row : 24;
	cols = ws.ws_col ? ws.ws_col : 80;
	top = rows / 2 - 1;
	left = cols / 2 - 14;           /* the block is about 28 wide */

	printf("\033[H\033[2J");
	move_to(top, left);
	printf("   login  %s", user);
	move_to(top + 1, left);
	printf("password  ");
	for (i = 0; i < nchars(pass); i++)
		putchar('*');
	move_to(top + 2, left);
	printf(" session  < %s >", nsessions ? sessions[current].name : "-");

	message_row = top + 4;
	message_col = left + 10;

	if (bad_line) {
		move_to(message_row, message_col);
		printf("%s: bad line %d", CONF_FILE, bad_line);
	} else if (!nsessions) {
		move_to(message_row, message_col);
		printf("no sessions, see %s", CONF_FILE);
	}

	/* Leave the cursor where typing goes. */
	col = left + 10;
	if (field == LOGIN)
		col += strlen(user);
	if (field == PASSWORD)
		col += nchars(pass);
	move_to(top + field, col);
	fflush(stdout);
}

static void
raw_mode(void)
{
	struct termios t = saved;

	t.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
	t.c_iflag &= ~(IXON | ICRNL);
	t.c_cc[VMIN] = 1;
	t.c_cc[VTIME] = 0;
	tcsetattr(0, TCSAFLUSH, &t);
}


/* ---- logging in -------------------------------------------------------- */

static void
log_in(char *argv[])
{
	char home[512];
	int p[2];

	/* Only the user's own sessions here, never the latest user's. */
	typed_home(home, sizeof home);
	load_sessions(home);
	if (!*user || !nsessions) {
		field = LOGIN;
		return;
	}

	/* user\0password\0 on fd 3 */
	if (pipe(p) < 0)
		die(111, "pipe:");
	if (write(p[1], user, strlen(user) + 1) < 0 ||
	    write(p[1], pass, strlen(pass) + 1) < 0)
		die(111, "write:");
	memset(pass, 0, sizeof pass);
	close(p[1]);
	if (p[0] != 3 && (dup2(p[0], 3) < 0 || close(p[0]) < 0))
		die(111, "dup2:");

	setenv("HUM28_SESSION", sessions[current].id, 1);
	setenv("HUM28_TYPE", sessions[current].type, 1);
	setenv("HUM28_EXEC", sessions[current].exec, 1);

	/* Normal terminal again, cursor on the message line. */
	tcsetattr(0, TCSAFLUSH, &saved);
	move_to(message_row, message_col);
	printf("\033[K");
	fflush(stdout);

	execvp(argv[1], argv + 1);
	die(111, "exec %s:", argv[1]);
}


/* ---- keys -------------------------------------------------------------- */

enum { KEY_UP = 1000, KEY_DOWN, KEY_RIGHT, KEY_LEFT, KEY_BACKTAB };

/* Take one key from the bytes of a read(). Arrow keys arrive as escape
 * sequences (ESC [ A or ESC O A); other sequences are dropped. */
static int
next_key(const unsigned char *b, int n, int *i)
{
	int c = b[(*i)++];

	if (c != 27 || *i >= n || (b[*i] != '[' && b[*i] != 'O'))
		return c;
	(*i)++;
	if (*i < n && b[*i] == '[') {           /* console F1..F5: ESC [ [ A */
		*i += 2;
		return 0;
	}
	while (*i < n && (b[*i] == ';' || (b[*i] >= '0' && b[*i] <= '9')))
		(*i)++;
	if (*i >= n)
		return 0;
	switch (b[(*i)++]) {
	case 'A': return KEY_UP;
	case 'B': return KEY_DOWN;
	case 'C': return KEY_RIGHT;
	case 'D': return KEY_LEFT;
	case 'Z': return KEY_BACKTAB;   /* shift-tab */
	}
	return 0;
}

static void
go_to(int f)
{
	if (field == LOGIN && f != LOGIN)
		update_sessions();      /* the user may have changed */
	field = f;
}

static void
handle_key(int key, char *argv[])
{
	char *text = field == LOGIN ? user : field == PASSWORD ? pass : NULL;
	size_t size = field == LOGIN ? sizeof user : sizeof pass;
	size_t len = text ? strlen(text) : 0;

	switch (key) {
	case KEY_UP:
	case KEY_BACKTAB:
		go_to((field + 2) % 3);
		break;
	case KEY_DOWN:
	case '\t':
		go_to((field + 1) % 3);
		break;
	case KEY_RIGHT:
	case KEY_LEFT:
		update_sessions();
		if (nsessions) {
			current = (current + (key == KEY_RIGHT ? 1 : nsessions - 1)) % nsessions;
			copy(picked, sizeof picked, sessions[current].id);
		}
		break;
	case '\r':
	case '\n':
		if (field == LOGIN)
			go_to(PASSWORD);
		else
			log_in(argv);
		break;
	case 127:                       /* backspace */
	case 8:
		if (len) {
			while (len > 1 && (text[len - 1] & 0xC0) == 0x80)
				len--;
			text[len - 1] = 0;
		}
		break;
	case 21:                        /* ctrl-u: clear the line */
		if (text)
			*text = 0;
		break;
	default:
		/* User names are plain ASCII; passwords can be anything. */
		if (field == LOGIN && (key <= ' ' || key >= 127))
			break;
		if (text && key >= 32 && key < 256 && len + 1 < size) {
			text[len] = key;
			text[len + 1] = 0;
		}
	}
}

int
main(int argc, char *argv[])
{
	unsigned char buf[64];
	int n, i;

	prog = "hum28";
	if (argc < 2)
		die(100, "usage: hum28 prog...");
	if (tcgetattr(0, &saved) < 0)
		die(100, "stdin is not a terminal");

	bad_line = read_conf();
	update_sessions();
	raw_mode();
	for (;;) {
		draw();
		n = read(0, buf, sizeof buf);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			tcsetattr(0, TCSAFLUSH, &saved);
			return 0;
		}
		for (i = 0; i < n; )
			handle_key(next_key(buf, n, &i), argv);
	}
}
