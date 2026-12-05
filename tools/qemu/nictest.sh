#!/bin/bash
# tools/qemu/nictest.sh MODEL PORT [WORKDIR]: GLOS's USB-stick image (make usb-stick FLOPPY_AUTHKEYS=KEY.pub
# USB_HOST=qemu) booted natively in QEMU with network card MODEL (e1000, e1000-82544gc, e1000-82545em, e1000e, igb,
# rtl8139, ...), its SSH forwarded to 127.0.0.1:PORT. Checks: the card's lines, DHCP, glos ver over SSH, SFTP up
# (512 KB of random data) and down (GLOSK.BIN, and the upload again), each compared byte for byte; glos net's
# counters. QEMU stopped after. WORKDIR (default ./build/qemu) holds the image's copy, the logs and the test key
# (qkey, made if missing: give make usb-stick its .pub). 86Box has none of Intel's gigabit cards: QEMU is their
# Loop A (docs/v1/intel-gbe.md).
M=$1; P=$2; W=${3:-build/qemu}
[ -n "$M" ] && [ -n "$P" ] || { echo "usage: $0 MODEL PORT [WORKDIR]"; exit 2; }
ROOT=$(pwd)
mkdir -p "$W" && cd "$W" || exit 1
[ -f qkey ] || ssh-keygen -q -t ed25519 -N "" -C qemu-test -f qkey
rm -f "serial-$M.log"
cp "$ROOT/build/usb/glos-usb.img" "img-$M.img" || exit 1
qemu-system-i386 -accel kvm -cpu pentium3 -m 256 -drive "file=img-$M.img,format=raw,if=ide" \
  -nic "user,model=$M,hostfwd=tcp:127.0.0.1:$P-:22" -serial "file:serial-$M.log" -display none -no-reboot \
  > "qemu-$M.out" 2>&1 &
QP=$!
# (an address, and the host key: a new image has none and makes it at its first start, 2026-12-04's new-hostkey;
# till then SSH refuses, no-hostkey-yet)
for i in $(seq 1 90); do
  grep -q 'GLOS-NET dhcp' "serial-$M.log" 2>/dev/null \
    && { ! grep -q 'GLOS-SSH off reason=no-hostkey' "serial-$M.log" || grep -q 'GLOS-SSH hostkey made' "serial-$M.log"; } \
    && break
  sleep 2
done
O="-i qkey -p $P -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10"
F="-i qkey -P $P -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR"
ver=$(timeout 30 ssh $O glos@127.0.0.1 'glos ver' 2>&1 | head -1)
head -c 524288 /dev/urandom > "up-$M.bin"
t0=$(date +%s.%N)
timeout 120 sftp $F -b - glos@127.0.0.1 >/dev/null 2>&1 <<EOT
put up-$M.bin /C/UP.BIN
get /C/GLOS/GLOSK.BIN down-$M.bin
get /C/UP.BIN upback-$M.bin
EOT
rc=$?
t1=$(date +%s.%N)
up=$(cmp -s "up-$M.bin" "upback-$M.bin" && echo same || echo DIFF)
dn=$(cmp -s "down-$M.bin" "$ROOT/build/kernel/GLOSK.BIN" && echo same || echo DIFF)
net=$(timeout 30 ssh $O glos@127.0.0.1 'glos net' 2>&1 | grep 'rx=' | head -1)
echo "$M: $(grep -a 'GLOS-NET card\|GLOS-NET e1000\|GLOS-NET igb\|link=' "serial-$M.log" | tr '\n' ' ' | cut -c1-240)"
echo "$M: ver=[$ver] sftp rc=$rc secs=$(echo "$t1 - $t0" | bc) up=$up down=$dn $net"
grep -a 'GLOS-PANIC\|GLOS-WARN' "serial-$M.log" | head -3
kill $QP 2>/dev/null
wait $QP 2>/dev/null
[ "$rc" = 0 ] && [ "$up" = same ] && [ "$dn" = same ] && echo "$M: PASS" || { echo "$M: FAIL"; exit 1; }
