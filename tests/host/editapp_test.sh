#!/bin/sh
# editapp_test.sh PROGRAM DIR: each script in tests/editapp run by PROGRAM (tests/host/editapp_test.c) in a new,
# empty folder under DIR, its transcript compared with the one kept beside it (NAME.out). With EDITAPP_KEEP=1 the
# transcripts made are written over the kept ones (after a change that is meant: read the difference).
prog=$1 dir=$2 bad=0 n=0
for script in tests/editapp/*.txt; do
    name=$(basename "$script" .txt)
    rm -rf "$dir/$name"
    mkdir -p "$dir/$name"
    "$prog" "$dir/$name" "$script" > "$dir/$name.out" 2>&1 || { echo "editapp_test: $name: the program failed"; bad=$((bad + 1)); }
    if [ "${EDITAPP_KEEP:-}" = 1 ]; then
        cp "$dir/$name.out" "tests/editapp/$name.out"
    elif ! diff -u "tests/editapp/$name.out" "$dir/$name.out" > "$dir/$name.diff" 2>&1; then
        echo "editapp_test: $name: the transcript differs:"
        head -60 "$dir/$name.diff"
        bad=$((bad + 1))
    fi
    n=$((n + 1))
done
echo "editapp_test: $bad failures ($n scripts)"
[ $bad = 0 ]
