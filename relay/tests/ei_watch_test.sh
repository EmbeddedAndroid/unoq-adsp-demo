#!/bin/sh
# ei_watch_test.sh: run zhex-ei-watch (with busybox sh when there is one,
# as on the image) on a fake console log and /proc/stat; it must print
# only the inference lines, without the carriage return or a shell prompt
# before them, each with the A53
# load since the previous one.
set -eu
W=$(cd "$(dirname "$0")/../.." && pwd)
S=$W/meta-unoq-adsp-demo/recipes-demo/zhex-relay/files/zhex-ei-watch.sh
SH=sh
command -v busybox >/dev/null && SH="busybox sh"
T=$(mktemp -d)
pid=
trap 'pkill -P $pid 2>/dev/null; kill $pid 2>/dev/null; rm -rf $T' EXIT
echo "cpu  100 0 100 800 0 0 0 0 0 0" > $T/stat
: > $T/log
ZHEX_LOG=$T/log ZHEX_STAT=$T/stat $SH $S > $T/out &
pid=$!
sleep 1.5
echo "cpu  150 0 150 900 0 0 0 0 0 0" > $T/stat
printf 'fx: ei: Edge Impulse\r\nzhex ei: #1 input idle (auto): idle 1.00 snake 0.00 updown 0.00 wave 0.00, anomaly -0.44 -> idle, 59000 us\r\n' >> $T/log
sleep 2.5
echo "cpu  160 0 160 1060 20 0 0 0 0 0" > $T/stat
printf 'zhex:~$ zhex ei: #2 input wave: idle 0.04 snake 0.02 updown 0.00 wave 0.94, anomaly 0.40 -> wave, 59100 us\n' >> $T/log
sleep 2.5
cat $T/out
want="zhex-ei-watch: inferences on the ADSP; A53 busy since the previous line
#1 input idle (auto): idle 1.00 snake 0.00 updown 0.00 wave 0.00, anomaly -0.44 -> idle, 59000 us | A53 busy 50.0%
#2 input wave: idle 0.04 snake 0.02 updown 0.00 wave 0.94, anomaly 0.40 -> wave, 59100 us | A53 busy 10.0%"
[ "$(cat $T/out)" = "$want" ] && echo "PASS ei_watch_test ($SH)" || { echo "FAIL ei_watch_test ($SH)"; exit 1; }
