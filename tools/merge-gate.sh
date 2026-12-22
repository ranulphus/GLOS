#!/usr/bin/env bash
# merge-gate.sh - GLOS's merge gate: the host tests and every Loop A suite.
#
#   tools/merge-gate.sh                   here: one suite after another (the host to itself: other Loop A
#                                         runs beside it slow the guests and fail its timings)
#                                         (tools/merge-gate-lanes.sh runs it here in lanes, as fast as there)
#   tools/merge-gate.sh remote [COMMIT]   on another machine: devserver by default (the owner's choice,
#                                         2026-11-12: at most 8 emulators at once there, niced, in Docker)
#
# Remote: COMMIT (default HEAD; uncommitted changes are not sent) and RetroGPU's HEAD are sent; what the
# suites read is kept in step there (rsync: the toolchains, the emulator and its ROMs, Loop A's and GLOS's
# caches, the games' inputs built here); everything is built in the dev container; the Loop A suites run
# in lanes under that machine's limit on emulators; the logs come back to out/gate-remote/. The run goes on
# there if the connection drops, and this script picks it up again. Exit status: 0 if every suite passed.
# A few suites stay here even then (HERE_SUITES): their test driver starts containers of its own and wants
# Python modules the dev container hasn't got, and the other machine's own system is left alone. They are
# short, and run here one after another while the rest runs there, in a checkout of their own of the same
# commit (GATE_HERE_DIR, ~/wt-glos-gate: a git worktree), so that work goes on in this one meanwhile.
#
# There, GLOS is ~/GLOS-gate and RetroGPU is ~/RetroGPU (never ~/GLOS: RetroGPU's regress-remote.sh keeps
# ~/GLOS/include in step with this machine's, under any checkout there).
#
# Environment: ONLY="loopa-ssh loopa-api" (those suites alone), JOBS (a suite's emulators at once: 3 here;
# there, as many as the lanes leave each other, so that none waits for room with its test's clock running);
# remote: GATE_HOST (retro@devserver), GATE_LANES (suites at once, 4), LOOPA_MAX_VMS (8), MGA_NICE (10),
# LOOPA_MIN_FREE_MB (8192: an emulator starts only while that machine has this much memory available; the owner's
# choice of 2026-11-17, after a gate's 5 GB helped the kernel's OOM killer end another project's job there). There
# the gate's processes are also the first the OOM killer ends (LOOPA_OOM_FIRST, tests/loopa/jobs.py).
# Every suite's cases start GLOS natively, here and there (docs/v1/native-dos.md, N7): the gate's default since
# 2026-12-01, and the only way since hosted mode's end (LOOPA_NATIVE is no more: step 7b).
set -euo pipefail
# (The whole of it is read before any of it runs, in these braces: a script changed on disk while it waits,
# by an edit or a checkout, would go on from the wrong place.)
{
root=$(cd "$(dirname "$0")/.." && pwd -P)
cd "$root"
rgpu=${RETROGPU:-$HOME/RetroGPU}

# The suites, the long ones first (the lanes fill better: xargs hands them out in this order), by their minutes in
# the gate of 2026-11-25 here (4 lanes of 2) and since: a lane can't end before its longest suite, so loopa-native
# (75 minutes whole) runs as two halves; since 2026-12-06 (speed-up 2) the native and GUI scripts run in parts of
# about the same cost, each part a suite (loopa-native-1..3, loopa-gui-1..2: about 25 and 20 minutes against the
# 62 and 41 of native-b and gui whole), so no lane waits on one long suite. Keep the order as suites grow. The
# first two are host tests. Since 2026-12-06 the order is the minutes each took in gate-ross-1206 (devserver, 4 lanes
# of 2): there ndos, listed late, ran alone for the last 16 minutes.
HOST_SUITES="host-test gui-goldens"
LOOPA_SUITES="loopa-nboot loopa-audio loopa-desk loopa-ssh loopa-native-3 loopa-native-1 loopa-floppy
    loopa-native-2 loopa-shlib loopa-ndos loopa-gui-1 loopa-gui-2 loopa-sess loopa-games loopa-api loopa-glwin loopa-display
    loopa-cdrom loopa-gpu loopa-sshc loopa-win loopa-dpmi loopa-cache loopa-apps loopa-vnc loopa-pkg loopa-sdlwin
    loopa-m5exit loopa-control loopa-console loopa-qemu-usb loopa-qemu-sse loopa-time loopa-thr loopa-netapp
    loopa-joy loopa-input loopa-config loopa-gdbprog loopa-https"
# (loopa-shlib joined 2026-12-20 with the shared toolkit's S8: twenty apps on GUI.SHL, each batch's cases in it.)
# (Hosted mode's end, step 6, 2026-12-10: loopa-hosted, which guarded the DOS rescue path, and loopa-m1, whose cases
# were all hosted, left the gate; step 7b removed them.)
HERE_SUITES="loopa-pkg loopa-https loopa-vnc loopa-sshc loopa-qemu-usb loopa-qemu-sse"
if [ -n "${ONLY:-}" ]; then
    HOST_SUITES=$(for s in $HOST_SUITES; do case " $ONLY " in *" $s "*) echo "$s";; esac; done)
    LOOPA_SUITES=$(for s in $LOOPA_SUITES; do case " $ONLY " in *" $s "*) echo "$s";; esac; done)
