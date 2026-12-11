#!/bin/sh
# fdboot-volumes.sh DIR: the volumes for the test of GLOS's FAT boot code (kernel/disk/fdboot.S; the
# floppy suite's fdboot cases), in the dev container (mtools). build/host/fdbootdisk makes a floppy (FAT12)
# and two disks with one partition (FAT16, FAT32), each formatted by GLOS's own code with GLOS's boot code in it; here
# FreeDOS's KERNEL.SYS and its COMMAND.COM (both from FreeDOS's own boot floppy, FREEDOS_FLOPPY_URL's, fetched
# here: GLOS's setup floppy has no DOS at all since hosted mode's end, #67, 2026-12-11; this test is of GLOS's boot
# code for a DOS's disk, DISK's, with the plainest shell there is), a program
# that reports on COM1 and an AUTOEXEC.BAT that runs it are put on them. KERNEL.SYS is written in two
# pieces (a file is made before it and one removed), so the boot code follows a chain that is not in order.
# Out: DIR/floppy.img, DIR/disk.img and DIR/disk32.img.
set -e
dir=$1
export MTOOLS_SKIP_CHECK=1
mkdir -p "$dir"
build/host/fdbootdisk say "$dir/HXSAY.COM"
printf '@ECHO OFF\r\nHXSAY\r\n' > "$dir/AUTOEXEC.BAT"
cache=${MGA_CACHE:-$HOME/.cache/mga-glide}
tools/setup/fetch.sh "$FREEDOS_FLOPPY_URL" "$FREEDOS_FLOPPY_SHA256" "$cache/dl/$(basename "$FREEDOS_FLOPPY_URL")"
unzip -q -o "$cache/dl/$(basename "$FREEDOS_FLOPPY_URL")" 144m/x86BOOT.img -d "$dir/freedos"
mcopy -n -o -i "$dir/freedos/144m/x86BOOT.img" ::KERNEL.SYS "$dir/KERNEL.SYS"
mcopy -n -o -i "$dir/freedos/144m/x86BOOT.img" ::FREEDOS/BIN/COMMAND.COM "$dir/COMMAND.COM"
head -c 3000 /dev/zero > "$dir/A.TMP"
cp "$dir/A.TMP" "$dir/B.TMP"
for kind in floppy disk disk32; do
    build/host/fdbootdisk $kind "$dir/$kind.img"
    image=$dir/$kind.img
    [ $kind = floppy ] || image=$image@@32256
    if [ $kind = disk32 ]; then                 # its root folder over several clusters, not next to each other
        for n in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36; do
            mcopy -i "$image" "$dir/AUTOEXEC.BAT" ::N$n.TMP
        done
    fi
    mcopy -i "$image" "$dir/A.TMP" "$dir/B.TMP" ::
    mdel -i "$image" ::A.TMP
    if [ $kind = disk32 ]; then                 # (FAT32 remembers where it last found room: forget it, so the
        printf '\377\377\377\377' |           #  kernel starts in the room A.TMP left)
            dd of="$dir/$kind.img" bs=1 seek=$((32256 + 512 + 492)) conv=notrunc status=none
    fi
    mcopy -i "$image" "$dir/KERNEL.SYS" "$dir/COMMAND.COM" "$dir/AUTOEXEC.BAT" "$dir/HXSAY.COM" ::
done
