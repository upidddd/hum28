<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/hum28-logo-white.svg">
  <img alt="hum28" src="assets/hum28-logo.svg" width="360">
</picture>

```text
hum28 is a console login for Linux.

It asks for a user name, a password and a session in the middle of
the screen, checks them with PAM and starts the session: X11, Wayland
or a plain shell.


how it fits together

    hum28-tty tty2 hum28 hum28-login hum28-session

    hum28-tty       gets the terminal ready
    hum28           the login screen
    hum28-login     checks the password, opens the PAM session
    hum28-session   starts the session as the user

Each program does its part and runs the next one.


install

    Needs a C compiler, make and the PAM headers (libpam0g-dev on Debian
    and Devuan). X11 sessions also need startx (xinit).

    make
    sudo make install
    sudo make service TTY=tty2

Works with runit, OpenRC, sysvinit, dinit and s6. Not with systemd.
More in INSTALL. Settings are in /etc/hum28.conf.


bugs

    https://github.com/upidddd/hum28/issues
```