fi
jobs=${JOBS:-3}

line() {    # SUITE RC SECONDS LOG: the summary's line for a suite
    local skip
    skip=$(grep -c ' SKIP' "$4" || true)        # (said where there are any: a gate that runs fewer cases shows it)
    echo "$1 exit=$2 $(( $3 / 60 )) min pass=$(grep -c ' PASS' "$4" || true) fail=$(grep -c ' FAIL' "$4" || true)$([ "$skip" -gt 0 ] && echo " skip=$skip")"
}

# ---- here ---------------------------------------------------------------------
if [ "${1:-}" != remote ]; then
    log=out/gate; mkdir -p $log
    t0=$(date +%s) bad=0
    "$rgpu/tools/dev" env RETROGPU="$rgpu" make -s all > $log/build.log 2>&1 || { echo "build failed: $log/build.log"; exit 1; }
    for s in $HOST_SUITES $LOOPA_SUITES; do
        s0=$(date +%s) rc=0
        make -s JOBS="$jobs" "$s" > "$log/$s.log" 2>&1 || rc=$?
        line "$s" $rc $(( $(date +%s) - s0 )) "$log/$s.log"
        if [ $rc -ne 0 ]; then
            bad=1
            grep ' FAIL\|^    ' "$log/$s.log" | cut -c1-600 | head -8 || true
        fi
    done
    echo "total $(( ($(date +%s) - t0) / 60 )) min"
    exit $bad
fi

# ---- on another machine ---------------------------------------------------------
commit=$(git rev-parse --verify "${2:-HEAD}^{commit}")
host=${GATE_HOST:-retro@devserver}
lanes=${GATE_LANES:-4} vms=${LOOPA_MAX_VMS:-8} niceness=${MGA_NICE:-10} minfree=${LOOPA_MIN_FREE_MB:-8192}
tjobs=${JOBS:-$(( vms / lanes > 0 ? vms / lanes : 1 ))}
# RetroGPU is ~/RetroGPU, or (RETROGPU=) another checkout of it, for a branch's run: its HEAD is sent, and its
# own built DOS-GL programs and library (gl/build/exe, gl/build/lib: GLOS's savers are linked against
# libGL.a) take ~/RetroGPU's place there. A suite whose programs
# it has not built is refused here: there it would run the ones ~/RetroGPU built, another branch's. Fifth
# Wheel in loopa-games is ~/FifthWheel's build unless FIFTHWHEEL_DIR names another checkout's (one built against
# that branch).
other=
[ "$(cd "$rgpu" && pwd -P)" = "$HOME/RetroGPU" ] || other=$(cd "$rgpu" && pwd -P)
if [ -n "$other" ]; then
    need() { [ -e "$other/gl/build/$2" ] || { echo "merge-gate: $1 needs $other/gl/build/$2, which is not built" >&2; exit 1; }; }
    for s in $LOOPA_SUITES; do
        case $s in
            loopa-glwin) need $s exe/conform/T01.EXE;;
            loopa-sdlwin) need $s exe/conform/T01.EXE; need $s exe/SDLGL.EXE;;
        esac
    done
fi
# The game ports (PrBoom-plus, JFDuke3D for loopa-games) are ~/DOS-Ports's builds since 2026-12-11 (the owner's move
# out of RetroGPU; DOSPORTS_DIR in config.mk): its build/doom, build/duke3d and their games.json go there as they are.
case " $LOOPA_SUITES " in *" loopa-games "*)
    [ -e "$HOME/DOS-Ports/build/doom/PRBOOMP.EXE" ] && [ -e "$HOME/DOS-Ports/build/duke3d/DUKEDGL.EXE" ] \
        || { echo "merge-gate: loopa-games needs ~/DOS-Ports's build (make doom duke3d there)" >&2; exit 1; };;
