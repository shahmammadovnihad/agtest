CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra

ag: ag.c
	$(CC) $(CFLAGS) ag.c -o ag -lcurl

clean:
	rm -f ag

.PHONY: clean
