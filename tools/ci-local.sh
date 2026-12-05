#!/bin/bash
# The jobs of .github/workflows/ci.yml on this machine, in Docker, instead of on GitHub Actions (which costs minutes on
# a private repository). The commit is checked out into its own worktree, build/ci/src, whose build folders are kept
# between runs (later runs are incremental), and every job runs there, also when another has failed. The jobs run side
# by side: each has a build folder and containers of its own, so a run takes about as long as its longest job, not
# their sum. Each job then compiles on half the cores and tests on a quarter (SLOPCAP_BUILD_JOBS, SLOPCAP_TEST_JOBS to
# choose): seven builds with a compiler per core each leave the tests that time things too little. Only the Windows test
# programs wait for the other jobs: they run on this desktop, not in a container, and some of them time things.
#   tools/ci-local.sh [--jobs "JOB ..."] [--serial] [--windows-smoke] [--upload DEST] [REF]
#     --serial             the jobs in turn, as before (a machine with few cores or little memory)
#     REF                  the commit to test (default HEAD; uncommitted changes are not tested)
#     --jobs               a subset of: linux-debug linux-asan linux-tsan linux-release coverage windows-exe windows-tests
#     --windows-smoke      also start the Windows exe on this desktop (Windows only; a window opens for about 10 s)
# windows-tests builds the Windows release with every test program and runs them here when this is Windows (their
# windows open on this desktop for a few minutes); elsewhere it builds them and fails as not run. It needs
# SLOPCAP_WIN_SDK_DLL_DIR (the release's camera DLLs: without them the camera backends aren't built, so go untested)
# and SLOPCAP_INDI_WSL (a WSL distro with indi-bin, for the INDI tests); both can go in build/ci/settings.sh.
#     --upload DEST        when every job passed, copy the zips and summary.txt to DEST/<time>-<commit>/ with rclone
#                          (DEST is an rclone remote and folder, e.g. drive:slopcap-builds; no share links are made)
# Machine-local settings, not in git, go in build/ci/settings.sh (read first): SLOPCAP_CI_UPLOAD (the default for
# --upload in full runs, those without --jobs), RCLONE (the rclone program when it isn't on PATH) and an exported RCLONE_CONFIG (rclone's own setting).
# On Windows run it from Git Bash with MSYS_NO_PATHCONV=1. Logs and summary.txt: build/ci/runs/<time>-<commit>/.
# When Docker doesn't answer, before the run or between jobs, Docker Desktop is started (docker desktop start).
# Exits 1 when a job or the upload failed. Not here: the macos job (it needs a Mac: the "Natively" steps in
# docs/developing.md). The Linux zip is started in a bare Ubuntu, as CI does, when an ubuntu:26.04 image is present
# (docker pull ubuntu:26.04).
set -uo pipefail

REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)
CI=${SLOPCAP_CI_DIR:-$REPO/build/ci}
WT=$CI/src
# shellcheck source=/dev/null
[ -f "$CI/settings.sh" ] && . "$CI/settings.sh"
JOBS="linux-debug linux-asan linux-tsan linux-release coverage windows-exe windows-tests"
SMOKE=0
SERIAL=0
UPLOAD=${SLOPCAP_CI_UPLOAD:-}
partial=0
upload_given=0
REF=HEAD
while [ $# -gt 0 ]; do
    case $1 in
        --jobs) JOBS=$2; partial=1; shift 2 ;;
        --windows-smoke) SMOKE=1; shift ;;
        --serial) SERIAL=1; shift ;;
        --upload) UPLOAD=$2; upload_given=1; shift 2 ;;
        -h|--help) awk 'NR > 1 && /^#/ { sub(/^# ?/, ""); print; next } NR > 1 { exit }' "$0"; exit 0 ;;
        *) REF=$1; shift ;;
    esac
done
[ $partial = 1 ] && [ $upload_given = 0 ] && UPLOAD=   # the default destination is for full runs
# Git for Windows wants D:/… paths, and with MSYS_NO_PATHCONV=1 (which docker/build.sh needs) nothing converts them
native() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
SHA=$(git -C "$(native "$REPO")" rev-parse --verify --quiet "$REF^{commit}") || { echo "not a commit: $REF" >&2; exit 2; }
docker_up() {   # Docker answers; if it doesn't, Docker Desktop is started (its CLI plugin waits until it's ready)
    docker info >/dev/null 2>&1 && return 0
    docker desktop version >/dev/null 2>&1 || return 1
    echo "Docker isn't answering: starting Docker Desktop" >&2
    docker desktop start --timeout 300 >/dev/null 2>&1 && docker info >/dev/null 2>&1
}
docker_up || { echo "Docker isn't answering, and Docker Desktop couldn't be started" >&2; exit 2; }

# the worktree: made once, then moved to the commit; untracked files go, the build folders stay
if [ ! -e "$WT/.git" ]; then
    mkdir -p "$CI"
    git -C "$(native "$REPO")" worktree add -f --detach "$(native "$WT")" "$SHA" >/dev/null || exit 2
