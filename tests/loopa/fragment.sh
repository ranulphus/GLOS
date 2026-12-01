#!/bin/sh
# fragment.sh IMAGE WORKDIR [check]: (DEFRAG's Loop A case, docs/v1/defrag.md D2) files in pieces planted on a
# native disk image's C: before it boots. C:\FRAG gets 160 small files (1 to 3 clusters); the rest of the volume is taken
# in the FAT alone (fatdamage.py's reserve: nothing written for it); every other small file is deleted; three files
# are written into the holes, so each is in many pieces; the rest is given back. Each planted file's sha256 goes to
# WORKDIR/frag.sums (FRAG/NAME HASH); "check" compares them after DEFRAG. What is written is under 2 MB (host-io:
# a test that writes much stalls every container on the PC).
img=$1 work=$2
here=$(cd "$(dirname "$0")/../host" && pwd)
export MTOOLS_SKIP_CHECK=1
set -e
mkdir -p "$work"
off=$(python3 -I "$here/fatdamage.py" "$img@part" offset)
csz=$(python3 -I "$here/fatdamage.py" "$img@part" csize)
m="$img@@$off"
if [ "$3" = check ]; then               # (after the run: each planted file's sha256 as planted, the big ones' runs)
    same=0 all=0
    while read -r p h; do
        all=$((all + 1))
        rm -f "$work/x"
        mcopy -n -i "$m" "::/$p" "$work/x" 2>/dev/null || true
        [ -f "$work/x" ] && [ "$(sha256sum < "$work/x" | cut -c1-64)" = "$h" ] && same=$((same + 1))
    done < "$work/frag.sums"
    rm -f "$work/x"
    echo "same $same of $all"
    for b in 1 2 3; do
        echo "BIG$b runs $(python3 -I "$here/fatdamage.py" "$img@part" runs "FRAG/BIG$b.BIN")"
    done
    exit 0
fi
t=$work/frag
rm -rf "$t"
mkdir -p "$t"
: > "$work/frag.sums"
mmd -i "$m" ::/FRAG
i=0
while [ $i -lt 160 ]; do
    i=$((i + 1))
    head -c $(( (i % 3 + 1) * csz - 11 )) /dev/urandom > "$t/f"
    mcopy -i "$m" "$t/f" "::/FRAG/F$i.DAT"
    [ $((i % 2)) -eq 1 ] && echo "FRAG/F$i.DAT $(sha256sum < "$t/f" | cut -c1-64)" >> "$work/frag.sums"
done
held=$(python3 -I "$here/fatdamage.py" "$img@part" reserve)
j=2
while [ $j -le 160 ]; do
    mdel -i "$m" "::/FRAG/F$j.DAT"
    j=$((j + 2))
done
free=$(python3 -I "$here/fatdamage.py" "$img@part" freebytes)
if [ -z "$free" ] || [ "$free" -le 0 ] || [ "$free" -gt 4194304 ]; then
    echo "fragment.sh: free space $free? (the holes should be under 4 MB)" >&2   # (never a size head -c can't bound)
    exit 1
fi
for b in 1 2 3; do
    head -c $((free / 3 - csz)) /dev/urandom > "$t/big"
    mcopy -i "$m" "$t/big" "::/FRAG/BIG$b.BIN"
    echo "FRAG/BIG$b.BIN $(sha256sum < "$t/big" | cut -c1-64)" >> "$work/frag.sums"
done
python3 -I "$here/fatdamage.py" "$img@part" release "$held"
for b in 1 2 3; do
    echo "BIG$b runs $(python3 -I "$here/fatdamage.py" "$img@part" runs "FRAG/BIG$b.BIN")"
done
rm -rf "$t"
