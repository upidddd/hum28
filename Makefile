# hum28 - a small console login
#
#   make                  build
#   make install          install the programs (as root)
#   make uninstall        remove them again (as root)
#   make service          put hum28 on TTY with your init (as root)
#   make unservice        take it off again

PREFIX = /usr/local
BINDIR = $(PREFIX)/bin
TTY    = tty2

CFLAGS = -std=c99 -Os -Wall -Wextra -pedantic
LDPAM  = -lpam

BIN = hum28-tty hum28 hum28-login

all: $(BIN)

hum28-tty: hum28-tty.c util.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ hum28-tty.c $(LDFLAGS)

hum28: hum28.c util.h config.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ hum28.c $(LDFLAGS)

hum28-login: hum28-login.c util.h config.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ hum28-login.c $(LDFLAGS) $(LDPAM)

install: all
	install -d $(DESTDIR)$(BINDIR)
	install -m755 $(BIN) hum28-session $(DESTDIR)$(BINDIR)

uninstall:
	cd $(DESTDIR)$(BINDIR) && rm -f $(BIN) hum28-session

service:
	BINDIR=$(BINDIR) ./service.sh install $(TTY)

unservice:
	BINDIR=$(BINDIR) ./service.sh remove $(TTY)

clean:
	rm -f $(BIN)

.PHONY: all install uninstall service unservice clean