else
    git -C "$(native "$WT")" checkout -q --detach --force "$SHA" &&
        git -C "$(native "$WT")" clean -q -ffdx -e /build/ || exit 2
fi
rm -rf "$WT/build/package"   # only this run's zips

RUN=$CI/runs/$(date +%Y%m%d-%H%M%S)-${SHA:0:7}
mkdir -p "$RUN"
SUMMARY=$RUN/summary.txt
echo "SlopCap local CI: $(git -C "$(native "$WT")" log -1 --format='%h %s')  ($(date '+%F %T'))" | tee "$SUMMARY"
failed=0

job() {   # job NAME COMMAND...: run in the worktree, log to RUN/NAME.log; its summary line to RUN/NAME.line, its exit
          # code to RUN/NAME.rc (written last: the file says the job is over)
    local name=$1 t0=$SECONDS rc result
    shift
    docker_up   # Docker Desktop can stop during a long run (a failing start leaves the error to the job's own log)
    (cd "$WT" && "$@") > "$RUN/$name.log" 2>&1
    rc=$?
    result=pass
    [ $rc -eq 0 ] || result="FAIL (exit $rc)"
    printf '  %-15s %-15s %5d s\n' "$name" "$result" $((SECONDS - t0)) > "$RUN/$name.line"
    echo $rc > "$RUN/$name.rc"
    [ $SERIAL = 1 ] || echo "  ... $name: $result after $((SECONDS - t0)) s" >&2
}
report() {   # report NAME: the job's line into the summary, and what its result means for the run
    cat "$RUN/$1.line" | tee -a "$SUMMARY"
    [ "$(cat "$RUN/$1.rc")" = 0 ] || failed=1
    [ "$1" = coverage ] && [ "$(cat "$RUN/$1.rc")" = 0 ] && coverage_ok=1
    return 0
}
start() {   # start NAME COMMAND...: the job in turn, or beside the others
    if [ $SERIAL = 1 ]; then
        job "$@"
        report "$1"
    else
        job "$@" &
    fi
}
others_done() {   # wait until every other job of this run is over (side by side only)
    local o
    [ $SERIAL = 1 ] && return 0
    for o in $JOBS; do
        [ "$o" = "$1" ] && continue
        while [ ! -e "$RUN/$o.rc" ]; do sleep 2; done
    done
}
coverage_ok=0
if [ $SERIAL = 0 ]; then
    cores=$(nproc 2>/dev/null || echo 4)
    export SLOPCAP_TEST_JOBS=${SLOPCAP_TEST_JOBS:-$(( (cores + 3) / 4 ))}
    export SLOPCAP_BUILD_JOBS=${SLOPCAP_BUILD_JOBS:-$(( (cores + 1) / 2 ))}
fi

