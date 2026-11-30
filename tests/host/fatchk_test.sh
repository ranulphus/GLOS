#!/bin/sh
# fatchk_test.sh BINARY OUTDIR: CHKDSK's checker (kernel/fs/fatchk.c, CK1) on FAT12, FAT16 and FAT32 images that
# mkfs.fat made and mtools filled: clean, then each with one kind of damage planted (tests/host/fatdamage.py).
# What the checker says is compared with tests/host/fatchk.out; and fsck.fat -n is asked too: a clean image is
# clean to it, a damaged one is not (its exit code), so the checker and dosfstools agree on what is wrong.
# In the dev container (mkfs.fat, fsck.fat, mtools, python3). FATCHK_KEEP=1: the transcript kept as it comes.
bin=$1 dir=$2
rm -rf "$dir" && mkdir -p "$dir"
export MTOOLS_SKIP_CHECK=1
out=$dir/fatchk.out
bad=0
: > "$out"
fill() {    # IMAGE: a few folders and files of a few clusters each
    img=$1
    printf 'hello\n' > "$dir/a.txt"
    head -c 9000 /dev/zero | tr '\0' 'b' > "$dir/b.txt"
    head -c 20000 /dev/zero | tr '\0' 'c' > "$dir/c.txt"
    mmd -i "$img" ::DOCS ::DOCS/SUB
    mcopy -i "$img" "$dir/a.txt" ::A.TXT
    mcopy -i "$img" "$dir/b.txt" ::B.TXT
    mcopy -i "$img" "$dir/c.txt" ::DOCS/C.TXT
    mcopy -i "$img" "$dir/b.txt" ::DOCS/SUB/D.TXT
    mattrib -i "$img" +h ::A.TXT
}
for fat in 12 16 32; do
    case $fat in
    12) size=1440 opts="-F 12" ;;
    16) size=32768 opts="-F 16 -s 4" ;;
    32) size=69632 opts="-F 32 -s 1" ;;
    esac
    for case in clean lost size cross first free loop dotdot; do
        img=$dir/f$fat-$case.img
        rm -f "$img"
        mkfs.fat -C $opts -n CHKTEST -i 1234ABCD "$img" $size > /dev/null
        fill "$img"
        py="python3 -I tests/host/fatdamage.py $img"
        case $case in
        lost) $py lost 3 ;;
        size) $py size B.TXT 40000 ;;
        cross) $py cross DOCS/C.TXT B.TXT ;;
        first) $py first DOCS/SUB/D.TXT 999999 ;;
        free) $py free DOCS/C.TXT ;;
        loop) $py loop B.TXT ;;
        dotdot) $py dotdot DOCS/SUB 7 ;;
        esac
        echo "FAT$fat $case" >> "$out"
        "$bin" "$img" >> "$out" 2>&1
        fsck.fat -n "$img" > "$dir/f$fat-$case.fsck" 2>&1
        rc=$?
        if { [ $case = clean ] && [ $rc != 0 ]; } || { [ $case != clean ] && [ $rc = 0 ]; }; then
            echo "fatchk_test: FAT$fat $case: fsck.fat -n says $rc"
            bad=$((bad + 1))
        fi
    done
done
if [ "${FATCHK_KEEP:-}" = 1 ]; then
    cp "$out" tests/host/fatchk.out
elif ! diff -u tests/host/fatchk.out "$out"; then
    bad=$((bad + 1))
fi
echo "fatchk_test: $bad failures (24 images)"
[ $bad = 0 ]
