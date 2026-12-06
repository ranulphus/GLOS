#!/usr/bin/env bash
# The post-quantum key exchange (mlkem768x25519-sha256) against OpenSSH 10, Debian trixie's in a container
# (tests/sshd-pq/Dockerfile; this host's own OpenSSH, 9.6, has no ML-KEM): its ssh logs in to GLOS's sshd
# (tests/host/sshd.c) by its default exchange, through re-keys, and by curve25519-sha256 when told to; GLOS's
# client (build/host/sshc_test) runs its whole test against its sshd, by the hybrid.
#   tests/host/sshpq_test.sh build/host/sshd build/host/sshc_test        (make ssh-pq-test)
set -u
sshd=$1 sshc=$2
root=$(cd "$(dirname "$0")/../.." && pwd)
img=glos-sshd:pq
docker image inspect "$img" > /dev/null 2>&1 || docker build -q -t "$img" "$root/tests/sshd-pq" > /dev/null || exit 2
tmp=$(mktemp -d)
pid= cid=
trap '[ -n "$pid" ] && kill $pid 2>/dev/null; [ -n "$cid" ] && docker rm -f "$cid" > /dev/null 2>&1; rm -rf "$tmp"' EXIT
fails=0
check() {                                       # check NAME CONDITION...
    local name=$1; shift
    if "$@"; then echo "  ok   $name"; else echo "  FAIL $name"; fails=$((fails + 1)); fi
}
free_port() { python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])'; }
echo "  ($(docker run --rm --entrypoint ssh "$img" -V 2>&1))"

# OpenSSH 10's ssh -> GLOS's sshd
port=$(free_port)
cp "$root/tests/keys/client" "$tmp/client" && chmod 600 "$tmp/client"
echo "[127.0.0.1]:$port $(cat "$root/tests/keys/hostkey.pub")" > "$tmp/known"
"$sshd" "$port" "$root/tests/keys/hostkey" "$root/tests/keys/AUTHKEYS" > "$tmp/ready" 2> "$tmp/log" &
pid=$!
for _ in $(seq 50); do grep -q ready "$tmp/ready" 2>/dev/null && break; sleep 0.1; done
ossh() {                                        # ossh [ssh options] -- COMMAND
    docker run --rm -i --network host -v "$tmp:/k:ro" --entrypoint ssh "$img" -p "$port" -i /k/client \
        -o IdentitiesOnly=yes -o BatchMode=yes -o UserKnownHostsFile=/k/known -o StrictHostKeyChecking=yes \
        -o LogLevel=ERROR "$@"
}
out=$(ossh glos@127.0.0.1 echo hello from OpenSSH 10)
check "OpenSSH 10 -> GLOS: a command" [ "$out" = "hello from OpenSSH 10" ]
check "... by mlkem768x25519-sha256, strict" grep -q "kex done strict=1 kex=mlkem768x25519-sha256" "$tmp/log"
# (re-keys every 64 KB, 2 MB echoed: the client sends, so each re-key must end before it goes on (with `big` the
# server's 2 MB were all in flight before the first re-key's answer). OpenSSH's debug log names the algorithm at
# each exchange; GLOS's logs only the first.)
head -c 2000000 /dev/urandom > "$tmp/in"
docker run --rm -i --network host -v "$tmp:/k:ro" --entrypoint ssh "$img" -o LogLevel=DEBUG1 -p "$port" \
    -i /k/client -o IdentitiesOnly=yes -o BatchMode=yes -o UserKnownHostsFile=/k/known -o RekeyLimit=64K \
    glos@127.0.0.1 cat < "$tmp/in" 2> "$tmp/rekey.err" > "$tmp/back"
n=$(grep -c "kex: algorithm: mlkem768x25519-sha256" "$tmp/rekey.err")
k=$(grep -c "SSH2_MSG_NEWKEYS sent" "$tmp/rekey.err")
check "... 2 MB echoed, re-keyed every 64 KB ($n exchanges by the hybrid, $k finished)" \
    cmp -s "$tmp/in" "$tmp/back" && [ "$n" -gt 20 -a "$k" -eq "$n" ]
out=$(ossh -o KexAlgorithms=curve25519-sha256 glos@127.0.0.1 echo classic)
check "... curve25519-sha256 when asked for" [ "$out" = classic ] && grep -q "kex=curve25519-sha256" "$tmp/log"
kill $pid 2>/dev/null; pid=

# GLOS's client -> OpenSSH 10's sshd (its sshc_test whole; the work folder at the same path in the container)
port=$(free_port)
ssh-keygen -q -t ed25519 -N '' -f "$tmp/hostkey"
ssh-keygen -q -t ed25519 -N '' -f "$tmp/user" -C client
cp "$tmp/user.pub" "$tmp/authorized_keys"
chmod 755 "$tmp"
cat > "$tmp/sshd_config" <<EOC
Port $port
ListenAddress 127.0.0.1
HostKey $tmp/hostkey
AuthorizedKeysFile $tmp/authorized_keys
PasswordAuthentication no
KbdInteractiveAuthentication no
UsePAM no
StrictModes no
PidFile /run/sshd.pid
Subsystem sftp /usr/lib/openssh/sftp-server
LogLevel VERBOSE
EOC
cid=$(docker run -d --network host -v "$tmp:$tmp" -e TMPDIR="$tmp" "$img" sh -c \
      "usermod -u $(id -u) -p '*' glos >/dev/null 2>&1; /usr/sbin/sshd -D -e -f $tmp/sshd_config")
for _ in $(seq 100); do (exec 3<>/dev/tcp/127.0.0.1/$port) 2>/dev/null && break; sleep 0.1; done
fp=$(ssh-keygen -l -f "$tmp/hostkey.pub" | awk '{print $2}')
out=$("$sshc" "$port" glos "$tmp/user" "$fp" "$tmp")
check "GLOS -> OpenSSH 10: sshc_test whole ($out)" [ "${out#sshc_test: 0 failures}" != "$out" ]
check "... by mlkem768x25519-sha256" [ "${out%kex=mlkem768x25519-sha256)}" != "$out" ]
docker logs "$cid" > "$tmp/sshd.log" 2>&1

echo "sshpq_test: $fails failures"
[ $fails -eq 0 ] || { echo "--- GLOS's sshd log"; tail -5 "$tmp/log"; echo "--- OpenSSH's"; tail -15 "$tmp/sshd.log"; exit 1; }