linux_release() {   # build, pack, and start the zip in a bare Ubuntu (no Qt, only what a desktop has); the camera probes too
    docker/build.sh linux-release && tools/package.sh linux && tools/package.sh sonyprobe-linux &&
        tools/package.sh nikonprobe-linux || return 1
    if ! docker image inspect ubuntu:26.04 >/dev/null 2>&1; then
        echo "no ubuntu:26.04 image: the start in a bare Ubuntu was skipped (docker pull ubuntu:26.04 to include it)"
        return 0
    fi
    docker run --rm -v "$PWD:/src:ro" ubuntu:26.04 bash -euc '
        apt-get update -qq
        apt-get install -y -qq --no-install-recommends python3 libgl1 libegl1 libopengl0 libfontconfig1 libharfbuzz0b \
            libdbus-1-3 libglib2.0-0t64 libx11-xcb1 libxcb1 libudev1 >/dev/null
        cd /tmp && python3 -m zipfile -e /src/build/package/slopcap-linux-x64.zip . &&
            chmod +x slopcap-linux-x64/slopcap slopcap-linux-x64/bin/slopcap
        python3 /src/tools/package/make-test-ser.py test.ser
        QT_QPA_PLATFORM=offscreen slopcap-linux-x64/slopcap --settings /tmp/settings --camera sim:test.ser --record \
            --out /tmp/rec --quit-after 4 --screenshot /tmp/shot.png
        ls -l /tmp/rec/*.ser /tmp/shot.png'
}

windows_exe() {   # also the Sony and Nikon probes, each on its own (build/package/tools/: not release zips)
    docker/build.sh windows-static && tools/package.sh windows && tools/package.sh sonyprobe && tools/package.sh nikonprobe
}

windows_tests() {   # every test program for Windows, run here when this is Windows (tools/windows-tests.sh)
    [ -n "${SLOPCAP_WIN_SDK_DLL_DIR:-}" ] ||
        { echo "set SLOPCAP_WIN_SDK_DLL_DIR (the release's camera DLLs): without them the camera backends go untested"; return 1; }
    docker/build.sh windows-tests || return 1
    others_done windows-tests   # built beside them, run once the machine is quiet
    case $(uname -s) in
        MINGW* | MSYS* | CYGWIN*) tools/windows-tests.sh build/windows-tests ;;
        *) echo "built, but this isn't Windows: run tools/windows-tests.sh build/windows-tests on a Windows machine"; return 3 ;;
    esac
}

windows_smoke() {   # as CI's windows-smoke: replay a generated recording, record it, quit; check the log and the file
    case $(uname -s) in MINGW* | MSYS* | CYGWIN*) ;; *) echo "not on Windows: skipped"; return 0 ;; esac
    local tmp log py
    py=$(command -v python || command -v python3)
    tmp=$(mktemp -d)
    "$py" tools/package/make-test-ser.py "$(cygpath -w "$tmp/test.ser")" || return 1   # Windows' Python: a Windows path
    QT_LOGGING_RULES="qt.qpa.gl=true" build/windows-static/slopcap.exe --settings "$(cygpath -w "$tmp/settings")" \
        --camera "sim:$(cygpath -w "$tmp/test.ser")" --record --out "$(cygpath -w "$tmp/rec")" --quit-after 8 ||
        { echo "slopcap.exe exited with $?"; return 1; }
    log=$(ls -t "$(cygpath "$LOCALAPPDATA")"/SlopCap/SlopCap/logs/*.log | head -1)
    cat "$log"
    grep -q "record: start" "$log" || { echo "the recording didn't start"; return 1; }
    ls -l "$tmp"/rec/*.ser || { echo "no recording written"; return 1; }
    # The recording must leave the CPU mostly idle: a thread spinning while it waits costs a whole core (2026-10-29:
    # sub-millisecond sleeps don't sleep in a mingw build).
    local cores
    cores=$(grep "record: stop" "$log" | grep -o "cpu [0-9.]* cores" | awk '{print $2}' | tail -1)
    [ -n "$cores" ] || { echo "no CPU figure on the 'record: stop' line"; return 1; }
    echo "recording used $cores cores"
    awk -v c="$cores" 'BEGIN { exit !(c < 0.7) }' || { echo "the recording used $cores cores (limit 0.7): something spins"; return 1; }
    rm -rf "$tmp"
}

t_run=$SECONDS
for j in $JOBS; do
    case $j in
        linux-debug | linux-asan | linux-tsan) start "$j" docker/build.sh "$j" ;;
        linux-release) start "$j" linux_release ;;
        coverage) start "$j" tools/coverage.sh 90 ;;
        windows-exe) start "$j" windows_exe ;;
        windows-tests) start "$j" windows_tests ;;
        *) echo "  unknown job: $j" > "$RUN/$j.line"; echo 2 > "$RUN/$j.rc"; [ $SERIAL = 1 ] && report "$j" ;;
    esac
done
if [ $SERIAL = 0 ]; then
    wait
    for j in $JOBS; do report "$j"; done
fi
if [ $SMOKE = 1 ]; then
    job windows-smoke windows_smoke
    report windows-smoke
fi
echo "  in all: $((SECONDS - t_run)) s" | tee -a "$SUMMARY"

[ $coverage_ok = 1 ] &&
    echo "  coverage: $(grep '^TOTAL' "$WT/build/linux-coverage/coverage.txt" | awk '{print $NF}') of src/ lines" | tee -a "$SUMMARY"
for z in "$WT"/build/package/*.zip; do   # (the hash lets tools/release.sh check that it publishes this run's zip)
    [ -f "$z" ] && echo "  package: $z  sha256 $(sha256sum < "$z" | cut -c1-64)" | tee -a "$SUMMARY"
done
for z in "$WT"/build/package/tools/*.zip; do   # tools to hand out (the camera probes), never part of a release
    [ -f "$z" ] && echo "  tool: $z  sha256 $(sha256sum < "$z" | cut -c1-64)" | tee -a "$SUMMARY"
done
echo "  logs: $RUN" | tee -a "$SUMMARY"
[ $failed = 0 ] && echo "all jobs passed" | tee -a "$SUMMARY" || echo "SOME JOBS FAILED" | tee -a "$SUMMARY"

if [ -n "$UPLOAD" ]; then
    if [ $failed != 0 ]; then
        echo "upload: skipped (a job failed)" | tee -a "$SUMMARY"
    else
        dest=$UPLOAD/$(basename "$RUN")
        up=done
        for f in "$WT"/build/package/*.zip "$WT"/build/package/tools/*.zip "$SUMMARY"; do
            [ -f "$f" ] || continue
            "${RCLONE:-rclone}" copyto -q --no-traverse "$(native "$f")" "$dest/$(basename "$f")" || up=FAILED
        done
        echo "upload to $dest: $up" | tee -a "$SUMMARY"
        [ $up = done ] || failed=1
    fi
fi
exit $failed
