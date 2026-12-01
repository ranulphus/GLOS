#!/bin/sh
# DEFRAG's engine on volume images (docs/v1/defrag.md, D1): fatdefrag_test.sh FATDEFRAG_TEST FATCHK_TEST WORKDIR.
# For a FAT12 floppy, a FAT16 and a FAT32 volume made with files in pieces (small files; the rest of the volume
# taken in the FAT alone, fatdamage.py's reserve, so nothing is written for it; every third small file deleted;
# files written into the holes; folders grown late; a system, a hidden, a read-only, an empty and a long-named
# file; the rest given back). The images stay sparse and small in what is written (host-io: a test that writes
# much stalls every container on the PC).
#   - Files only, Full, and Full with /H, each on a copy: fsck.fat finds nothing, every file the same (sha256);
#   - runs cut at writes spread over a whole run (the disk "losing power" there): CHKDSK's checker finds lost
#     clusters at most, every file the same; CHKDSK /F (lost chains freed), then fsck.fat finds nothing; a run
#     again ends, the files the same.
# The names of the files in pieces (fdg_name, D3) are files mtools finds, and after a run every entry is named. D3's
# runs a move at a time: -o (two files in pieces open: left so), -r N (another program's file written after N
# moves: looked at again, the rest done, the new file whole).
# The lines of the whole runs are compared with tests/host/fatdefrag.out.
test_bin=$1 chk_bin=$2 work=$3
here=$(dirname "$0")
export MTOOLS_SKIP_CHECK=1
mkdir -p "$work"
out=$work/fatdefrag.got
: > "$out"
fail=0

# make IMAGE KB FAT SPC SMALL
make_image() {
    img=$1 kb=$2 fat=$3 spc=$4 n=$5
    rm -f "$img"
    mkfs.fat -C -F "$fat" -s "$spc" -i 12345678 -n FRAG "$img" "$kb" >/dev/null
    t=$work/gen
    rm -rf "$t"
    mkdir -p "$t"
    mmd -i "$img" ::/DOCS ::/DOCS/SUB
    csz=$((spc * 512))
    i=0
    while [ $i -lt "$n" ]; do
        i=$((i + 1))
        head -c $(( (i % 5 + 1) * csz - 17 )) /dev/urandom > "$t/f"
        case $((i % 3)) in 0) d=::/ ;; 1) d=::/DOCS/ ;; 2) d=::/DOCS/SUB/ ;; esac
        mcopy -i "$img" "$t/f" "${d}F$i.DAT"
    done
    held=$(python3 "$here/fatdamage.py" "$img" reserve)   # (the rest of the volume taken, in the FAT alone)
    j=3
    while [ $j -le $i ]; do
        case $((j % 3)) in 0) d=::/ ;; 1) d=::/DOCS/ ;; 2) d=::/DOCS/SUB/ ;; esac
        mdel -i "$img" "${d}F$j.DAT"
        j=$((j + 3))
    done
    free=$(python3 "$here/fatdamage.py" "$img" freebytes)
    if [ -z "$free" ] || [ "$free" -le 0 ] || [ "$free" -gt $((kb * 1024)) ]; then
        echo "fatdefrag_test: free space $free? (the image is $kb KB)" >&2   # (never a size head -c can't bound)
        exit 1
    fi
    for b in 1 2 3; do
        head -c $((free / 4)) /dev/urandom > "$t/big"
        mcopy -i "$img" "$t/big" "::/BIG$b.BIN"
    done
    python3 "$here/fatdamage.py" "$img" release "$held"     # (the rest back before the late ones: the holes
    k=0                                                     # are the big files'; a full disk leaves mtools'
    while [ $k -lt 12 ]; do                                 # entries with a size and no clusters)
        k=$((k + 1))
        head -c $((k * 100 + 3)) /dev/urandom > "$t/n"
        mcopy -i "$img" "$t/n" "::/DOCS/LATE$k.TXT"
    done
    head -c $((3 * csz)) /dev/urandom > "$t/s"; mcopy -i "$img" "$t/s" ::/SYSTEM.SYS; mattrib -i "$img" +s ::/SYSTEM.SYS
    head -c $((2 * csz + 5)) /dev/urandom > "$t/h"; mcopy -i "$img" "$t/h" ::/HIDDEN.DAT
    mattrib -i "$img" +h ::/HIDDEN.DAT
    head -c $((csz + 9)) /dev/urandom > "$t/r"; mcopy -i "$img" "$t/r" ::/DOCS/READONLY.TXT
    mattrib -i "$img" +r ::/DOCS/READONLY.TXT
    : > "$t/e"; mcopy -i "$img" "$t/e" ::/EMPTY.TXT
    head -c $((4 * csz + 1)) /dev/urandom > "$t/l"; mcopy -i "$img" "$t/l" "::/DOCS/A long name here.txt"
    mdel -i "$img" ::/BIG2.BIN
    rm -rf "$t"
}