esac
# GLOS's savers (apps/savers) are linked against DOS-GL's library as it is built here.
[ -e "$rgpu/gl/build/lib/libGL.a" ] || { echo "merge-gate: $rgpu/gl/build/lib/libGL.a is not built (make -C $rgpu/gl)" >&2; exit 1; }
rcommit=$(git -C "$rgpu" rev-parse HEAD)
if [ -z "${2:-}" ] && [ -n "$(git status --porcelain --untracked-files=no)" ]; then
    echo "merge-gate: uncommitted changes are not sent; running $(git log -1 --format=%h "$commit")" >&2
fi
[ -z "$(git -C "$rgpu" status --porcelain --untracked-files=no)" ] \
    || echo "merge-gate: RetroGPU has uncommitted changes, which are not sent; its $(git -C "$rgpu" log -1 --format=%h)" >&2

there= here=
for s in $LOOPA_SUITES; do
    case " $HERE_SUITES " in *" $s "*) here="$here $s";; *) there="$there $s";; esac
done

# What the suites read, in step (paths relative to both homes).
rshow() { git -C "$rgpu" show "$rcommit:$1"; }
box86_commit=$(rshow tools/setup/versions.mk | sed -n 's/^BOX86_COMMIT *:= *//p')
key=$( { echo "$box86_commit"; rshow tools/86box/series;
         rshow tools/86box/series | grep -v '^#' | while read -r p; do [ -n "$p" ] && rshow "tools/86box/patches/$p"; done; } \
       | sha256sum | cut -c1-16)
box=.cache/mga-glide/86box/bin/86Box-$key
[ -x "$HOME/$box" ] || { echo "merge-gate: no emulator built for RetroGPU $(git -C "$rgpu" log -1 --format=%h) here (make 86box there)" >&2; exit 1; }
optdir() { sed -n "s|^$1 *?= *\$(HOME)/||p" config.mk; }
paths=("$(optdir WATCOM)" "$(optdir DJGPP_PREFIX)" "$box"
       .cache/mga-glide/86box/roms .cache/mga-glide/loopa .cache/mga-glide/dl .cache/mga-glide/games
       .cache/mga-glide/glos .cache/mga-glide/fixtures/games FifthWheel/build/dos/FWHEEL.EXE FifthWheel/build/data/WORLD.PAK
       RetroGPU/gl/build/exe RetroGPU/gl/build/lib
       DOS-Ports/build/doom DOS-Ports/build/duke3d DOS-Ports/tools/doom/games.json DOS-Ports/tools/duke3d/games.json
       GLOSBench/build/dos/GLBENCH.EXE GLOSBench/build/data/GCANY.PAK)  # (GLOS Bench: loopa-desk's smoke run)
