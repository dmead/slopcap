#!/bin/sh
# own-display.sh NUMBER COMMAND...: run COMMAND on an X display of its own (Xvfb :NUMBER), so several of the
# application's test programs can run side by side without sharing a screen, its focus and its window stack.
# Without Xvfb, or with that display already there, COMMAND runs on whatever display it finds.
n=$1
shift
if ! command -v Xvfb >/dev/null 2>&1 || [ -e "/tmp/.X11-unix/X$n" ]; then exec "$@"; fi
Xvfb ":$n" -screen 0 1280x1024x24 -nolisten tcp >/dev/null 2>&1 &
x=$!
trap 'kill $x 2>/dev/null' EXIT INT TERM
i=0
while [ ! -e "/tmp/.X11-unix/X$n" ] && [ $i -lt 50 ]; do
    sleep 0.1
    i=$((i + 1))
done
DISPLAY=":$n" "$@"
