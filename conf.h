/* conf.h - reads hum28.conf. What it does not set stays as below. */
#ifndef CONF_FILE
#define CONF_FILE "/etc/hum28.conf"
#endif

#define MAX_DIRS 16

static const char *x11_dirs[MAX_DIRS + 1] = {
	"/usr/share/xsessions",
	"/usr/local/share/xsessions",
	"~/.local/share/xsessions",
};
static const char *wayland_dirs[MAX_DIRS + 1] = {
	"/usr/share/wayland-sessions",
	"/usr/local/share/wayland-sessions",
	"~/.local/share/wayland-sessions",
};
static const char *shell_session = "shell";
static const char *pam_service = "";
static const char *default_path = "/usr/local/bin:/usr/bin:/bin";

/* The first folder set replaces the defaults, the next ones add up. */
static void
add_dir(const char **dirs, int *n, const char *dir)
{
	if (*n == MAX_DIRS)
		return;
	if (*dir)
		dirs[(*n)++] = dir;
	dirs[*n] = NULL;
}

/* Returns the number of the first line it did not understand, or 0.
 * A typo must not lock anyone out, so the rest is still used. */
static int
read_conf(void)
{
	char line[1024], *key, *value;
	int nx11 = 0, nwayland = 0, lines = 0, bad = 0;
	FILE *f;

	if (!(f = fopen(CONF_FILE, "r")))
		return 0;
	while (fgets(line, sizeof line, f)) {
		lines++;
		key = line + strspn(line, " \t\r\n");
		if (!*key || *key == '#')
			continue;
		for (value = key + strlen(key); strchr(" \t\r\n", value[-1]); )
			*--value = 0;
		value = key + strcspn(key, " \t");
		if (*value)
			*value++ = 0;
		if (!(value = strdup(value + strspn(value, " \t"))))
			die(111, "out of memory");

		if (!strcmp(key, "x11"))
			add_dir(x11_dirs, &nx11, value);
		else if (!strcmp(key, "wayland"))
			add_dir(wayland_dirs, &nwayland, value);
		else if (!strcmp(key, "shell"))
			shell_session = value;
		else if (!strcmp(key, "pam"))
			pam_service = value;
		else if (!strcmp(key, "path"))
			default_path = value;
		else if (!bad)
			bad = lines;
	}
	fclose(f);
	return bad;
}