present=()
for p in "${paths[@]}"; do
    case "$p" in
        RetroGPU/*) [ -z "$other" ] || continue;;
        FifthWheel/*) [ -z "${FIFTHWHEEL_DIR:-}" ] || continue;;
    esac
    [ -e "$HOME/$p" ] && present+=("$p")
done
echo "merge-gate: syncing ${#present[@]} paths to $host"
ssh -o BatchMode=yes "$host" '
    for r in glos-gate retrogpu-gate; do [ -d $r.git ] || git init -q --bare $r.git; done
    [ -d RetroGPU/.git ] || { mkdir -p RetroGPU && git -C RetroGPU init -q && git -C RetroGPU remote add origin "$HOME/retrogpu-gate.git"; }
    [ -d GLOS-gate/.git ] || { mkdir -p GLOS-gate && git -C GLOS-gate init -q && git -C GLOS-gate remote add origin "$HOME/glos-gate.git"; }'
# (2026-12-22, DOS-GL's devserver convention, as dgk's remote.sh and RetroGPU's regress-remote.sh: these paths are
# shared there by every session's runner, so they are added to and brought up to date, never deleted from (a --delete
# here took files another runner was reading), and flock files are left as they are: '*.lock'. The 86Box binary's
# name is its key, so a new build is a new file. ~/RetroGPU and ~/GLOS-gate there are this script's own.)
( cd "$HOME" && rsync -aR --exclude '*.lock' --exclude __pycache__ --exclude '/.cache/mga-glide/glos/bin-*' \
      --exclude /.cache/mga-glide/glos/trace "${present[@]}" "$host:" )
if [ -n "$other" ]; then
    for d in exe lib; do
        if [ -d "$other/gl/build/$d" ]; then
            ssh -o BatchMode=yes "$host" "mkdir -p RetroGPU/gl/build"
            rsync -a --delete --exclude __pycache__ "$other/gl/build/$d" "$host:RetroGPU/gl/build/"
        fi
    done
fi
if [ -n "${FIFTHWHEEL_DIR:-}" ]; then
    ssh -o BatchMode=yes "$host" "mkdir -p FifthWheel/build/dos FifthWheel/build/data"
    rsync -a "$FIFTHWHEEL_DIR/build/dos/FWHEEL.EXE" "$host:FifthWheel/build/dos/"
    rsync -a "$FIFTHWHEEL_DIR/build/data/WORLD.PAK" "$host:FifthWheel/build/data/"
fi
git push -q --force "$host:glos-gate.git" "$commit:refs/heads/gate"
git -C "$rgpu" push -q --force "$host:retrogpu-gate.git" "$rcommit:refs/heads/gate"

# The run there: built in the dev container, then the Loop A suites in lanes; out/gate/done holds its result.
echo "merge-gate: $(git log -1 --format='%h %s' "$commit" | cut -c1-70) with RetroGPU $(git -C "$rgpu" log -1 --format=%h)" \
     "on $host (lanes $lanes, $tjobs emulators a suite, $vms in all, nice $niceness)"
ssh -o BatchMode=yes "$host" "set -e
    git -C RetroGPU fetch -q origin gate && git -C RetroGPU checkout -q -f --detach $rcommit
    cd GLOS-gate
    git fetch -q origin gate && git checkout -q -f --detach $commit && git clean -fdq
    mkdir -p out/gate && find out/gate -type f -delete
    mkdir -p \$HOME/.cache/mga-glide/86box-glosgate/bin
    ln -sfn ../../86box/bin/86Box-$key \$HOME/.cache/mga-glide/86box-glosgate/bin/86Box
    ln -sfn ../86box/roms \$HOME/.cache/mga-glide/86box-glosgate/roms
    MGA_NICE=$niceness LOOPA_MAX_VMS=$vms LOOPA_MIN_FREE_MB=$minfree LOOPA_OOM_FIRST=1 GATE_LANES=$lanes JOBS=$tjobs \
        HOST_SUITES='$(echo $HOST_SUITES)' \
        LOOPA_SUITES='$(echo $there)' \
        setsid nohup bash tools/merge-gate-there.sh > out/gate-run.log 2>&1 < /dev/null &"
dest=$root/out/gate-remote/${host#*@}-$(date +%Y%m%d-%H%M%S)
mkdir -p "$dest"
bad=0
if [ -n "$here" ]; then                         # (meanwhile, here)
    hdir=${GATE_HERE_DIR:-$HOME/wt-glos-gate}
    if [ -e "$hdir/.git" ]; then
        git -C "$hdir" checkout -q -f --detach "$commit" && git -C "$hdir" clean -fdq
    else
        git worktree add -q --detach "$hdir" "$commit"
    fi
    ( cd "$hdir" && "$rgpu/tools/dev" env RETROGPU="$rgpu" make -s all ) > "$dest/here-build.log" 2>&1 \
        || { echo "merge-gate: the build here failed ($dest/here-build.log)"; bad=1; }
    for s in $here; do
        s0=$(date +%s) rc=0
        ( cd "$hdir" && make -s JOBS="$jobs" "$s" ) > "$dest/$s.log" 2>&1 || rc=$?
        line "$s (here)" $rc $(( $(date +%s) - s0 )) "$dest/$s.log" | tee -a "$dest/here.txt"
        if [ $rc -ne 0 ]; then
            bad=1
            grep ' FAIL\|^    ' "$dest/$s.log" | cut -c1-600 | head -8 | tee -a "$dest/here.txt" || true
        fi
    done
fi
rc=
while [ -z "$rc" ]; do                          # (a dropped connection: the run goes on there, ask again)
    rc=$(ssh -o BatchMode=yes -o ServerAliveInterval=30 "$host" \
             'while [ ! -f GLOS-gate/out/gate/done ]; do sleep 15; done; cat GLOS-gate/out/gate/done' 2>/dev/null) || rc=
    [ -n "$rc" ] || sleep 20
done
rsync -a "$host:GLOS-gate/out/gate/" "$host:GLOS-gate/out/gate-run.log" "$dest/"
cat "$dest/summary.txt"
[ ! -f "$dest/here.txt" ] || cat "$dest/here.txt"
echo "merge-gate: logs in $dest"
[ "$rc" = 0 ] && [ $bad = 0 ]
exit
}
