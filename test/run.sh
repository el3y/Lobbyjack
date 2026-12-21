#!/bin/sh
set -e
cd "$(dirname "$0")/.."
./page.sh
F="-g -O1 -Wall -Wextra -Wno-format-truncation -fsanitize=address,undefined -Iinclude -Ivendor/monocypher"
gcc $F -pthread -o test/simcon test/simcon.c source/link.c source/web.c source/servers.c source/rooms.c source/psxnet.c source/look.c source/lanlist.c source/online.c source/rpcn.c source/host.c source/hostrelay.c source/router.c source/proto.c vendor/monocypher/monocypher.c
gcc $F -o relay/lanparty-relay relay/relay.c source/proto.c vendor/monocypher/monocypher.c
gcc $F -o test/autoload test/autoload.c source/autoload.c
gcc -g -O1 -Wall -Wextra -Wno-format-truncation -Wno-unused-function -fsanitize=address,undefined -pthread -o test/app app/src/main.c app/src/draw.c app/src/net.c app/src/plat_host.c -lm
gcc $F -pthread -o test/together test/together.c source/online.c source/autoload.c
gcc $F -o test/skip test/skip.c source/skip.c source/allow.c
python3 test/run.py
test/skip
python3 test/autoload.py
python3 test/together.py
python3 test/servers.py
python3 test/friends.py
python3 test/rooms.py
python3 test/app.py
python3 test/stuck.py
python3 test/rpcn.py
python3 test/port.py
