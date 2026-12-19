#!/bin/bash
# build-adsp.sh FP: in the zephyr-hexagon container, build the Agatti ADSP
# images with fingerprint FP into /work/out/FP.
# Layout (pil_adsp_mem 0x51a00000 + 28 MiB, PAS entry = carveout base):
#   H2 + boot VM at 0x51a00000, Zephyr at 0x52000000, shared uncached
#   page 0x53400000 (console ring 1 MiB, frame ring at +1 MiB), H2 boot VM
#   breadcrumb 0x53580000, stage-0 breadcrumb 0x53590000.
# The boot VM gives the guest a linear map (ZHEX_LINEAR): Zephyr
# cacheable, shared page and SMEM uncached, LPASS QDSP6SS (IPC) and the
# low TCSR window as device memory. H2 is built ARCHV=65 (the makefile
# folds 66 into 65); Zephyr is built -mv66 by the SoC.
# Images: bc0 (stage 0 only, no H2), hello (apps/hexhw + SMP2P ready),
# mandel (apps/mandel + SMP2P ready; the Edge Impulse export and picolibc
# from tools/setup-vm.sh).
# MOJO_OBJ (a /work path from tools/mojo2hexagon.sh) adds the Mojo
# Mandelbrot to mandel's bench and as the "fx mojo" kernel; APP_OPT (e.g.
# -O3) compiles the app with extra optimisation flags.
set -euo pipefail
FP=${1:?fingerprint}
git config --global --add safe.directory "*"
W=/work O=/work/out/$FP
BASE=0x51a00000 ZBASE=0x52000000 H2BC=0x53580000 S0BC=0x53590000 ARCHV=65
TC=/opt/hexagon-toolchain/bin
# H2 needs the Qualcomm Hexagon compiler (-ffixed-r20..r28, -moslib=h2);
# the SDK 6.x one stops at v68, Hexagon tools 8.6.05 (public "open access"
# download, tools/setup-vm.sh) still targets v65/v66.
H2T=$W/tools-8.6.05/Tools
export PATH=$H2T/bin:$W/tools/h2shim:$PATH ZEPHYR_BASE=$W/zephyr
[ -e $O/sources.txt ] && { echo "$O exists: fingerprints are never reused" >&2; exit 1; }
mkdir -p $O
{ echo "fp $FP"; echo "zephyr $(git -C $W/zephyr rev-parse HEAD)"
  echo "h2 $(git -C $W/zephyr/hexagon-hypervisor rev-parse HEAD) + patches/h2-agatti-linear-breadcrumbs.patch"
  echo "llvm $($TC/clang --version | head -1) (Zephyr)"; echo "h2 compiler $($H2T/bin/hexagon-clang --version | head -1)"
  echo "ei export $(git -C $W/ei-export remote get-url origin) $(git -C $W/ei-export rev-parse HEAD)"
  echo "picolibc $(git -C $W/modules/picolibc rev-parse HEAD) + patches/picolibc-hexagon-ieeefp.patch"
  [ -z "${MOJO_OBJ:-}" ] || echo "mojo $MOJO_OBJ $(sha256sum < $MOJO_OBJ | cut -c1-16)"
  [ -z "${APP_OPT:-}" ] || echo "app opt $APP_OPT"; } > $O/sources.txt

$TC/clang --target=hexagon -mv66 -c "-DFPSTR=\"$FP\"" -DBC=$S0BC $W/stage0/bc0.S -o $O/bc0.o
sed "s/BASE/$BASE/" $W/stage0/bc0.ld > $O/bc0.ld
$TC/ld.lld -T $O/bc0.ld -e _start $O/bc0.o -o $O/bc0.elf

if [ -n "${ONLY_BC0:-}" ]; then
	python3 $W/tools/mkmbn.py $O/bc0.mbn $FP $O/bc0.elf > $O/mkmbn-bc0.log && echo bc0 > $O/images.txt
	aarch64-linux-gnu-gcc -static -O2 -Wall -o $O/memdump $W/tools/memdump.c
	cd $O && sha256sum *.mbn memdump > SHA256SUMS
	exit 0