# every file's sha256, by path
sums() {
    d=$work/files
    rm -rf "$d"
    mkdir -p "$d"
    mcopy -s -n -i "$1" "::/*" "$d/" 2>/dev/null
    (cd "$d" && find . -type f | LC_ALL=C sort | xargs -d '\n' sha256sum)
    rm -rf "$d"
}

# fsck.fat finds nothing, or only FAT copies that differ (a write cut between FAT1's and FAT2's: DOS reads FAT1,
# and so does fsck; any DOS's interrupted write leaves the same) and the dirty bit a cut run left (fat.c keeps a
# volume that came dirty so, for ScanDisk, through CHKDSK /F and DEFRAG alike)
clean() {
    fsck.fat -n "$1" > "$work/fsck.out" 2>&1 && return 0
    [ "$(sed -n '2,$p' "$work/fsck.out" | grep -v '^FATs differ but appear to be intact\.$\|^  Using first FAT\.$\|^$\|^Leaving filesystem unchanged\.$\|: [0-9]* files, [0-9]*/[0-9]* clusters$\|^Dirty bit is set\. Fs was not properly unmounted and some data may be corrupt\.$\|^ Automatically removing dirty bit\.$' | grep -c .)" = 0 ]
}

check() {                                       # check WHAT OK
    if [ "$2" != 0 ]; then
        echo "fatdefrag_test: FAIL $1" >&2
        fail=1
    fi
}

