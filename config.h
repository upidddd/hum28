/*
 *           .d#b.    .d#b.
 *   _.d#b,  d######._######b
 * `#######b################,
 *      ]##d################b
 *      ]####################b
 *       `################# `#   ##  ##                  d##b   d##b
 *        `#####""""""#####  `   ##  ##                 '   ## ##  ##
 *         ####[      ####,      ###### ##  ## #######b   d#P   >##<
 *         `#[##      ]#"#[      ##  ## ##  ## ## ## ## d#P    ##  ##
 *          ' ##      #' #'      ##  ## `##### ## ## ## ######  `##'
 *
 * Camel: Twemoji 1f42b (https://github.com/jdecked/twemoji), CC-BY 4.0,
 * redrawn as ASCII art.
 *
 * hum28 config. Change what you like, then: make && make install
 */

/* Where login screen sessions come from. Every *.desktop file in these
 * folders is one session; the file name is its id. Folders that start
 * with "~/" are inside the home of the user being logged in. When two
 * folders have the same file, the later one wins. */
const char *x11_dirs[] = {
	"/usr/share/xsessions",
	"/usr/local/share/xsessions",
	"~/.local/share/xsessions",
	NULL
};
const char *wayland_dirs[] = {
	"/usr/share/wayland-sessions",
	"/usr/local/share/wayland-sessions",
	"~/.local/share/wayland-sessions",
	NULL
};

/* Extra session that just opens the user's login shell. "" to drop it. */
const char *shell_session = "shell";

/* Last session of each user, inside their home. Written by
 * hum28-session, read by the login screen to preselect it. */
#define LAST_SESSION ".local/state/hum28/last"

/* PAM service: /etc/pam.d/hum28 if it exists, else this one. */
#define PAM_FALLBACK "login"

/* PATH for the session, unless PAM (e.g. /etc/environment) sets one. */
#define DEFAULT_PATH "/usr/local/bin:/usr/bin:/bin"
