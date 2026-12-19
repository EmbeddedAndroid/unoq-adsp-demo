#!/bin/sh
# check-opt.py: a later -O2 overriding the requested -O3 fails, -O3 last
# passes, a flag without -O is checked for presence, an app source missing
# the flags fails, non-app sources are ignored, and a named file that is
# not an app source fails.
D=$(cd "$(dirname "$0")/../.." && pwd) T=$(mktemp -d); trap 'rm -rf $T' EXIT
C=$D/tools/check-opt.py
e() { printf '{"file": "/w/%s", "command": "clang %s -o %s.obj -c %s"}' "$1" "$2" "$3/$1" "$1"; }
db() { printf '[%s]\n' "$1" > $T/cc.json; }
A=app/CMakeFiles/app.dir Z=zephyr/CMakeFiles/zephyr.dir
r=0
ok() { python3 $C $T/cc.json "$@" > /dev/null 2>&1 || { echo "FAIL expected pass: $*"; r=1; }; }
bad() { python3 $C $T/cc.json "$@" > /dev/null 2>&1 && { echo "FAIL expected fail: $*"; r=1; }; }
db "$(e zhex_bench_mandel.c '-O3 -mv66 -O2' $A)"; bad -O3 zhex_bench_mandel.c
db "$(e zhex_bench_mandel.c '-O2 -mv66 -O3' $A),$(e ei.cpp '-O2 -O3' $A),$(e kernel.c '-O2' $Z)"
ok -O3 zhex_bench_mandel.c ei.cpp
bad -O3 nosuch.c
bad -O3 kernel.c
db "$(e zhex_bench_mandel.c '-O2 -funroll-loops' $A),$(e ei.cpp '-O2' $A)"; bad -funroll-loops
db "$(e zhex_bench_mandel.c '-O2 -funroll-loops' $A)"; ok -funroll-loops zhex_bench_mandel.c
db "$(e kernel.c '-O2' $Z)"; bad -O2
[ $r = 0 ] && echo "check-opt-test: PASS"
exit $r
