#!/bin/sh
# fx_kernel_test.c on the build lease: the Mojo Mandelbrot kernel built
# for the host and linked into the effect code with ZHEX_MOJO, so "fx c"
# and "fx mojo" render identical frames. Then fx_test.c both ways: with
# ZHEX_MOJO the kernel is accepted, without it "fx mojo" is refused.
# MOJO is the Mojo SDK (tools/setup-vm.sh puts it in ~/mojo-venv).
set -eu
D=$(cd "$(dirname "$0")/../.." && pwd) T=$(mktemp -d); trap 'rm -rf $T' EXIT
MOJO=${MOJO:-$HOME/mojo-venv/bin/mojo}
A=$D/zroot/apps/mandel
CF="-O2 -Wall -Werror -I $D/shared -I $D/shared/bench -I $A/src"
"$MOJO" build --emit object -o $T/mojo.o $D/shared/bench/zhex_bench_mandel.mojo
cc $CF -DZHEX_MOJO -o $T/fx_kernel_test $A/tests/fx_kernel_test.c $A/src/fx*.c \
	$A/src/ei_motion.c $D/shared/bench/zhex_bench_mandel.c $T/mojo.o -lm
$T/fx_kernel_test
cc $CF -DZHEX_MOJO -o $T/fx_test_mojo $A/tests/fx_test.c $A/src/fx*.c $A/src/ei_motion.c \
	$T/mojo.o -lm
$T/fx_test_mojo > $T/mojo.log || { tail -5 $T/mojo.log; exit 1; }
tail -1 $T/mojo.log
cc $CF -o $T/fx_test_c $A/tests/fx_test.c $A/src/fx*.c $A/src/ei_motion.c -lm
$T/fx_test_c > $T/c.log || { tail -5 $T/c.log; exit 1; }
tail -1 $T/c.log
echo "fx-kernel-test.sh: PASS"
