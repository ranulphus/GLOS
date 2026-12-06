#!/usr/bin/env bash
# GLOS's SSH layer against OpenSSH's client (milestones-m0-m4.md M3 item 6):
# tests/host/sshd.c on a free port, then ssh with the test client key. With GLOS's client (build/host/sshc_test)
# as the second argument, that too: the key exchange mlkem768x25519-sha256 between GLOS's two sides.
#   tests/host/sshd_test.sh build/host/sshd [build/host/sshc_test]
set -u
sshd=$1
sshc=${2:-}
root=$(cd "$(dirname "$0")/../.." && pwd)
tmp=$(mktemp -d)
trap 'kill $pid 2>/dev/null; rm -rf "$tmp"' EXIT
cp "$root/tests/keys/client" "$tmp/client" && chmod 600 "$tmp/client"
port=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$sshd" "$port" "$root/tests/keys/hostkey" "$root/tests/keys/AUTHKEYS" > "$tmp/ready" 2> "$tmp/log" &
pid=$!
for _ in $(seq 50); do grep -q ready "$tmp/ready" 2>/dev/null && break; sleep 0.1; done

opts=(-p "$port" -i "$tmp/client" -o IdentitiesOnly=yes -o BatchMode=yes -o StrictHostKeyChecking=yes
      -o UserKnownHostsFile="$tmp/known" -o LogLevel=ERROR)
echo "[127.0.0.1]:$port $(cat "$root/tests/keys/hostkey.pub")" > "$tmp/known"
fails=0
check() {                                       # check NAME CONDITION...
    local name=$1; shift
    if "$@"; then echo "  ok   $name"; else echo "  FAIL $name"; fails=$((fails + 1)); fi
}

out=$(ssh "${opts[@]}" glos@127.0.0.1 echo hello from glos)
check "exec echo" [ "$out" = "hello from glos" ]
# (a quick command's exec answered before its channel's close: the answer went after its exit-status, EOF and
# CLOSE, and a slow link let OpenSSH free the channel between them: "channel_by_id: 0: bad id: channel free",
# bench A 2026-12-03. Here the order, as the client's debug2 log says it; ssh's first -o wins)
order=$(ssh -o LogLevel=DEBUG2 "${opts[@]}" glos@127.0.0.1 echo quick 2>&1 >/dev/null \
        | grep -oE 'status_confirm|rcvd close' | tr '\n' ' ')
check "the exec answered before the close ($order)" [ "$order" = "status_confirm rcvd close " ]
ssh "${opts[@]}" glos@127.0.0.1 exit 7; rc=$?
check "exit status 7" [ $rc -eq 7 ]
err=$(ssh "${opts[@]}" glos@127.0.0.1 err oops 2>&1 >/dev/null); rc=$?
check "stderr and status 3" [ "$err" = "oops" -a $rc -eq 3 ]
head -c 300000 /dev/urandom > "$tmp/in"
ssh "${opts[@]}" glos@127.0.0.1 cat < "$tmp/in" > "$tmp/back"
check "stdin echoed (300 KB)" cmp -s "$tmp/in" "$tmp/back"
ssh "${opts[@]}" glos@127.0.0.1 big 3000000 > "$tmp/big"
check "3 MB out, flow control" [ "$(stat -c %s "$tmp/big")" -eq 3000000 ]
ssh "${opts[@]}" -o RekeyLimit=64K glos@127.0.0.1 big 2000000 > "$tmp/rekey"
check "re-keying every 64 KB (2 MB)" [ "$(stat -c %s "$tmp/rekey")" -eq 2000000 ]
grep -q "kex done strict=1" "$tmp/log"
check "strict kex (CVE-2023-48795)" [ $? -eq 0 ]