for kind in "12 1440 1 150" "16 16384 4 150" "32 34000 1 120"; do
    set -- $kind
    case " ${FDG_ONLY:-12 16 32} " in *" $1 "*) ;; *) continue ;; esac
    img=$work/f$1.img
    make_image "$img" "$2" "$1" "$3" "$4"
    if ! clean "$img" || ! "$chk_bin" "$img" | grep -q 'problems 0$'; then
        echo "fatdefrag_test: the FAT$1 image isn't clean before" >&2
        cat "$work/fsck.out" >&2
        fail=1
        continue
    fi
    sums "$img" > "$work/before"
    echo "FAT$1, ${2} KB, $3 sectors a cluster:" >> "$out"
    "$test_bin" -l -n "$img" > "$work/look.out"
    cat "$work/look.out" >> "$out"
    sed -n 's/^    name: //p' "$work/look.out" | tr '\\' / > "$work/names"
    rc=0                                    # (each name fdg_name gave is a file mtools finds)
    while read -r p; do
        mdir -a -i "$img" "::$p" > /dev/null 2>&1 || { echo "fatdefrag_test: FAT$1: no $p" >&2; rc=1; }
    done < "$work/names"
    [ -s "$work/names" ] || rc=1
    check "FAT$1: the names of the files in pieces" $rc
    for way in "-u" "-f" "-f -h" "-f -k 1" "-f -o" "-u -o" "-f -r 3" "-u -r 2" "-f -R 3" "-u -R 2"; do
        cp --sparse=always "$img" "$work/run.img"
        echo " $way:" >> "$out"
        rc=0
        "$test_bin" $way -n "$work/run.img" > "$work/run.out" || rc=$?
        sed -n '3,$p' "$work/run.out" >> "$out"
        check "FAT$1 $way: exit $rc" $rc
        rc=0; grep -q '^  named \([0-9]*\) of \1 entries$' "$work/run.out" || rc=1
        check "FAT$1 $way: every entry named after" $rc
        case "$way" in *-r*|*-R*) rc=0; grep -q '^  looked again after' "$work/run.out" || rc=1
                             check "FAT$1 $way: looked again after another's write" $rc ;; esac
        case "$way" in *-o*) rc=0; grep -q '^  open files still in pieces: 2 of 2$' "$work/run.out" || rc=1
                             check "FAT$1 $way: the open files left as they were" $rc ;; esac
        rc=0; clean "$work/run.img" || rc=1
        check "FAT$1 $way: fsck.fat after" $rc
        sums "$work/run.img" | grep -v ' \./NEWFILE\.DAT$' > "$work/after"    # (-r's: another program's, checked by the test)
        rc=0; cmp -s "$work/before" "$work/after" || rc=1
        check "FAT$1 $way: the files differ after" $rc
    done
    # cut runs: Full with a cluster a move (the most writes), and Files only
    for way in "-f -k 1" "-u -k 2"; do
        cp --sparse=always "$img" "$work/run.img"
        total=$("$test_bin" $way "$work/run.img" | sed -n 's/.*, \([0-9]*\) writes$/\1/p')
        step=$(( total / ${CUTS:-24} ))
        [ "$1" = 32 ] && step=$(( total / ${CUTS32:-8} ))
        [ "$step" -ge 1 ] || step=1
        n=1 cuts=0 ok=0
        while [ "$n" -le "$total" ]; do
            cp --sparse=always "$img" "$work/cut.img"
            "$test_bin" $way -c "$n" "$work/cut.img" > "$work/cut.out" 2>&1 && true
            "$chk_bin" "$work/cut.img" > "$work/chk.out"
            bad=$(grep -v '^  lost \|^  FAT' "$work/chk.out" | grep -c . || true)
            why=""
            [ "$bad" = 0 ] || why="$why checker"
            sums "$work/cut.img" > "$work/after"
            cmp -s "$work/before" "$work/after" || why="$why files-after-cut"
            "$chk_bin" -f N "$work/cut.img" > /dev/null
            clean "$work/cut.img" || { why="$why fsck-after-mend"; cp "$work/fsck.out" "$work/fsck-mend.out"; }
            "$test_bin" -f "$work/cut.img" > "$work/again.out" || why="$why run-again"
            [ -n "${KEEP:-}" ] && cp --sparse=always "$work/cut.img" "$work/cut-$n.img"
            clean "$work/cut.img" || why="$why fsck-after-again"
            sums "$work/cut.img" > "$work/after"
            cmp -s "$work/before" "$work/after" || why="$why files-after-again"
            if [ -z "$why" ]; then
                ok=$((ok + 1))
            else
                echo "fatdefrag_test: FAIL FAT$1 $way cut at write $n:$why" >&2
                cat "$work/cut.out" "$work/chk.out" "$work/again.out" >&2
                [ -f "$work/fsck-mend.out" ] && sed -n '2,8p' "$work/fsck-mend.out" >&2 && rm -f "$work/fsck-mend.out"
                diff "$work/before" "$work/after" >&2
                fail=1
            fi
            cuts=$((cuts + 1))
            if [ "$n" -lt 8 ]; then n=$((n + 1)); else n=$((n + step)); fi
        done
        echo " $way cut: $ok of $cuts cuts whole (lost clusters at most, files the same, mended, run again)" >> "$out"
        [ "$ok" = "$cuts" ] || fail=1
    done
    [ -n "${KEEP:-}" ] || rm -f "$img" "$work/run.img" "$work/cut.img"
done
if ! diff -u "$here/fatdefrag.out" "$out"; then
    echo "fatdefrag_test: the lines differ from tests/host/fatdefrag.out" >&2
    fail=1
fi
[ $fail = 0 ] && echo "fatdefrag_test: ok"
exit $fail
