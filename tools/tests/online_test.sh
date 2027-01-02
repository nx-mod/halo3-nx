#!/bin/bash
# The online client against a local copy of its server, which has to be downloaded first:
# https://github.com/madebyjordan/halo-3-reloaded (the folder server). Nothing leaves this computer.
# usage: tools/tests/online_test.sh <folder server>
set -eu
server=$(realpath "$1")
here=$(cd "$(dirname "$0")" && pwd)
online=$here/../../halo3/online
work=$(mktemp -d)
pids=()
trap 'kill "${pids[@]}" 2>/dev/null || true; rm -rf "$work"' EXIT

for f in "$online"/reloaded/online/{lan,live}.c "$online/host.c" "$here"/online_{test,name_test}.c; do
  gcc -std=gnu17 -O1 -g -I"$online" -include "$online/prelude.h" -c "$f" -o "$work/$(basename "$f").o"
done
for f in "$online"/{sessions,network,invites}.cpp "$here"/online_{sessions,network}_test.cpp; do
  g++ -std=c++23 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -I"$online" -c "$f" -o "$work/$(basename "$f").o" &
done
wait
client="$work/lan.c.o $work/live.c.o $work/host.c.o $work/invites.cpp.o $work/sessions.cpp.o"
g++ "$work/online_test.c.o" $client -lssl -lcrypto -lpthread -lm -o "$work/online_test"
g++ "$work/online_name_test.c.o" $client -lssl -lcrypto -lpthread -lm -o "$work/online_name_test"
g++ "$work/online_sessions_test.cpp.o" $client -lssl -lcrypto -lpthread -lm -o "$work/online_sessions_test"
g++ "$work"/{online_network_test,network}.cpp.o $client -lssl -lcrypto -lpthread -lm -o "$work/online_network_test"

openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes -days 2 -subj /CN=localhost \
  -addext subjectAltName=DNS:localhost,IP:127.0.0.1 -keyout "$work/key.pem" -out "$work/cert.pem" 2>/dev/null
mkdir "$work/storage"
API_PORT=18443 RELAY_PORT=13175 STORAGE_PORT=18100 DATA_DIR=$work/data STORAGE_DIR=$work/storage PUBLIC_IP=127.0.0.1 \
  TLS_CERT=$work/cert.pem TLS_KEY=$work/key.pem LOG=1 node "$server/server.js" >"$work/server.log" 2>&1 &
pids+=($!)
for _ in $(seq 50); do curl -s -o /dev/null --cacert "$work/cert.pem" https://localhost:18443/ && break; sleep 0.2; done

export HALO3_RELAY_PORT=13175 HALO3_LAN_ADDRESS=${HALO3_LAN_ADDRESS:-127.0.0.1}
run() { timeout 90 "$work/online_test" "$1" https://localhost:18443 "$work/cert.pem" "$work/$1" "$2" "$work/session"; }
run host 13074 & host=$!
pids+=($host)
good=0
net() { timeout 75 "$work/online_network_test" "$1" https://localhost:18443 "$work/cert.pem" "$work/net-$1" "$2" "$work/net"; }
net host 13104 & net_host=$!
pids+=($net_host)
net join 13114 & net_join=$!
pids+=($net_join)
timeout 60 "$work/online_sessions_test" https://localhost:18443 "$work/cert.pem" "$work/alone" 13094 || good=1
run join 13084 || good=1
# A tag that another player has gets a number; each tag has its account, which returns with it.
name() { timeout 30 "$work/online_name_test" https://localhost:18443 "$work/cert.pem" "$work/name-$1" "$2"; }
first=$(name a A12) second=$(name b A12) other=$(name a B34) back=$(name a A12) second_back=$(name b A12)
echo "names: $first | $second | $other | $back | $second_back"
id=${first%% *}
[[ $first == "$id A12" && $second =~ ^[0-9A-F]{16}\ A12\ [0-9]{4}$ && $second != "$id "* ]] || good=1
[[ $other =~ ^[0-9A-F]{16}\ B34$ && $other != "$id "* && $back == "$first" && $second_back == "$second" ]] || good=1
# A server without a certificate, as one on your own network.
API_PORT=18080 RELAY_PORT=13176 STORAGE_PORT=18101 DATA_DIR=$work/data2 STORAGE_DIR=$work/storage PUBLIC_IP=127.0.0.1 \
  node "$server/server.js" >/dev/null 2>&1 &
pids+=($!)
for _ in $(seq 50); do curl -s -o /dev/null http://localhost:18080/ && break; sleep 0.2; done
plain=$(timeout 30 "$work/online_name_test" http://localhost:18080 "$work/cert.pem" "$work/name-plain" C56) || good=1
echo "plain: $plain"
[[ $plain =~ ^[0-9A-F]{16}\ C56$ ]] || good=1
for p in $host $net_host $net_join; do wait $p || good=1; done
[ $good = 0 ] && echo "online test passed" || { echo "online test FAILED"; tail -40 "$work/server.log" | cut -c1-200; }
exit $good