jobs=()                                         # wait for these, not for the server
for i in 1 2 3 4 5 6; do ssh "${opts[@]}" glos@127.0.0.1 sleep 300 > "$tmp/par$i" & jobs+=($!); done
wait "${jobs[@]}"
check "6 connections at once" [ "$(cat "$tmp"/par* | grep -c slept)" -eq 6 ]
ssh "${opts[@]}" -o ControlMaster=yes -o ControlPath="$tmp/mux" -o ControlPersist=10 -fN glos@127.0.0.1
jobs=()
for i in 1 2 3 4; do ssh "${opts[@]}" -o ControlPath="$tmp/mux" glos@127.0.0.1 sleep 300 > "$tmp/mux$i" & jobs+=($!); done
wait "${jobs[@]}"
check "4 channels on one connection" [ "$(cat "$tmp"/mux? | grep -c slept)" -eq 4 ]
printf 'through\n' | ssh "${opts[@]}" -o ControlPath="$tmp/mux" -W localhost:7 glos@127.0.0.1 > "$tmp/fwd2"
out=$(ssh "${opts[@]}" -o ControlPath="$tmp/mux" glos@127.0.0.1 echo beside a forward)
check "a forward on that connection too" [ "$out" = "beside a forward" -a "$(cat "$tmp/fwd2")" = through ]
ssh "${opts[@]}" -o ControlPath="$tmp/mux" -O exit glos@127.0.0.1 2>/dev/null

ssh "${opts[@]}" -W localhost:7 glos@127.0.0.1 < "$tmp/in" > "$tmp/fwd"
check "direct-tcpip echoed (300 KB, ssh -W)" cmp -s "$tmp/in" "$tmp/fwd"
ssh "${opts[@]}" -W localhost:9 glos@127.0.0.1 < /dev/null > /dev/null 2>&1; rc=$?
check "direct-tcpip elsewhere refused" [ $rc -ne 0 ]

ssh-keygen -q -t ed25519 -N "" -f "$tmp/stranger"
ssh -p "$port" -i "$tmp/stranger" -o IdentitiesOnly=yes -o BatchMode=yes -o StrictHostKeyChecking=yes \
    -o UserKnownHostsFile="$tmp/known" -o LogLevel=ERROR glos@127.0.0.1 echo no 2>/dev/null; rc=$?
check "a stranger's key refused" [ $rc -eq 255 ]
ssh "${opts[@]}" root@127.0.0.1 echo no 2>/dev/null; rc=$?
check "user root refused" [ $rc -eq 255 ]
out=$(ssh "${opts[@]}" glos@127.0.0.1 nosuch 2>&1); rc=$?
check "unknown command: 127" [ $rc -eq 127 -a "$out" = "unknown command" ]
# ---- a host key of GLOS's own making, and password logins (the owner, 2026-12-03)
"$sshd" --make-key "$tmp/made" "glos@hosttest" && chmod 600 "$tmp/made"     # (ssh-keygen refuses a key others may read)
check "made key: ssh-keygen reads it" [ "$(ssh-keygen -y -f "$tmp/made" 2>/dev/null | cut -d' ' -f1,2)" = "$(cut -d' ' -f1,2 "$tmp/made.pub")" ]
pwline() {                                      # pwline PASSWORD ITERATIONS: KEYS\PASSWD's line, by Python's hashlib
    python3 -c 'import hashlib, sys; s = bytes(range(16)); print("glos:pbkdf2-sha256:%s:%s:%s\r" % (sys.argv[2], s.hex(), hashlib.pbkdf2_hmac("sha256", sys.argv[1].encode(), s, int(sys.argv[2])).hex()))' "$1" "$2"
}
pwline secret12 10000 > "$tmp/PASSWD"
pport=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1])')
"$sshd" "$pport" "$tmp/made" "$root/tests/keys/AUTHKEYS" "$tmp/PASSWD" > "$tmp/pready" 2> "$tmp/plog" &
ppid=$!
for _ in $(seq 50); do grep -q ready "$tmp/pready" 2>/dev/null && break; sleep 0.1; done
echo "[127.0.0.1]:$pport $(cut -d' ' -f1,2 "$tmp/made.pub")" > "$tmp/pknown"
printf '#!/bin/sh\necho secret12\n' > "$tmp/askpass-right"
printf '#!/bin/sh\necho secret13\n' > "$tmp/askpass-wrong"
chmod +x "$tmp/askpass-right" "$tmp/askpass-wrong"
popts=(-p "$pport" -o UserKnownHostsFile="$tmp/pknown" -o StrictHostKeyChecking=yes -o LogLevel=ERROR
       -o PubkeyAuthentication=no -o PreferredAuthentications=password -o KbdInteractiveAuthentication=no
       -o NumberOfPasswordPrompts=3 -o BatchMode=no)
