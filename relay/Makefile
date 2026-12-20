CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -fstack-protector-strong -D_FORTIFY_SOURCE=2
SRC := relay.c ../source/proto.c ../vendor/monocypher/monocypher.c

lanparty-relay: $(SRC) ../include/proto.h
	$(CC) $(CFLAGS) -I../include -I../vendor/monocypher -o $@ $(SRC)

clean:
	rm -f lanparty-relay
.PHONY: clean
