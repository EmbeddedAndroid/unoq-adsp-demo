#!/bin/bash
# build-stm32-bench.sh FP: build the STM32 benchmark app (stm32/zhex_bench,
# signed for the MCUboot the demo installs) into ~/work/out/FP/stm32-bench
# on the lease, in the same container and Zephyr tree as build-stm32.sh.
set -euo pipefail
FP=${1:?fp}
W=$HOME/work S=$HOME/work/stm32-ws O=$HOME/work/out/$FP/stm32-bench
ZSHA=${ZSHA:-581220918ca542224df790eed1c0170b8808082a}
mkdir -p $O
if [ ! -d $S/zephyr ]; then
	mkdir -p $S && git clone -q -b bridge https://github.com/EmbeddedAndroid/zephyr.git $S/zephyr
fi
git -C $S/zephyr checkout -q $ZSHA
rm -rf $S/bench && cp -r $W/stm32/zhex_bench $S/bench
echo "#define ZHEX_BENCH_FP \"$FP\"" > $S/bench/src/fp.h
sudo docker run --rm -e EI_DIR=/zhex/ei-export -e ZHEX_SRC=/zhex -v $S:/ws -v $W:/zhex:ro -w /ws zephyr-unoq:1.0.1 bash -euo pipefail -c "
[ -d .west ] || west init -l zephyr
west update -n hal_stm32 cmsis cmsis_6 mcuboot mbedtls tinycrypt zcbor > /dev/null 2>&1 || west update -n hal_stm32 cmsis cmsis_6 mcuboot mbedtls zcbor
pip install -q imgtool cryptography cbor2 >/dev/null 2>&1 || true
west build -p always --sysbuild -b arduino_uno_q -d build-bench bench
" > $O/build.log 2>&1 || { tail -40 $O/build.log; exit 1; }
cp $S/build-bench/bench/zephyr/zephyr.signed.bin $O/bench.signed.bin
cp $S/build-bench/bench/zephyr/zephyr.elf $O/bench.elf
grep -aq "$FP" $O/bench.signed.bin || { echo "bench lacks $FP" >&2; exit 1; }
echo "zephyr-bridge $ZSHA" > $O/sources.txt
cd $O && sha256sum bench.signed.bin bench.elf > SHA256SUMS && cat SHA256SUMS