out=$(SSH_ASKPASS="$tmp/askpass-right" SSH_ASKPASS_REQUIRE=force ssh "${popts[@]}" glos@127.0.0.1 echo by password < /dev/null)
check "password login, host key made by GLOS" [ "$out" = "by password" ]
t0=$(date +%s%N)
SSH_ASKPASS="$tmp/askpass-wrong" SSH_ASKPASS_REQUIRE=force ssh "${popts[@]}" glos@127.0.0.1 echo no < /dev/null > /dev/null 2>&1; rc=$?
took=$(( ($(date +%s%N) - t0) / 1000000 ))     # (milliseconds; no bc: the dev container hasn't it)
check "wrong password x3 refused, a second each (${took} ms)" [ $rc -eq 255 -a $took -ge 1900 ]
grep -q "too many passwords" "$tmp/plog"
check "three wrong ones end the connection" [ $? -eq 0 ]
out=$(ssh -p "$pport" -i "$tmp/client" -o IdentitiesOnly=yes -o BatchMode=yes -o UserKnownHostsFile="$tmp/pknown" \
      -o StrictHostKeyChecking=yes -o LogLevel=ERROR glos@127.0.0.1 echo by key)
check "keys still taken beside passwords" [ "$out" = "by key" ]
kill $ppid 2>/dev/null
"$sshd" "$pport" "$tmp/made" "$root/tests/keys/AUTHKEYS" "$tmp/PASSWD" off > "$tmp/pready2" 2> "$tmp/plog2" &
ppid=$!
for _ in $(seq 50); do grep -q ready "$tmp/pready2" 2>/dev/null && break; sleep 0.1; done
err=$(SSH_ASKPASS="$tmp/askpass-right" SSH_ASKPASS_REQUIRE=force ssh "${popts[@]}" glos@127.0.0.1 echo no < /dev/null 2>&1); rc=$?
check "passwords off: not offered" [ $rc -eq 255 ] && case "$err" in *"(publickey)"*) true;; *) false;; esac
check "passwords off: the failure lists publickey alone" [ -n "$(echo "$err" | grep -F '(publickey)')" ]
kill $ppid 2>/dev/null

# the key exchange: OpenSSH's (this host's, 9.6: no ML-KEM) curve25519-sha256; GLOS's own client the hybrid
check "OpenSSH's exchange: curve25519-sha256 ($(ssh -V 2>&1 | cut -d, -f1))" grep -q "kex=curve25519-sha256" "$tmp/log"
if [ -n "$sshc" ]; then
    fp=$(ssh-keygen -l -f "$root/tests/keys/hostkey.pub" | awk '{print $2}')
    out=$("$sshc" "$port" glos "$tmp/client" "$fp" "$tmp" glos)
    check "GLOS's client: mlkem768x25519-sha256 ($out)" grep -q "kex=mlkem768x25519-sha256" "$tmp/log"
    check "GLOS's client: its checks" [ "${out#sshc_test: 0 failures}" != "$out" ]
fi

echo "sshd_test: $fails failures"
[ $fails -eq 0 ] || { echo "--- server log"; tail -20 "$tmp/log"; exit 1; }
