/* hum28-login - check the password and run the session as that user.
 *
 *     hum28-login prog...
 *
 * 1. Read "user\0password\0" from fd 3 (the login screen wrote it).
 * 2. Ask PAM if the password is right. If not: print "login incorrect",
 *    exit 1.
 * 3. Open a PAM session. This is where elogind registers the login.
 * 4. Start prog as the user, with a clean environment: HOME, USER,
 *    LOGNAME, SHELL, TERM, PATH, the HUM28_* variables and whatever
 *    PAM adds (XDG_RUNTIME_DIR and so on).
 * 5. Wait for prog to end, then close the PAM session. If init stops us
 *    (SIGTERM, SIGHUP), the session is hung up first, so nothing is
 *    left running and the PAM session is always closed.
 */
#define _GNU_SOURCE
#include <grp.h>
#include <pwd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <security/pam_appl.h>

#include "util.h"
#include "conf.h"

#define MAX_ENV 128

extern char **environ;

static char input[512];                 /* user\0password\0 */
static char *user, *password;
static volatile pid_t child;            /* the session, once started */
static sigset_t unblocked;              /* signal mask before the fork */


/* PAM asks questions through this. Every question gets the password. */
static int
answer(int n, const struct pam_message **msg, struct pam_response **resp,
       void *unused)
{
	(void)unused;
	*resp = calloc(n, sizeof **resp);
	if (!*resp)
		return PAM_BUF_ERR;
	for (int i = 0; i < n; i++)
		if (msg[i]->msg_style == PAM_PROMPT_ECHO_OFF ||
		    msg[i]->msg_style == PAM_PROMPT_ECHO_ON)
			(*resp)[i].resp = strdup(password);
	return PAM_SUCCESS;
}

/* SIGTERM or SIGHUP: hang up the session; main() then cleans up. */
static void
stop_session(int sig)
{
	(void)sig;
	if (child > 0)
		kill(child, SIGHUP);
}

/* "key=value" as a new string. */
static char *
pair(const char *key, const char *value)
{
	char *s;

	if (asprintf(&s, "%s=%s", key, value) < 0)
		die(111, "out of memory");
	return s;
}

static void
read_input(void)
{
	ssize_t len = 0, r;

	while (len < (ssize_t)sizeof input - 1) {
		r = read(3, input + len, sizeof input - 1 - len);
		if (r == 0)
			break;
		if (r < 0 && errno == EINTR)
			continue;
		if (r < 0)
			die(111, "read fd 3:");
		len += r;
	}
	close(3);

	user = input;
	if ((ssize_t)strlen(user) + 1 >= len)
		die(100, "expected user\\0password\\0 on fd 3");
	password = user + strlen(user) + 1;
}