fi
H=$W/h2-agatti
if [ ! -f $H/.built ]; then
	rm -rf $H; cp -a $W/zephyr/hexagon-hypervisor $H; git -C $H clean -fdxq
	# 8.6.05 warns on code the 19.x compiler accepts (unused-but-set):
	# keep the warnings, drop -Werror in this build copy only
	grep -rl -e "-Werror" $H --include=Makefile --include=makefile --include=Makefile.inc.tools |
		xargs sed -i 's/ -Werror\b//g' 
	make -C $H USE_PKW=0 ARCHV=$ARCHV TARGET=opt NULL_ANGEL_TRAP=1 H2K_LOAD_ADDR=$BASE -j$(nproc) > $O/h2-kernel.log 2>&1
	touch $H/.built
fi
git -C $H clean -fdxq -- linux
git -C $H checkout -q -- linux
git -C $H apply $W/patches/h2-agatti-linear-breadcrumbs.patch
INSTALLPATH=$H/artifacts/v$ARCHV/opt/install KERNELPATH=$H/artifacts/v$ARCHV/opt/build/kernel \
make -C $H/linux USE_PKW=0 ARCHV=$ARCHV NO_LOAD=1 NO_PRINT=1 NULL_ANGEL_TRAP=1 \
	H2K_LOAD_ADDR=$BASE LINUX_LINK_ADDR=$ZBASE \
	EXTRA_CFLAGS="-DZHEX_BC=$H2BC -DZHEX_FP='\"$FP\"' -DZHEX_LINEAR" loadlinux > $O/loadlinux.log 2>&1
cp $H/linux/loadlinux $O/loadlinux.elf
grep -aq "$FP" $O/loadlinux.elf || { echo "loadlinux lacks $FP: stale boot VM" >&2; exit 1; }

zb() {
	local n=$1 src=$2
	{ cmake -GNinja -B $O/build-$n -S $src -DBOARD=agatti_adsp \
		-DBOARD_ROOT=$W/zroot -DSOC_ROOT=$W/zroot "-DCONFIG_ZHEX_FINGERPRINT=\"$FP\"" \
		-DEXTRA_CONF_FILE=$W/zroot/conf/rdy.conf \
		-DZEPHYR_MODULES=$W/modules/picolibc -DEI_DIR=$W/ei-export \
		"-DZHEX_MOJO_OBJ=${MOJO_OBJ:-}" "-DZHEX_APP_OPT=${APP_OPT:-}" &&
	  ninja -C $O/build-$n; } > $O/zephyr-$n.log 2>&1
}
: > $O/images.txt; : > $O/build-failed.txt
python3 $W/tools/mkmbn.py $O/bc0.mbn $FP $O/bc0.elf > $O/mkmbn-bc0.log && echo bc0 >> $O/images.txt
for e in ${LIST:-hello:zroot/apps/hexhw mandel:zroot/apps/mandel}; do
	IFS=: read -r n src <<< "$e"
	if zb $n $W/$src; then
		python3 $W/tools/mkmbn.py $O/$n.mbn $FP $O/loadlinux.elf $O/build-$n/zephyr/zephyr.elf > $O/mkmbn-$n.log
		[ -z "${APP_OPT:-}" ] || [ $n != mandel ] || python3 $W/tools/check-opt.py \
			$O/build-$n/compile_commands.json "$APP_OPT" zhex_bench_mandel.c ei.cpp
		echo $n >> $O/images.txt
	else
		echo "$n $src" >> $O/build-failed.txt
	fi
done
aarch64-linux-gnu-gcc -static -O2 -Wall -o $O/memdump $W/tools/memdump.c
aarch64-linux-gnu-gcc -static -O2 -Wall -I$W/shared -o $O/zhex-relay $W/relay/zhex-relay.c
OBJDUMP=aarch64-linux-gnu-objdump sh $W/relay/tests/shm_str_test.sh $O/zhex-relay
cd $O && sha256sum *.mbn memdump zhex-relay > SHA256SUMS