/* In the child process: become the user and start prog. */
static void
start_as_user(pam_handle_t *pam, const struct passwd *pw, char *argv[])
{
	char *env[MAX_ENV + 1], **e;
	int n = 0;

	signal(SIGINT, SIG_DFL);
	signal(SIGQUIT, SIG_DFL);
	signal(SIGTSTP, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	sigprocmask(SIG_SETMASK, &unblocked, NULL);

	/* Files PAM modules left open are none of the session's business. */
	for (int fd = 3; fd < 1024; fd++)
		close(fd);

	if (initgroups(pw->pw_name, pw->pw_gid) < 0 ||
	    setgid(pw->pw_gid) < 0 || setuid(pw->pw_uid) < 0)
		die(111, "become %s:", pw->pw_name);
	if (chdir(pw->pw_dir) < 0 && chdir("/") < 0)
		die(111, "chdir:");

	/* getenv() takes the first match, so ours go first, PATH last. */
	env[n++] = pair("HOME", pw->pw_dir);
	env[n++] = pair("USER", pw->pw_name);
	env[n++] = pair("LOGNAME", pw->pw_name);
	env[n++] = pair("SHELL", *pw->pw_shell ? pw->pw_shell : "/bin/sh");
	env[n++] = pair("TERM", getenv("TERM") ? getenv("TERM") : "linux");
	for (e = environ; *e && n < MAX_ENV / 2; e++)
		if (!strncmp(*e, "HUM28_", 6))
			env[n++] = *e;
	for (e = pam_getenvlist(pam); e && *e && n < MAX_ENV - 1; e++)
		env[n++] = *e;
	env[n++] = pair("PATH", default_path);
	env[n] = NULL;

	execve(argv[0], argv, env);
	execvpe(argv[0], argv, env);            /* not a path: look in PATH */
	die(111, "exec %s:", argv[0]);
}

int
main(int argc, char *argv[])
{
	struct pam_conv conv = { answer, NULL };
	const char *service, *tty;
	struct passwd *found, pw;
	pam_handle_t *pam;
	char vt[16] = "0";
	sigset_t stop;
	int err, status;
	pid_t pid;

	prog = "hum28-login";
	if (argc < 2)
		die(100, "usage: hum28-login prog...");
	read_input();
	read_conf();

	if (!(tty = ttyname(0)))
		die(100, "stdin is not a terminal");
	if (!strncmp(tty, "/dev/", 5))
		tty += 5;
	/* tty2 is virtual console 2; ttyS0, pts/1 and the like are not. */
	if (!strncmp(tty, "tty", 3) && tty[3] && !tty[3 + strspn(tty + 3, "0123456789")])
		snprintf(vt, sizeof vt, "%s", tty + 3);

	/* Check the password. */
	service = pam_service;
	if (!*service)
		service = access("/etc/pam.d/hum28", F_OK) == 0 ? "hum28" : "login";
	err = pam_start(service, user, &conv, &pam);
	if (err == PAM_SUCCESS)
		err = pam_set_item(pam, PAM_TTY, tty);
	if (err == PAM_SUCCESS && pam_authenticate(pam, 0) != PAM_SUCCESS)
		err = PAM_AUTH_ERR;     /* same answer for a bad password and
		                           for no such user: no guessing names */
	if (err == PAM_SUCCESS)
		err = pam_acct_mgmt(pam, 0);    /* expired, locked, ... */
	memset(password, 0, strlen(password));
	if (err != PAM_SUCCESS) {
		printf("%s\n", err == PAM_AUTH_ERR ? "login incorrect"
		                                   : pam_strerror(pam, err));
		fflush(stdout);
		pam_end(pam, err);
		sleep(2);               /* time to read it before the screen resets */
		return 1;
	}

	/* PAM modules may call getpwnam() too and overwrite its result:
	 * keep our own copy. */
	if (!(found = getpwnam(user)))
		die(111, "no such user: %s", user);
	pw = *found;
	pw.pw_name = strdup(found->pw_name);
	pw.pw_dir = strdup(found->pw_dir);
	pw.pw_shell = strdup(found->pw_shell);
	if (!pw.pw_name || !pw.pw_dir || !pw.pw_shell)
		die(111, "out of memory");

	/* Open the session. elogind reads these. */
	pam_putenv(pam, "XDG_SESSION_TYPE=tty");
	pam_putenv(pam, "XDG_SESSION_CLASS=user");
	if (strcmp(vt, "0")) {                  /* a real console, not a pty */
		pam_putenv(pam, "XDG_SEAT=seat0");
		pam_putenv(pam, pair("XDG_VTNR", vt));
	}
	err = pam_setcred(pam, PAM_ESTABLISH_CRED);
	if (err == PAM_SUCCESS) {
		err = pam_open_session(pam, 0);
		if (err != PAM_SUCCESS)
			pam_setcred(pam, PAM_DELETE_CRED);
	}
	if (err != PAM_SUCCESS)
		die(111, "pam: %s", pam_strerror(pam, err));

	/* The terminal belongs to the user while logged in, as with login(1). */
	if (fchown(0, pw.pw_uid, -1) < 0 || fchmod(0, 0620) < 0)
		die(111, "chown %s:", tty);

	/* Run the session in a child; we stay to close the PAM session. */
	signal(SIGINT, SIG_IGN);
	signal(SIGQUIT, SIG_IGN);
	signal(SIGTSTP, SIG_IGN);
	signal(SIGTERM, stop_session);
	signal(SIGHUP, stop_session);

	/* Hold SIGTERM and SIGHUP until we know the child's pid. */
	sigemptyset(&stop);
	sigaddset(&stop, SIGTERM);
	sigaddset(&stop, SIGHUP);
	sigprocmask(SIG_BLOCK, &stop, &unblocked);
	pid = fork();
	if (pid < 0) {
		pam_close_session(pam, 0);
		pam_setcred(pam, PAM_DELETE_CRED);
		pam_end(pam, PAM_SUCCESS);
		if (fchown(0, 0, -1) < 0 || fchmod(0, 0600) < 0)
			die(111, "chown %s:", tty);
		die(111, "fork:");
	}
	if (pid == 0)
		start_as_user(pam, &pw, argv + 1);
	child = pid;
	sigprocmask(SIG_SETMASK, &unblocked, NULL);
	while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
		;

	pam_close_session(pam, 0);
	pam_setcred(pam, PAM_DELETE_CRED);
	pam_end(pam, PAM_SUCCESS);
	if (fchown(0, 0, -1) < 0 || fchmod(0, 0600) < 0)
		die(111, "chown %s:", tty);
	return WIFEXITED(status) ? WEXITSTATUS(status) : 111;
}
