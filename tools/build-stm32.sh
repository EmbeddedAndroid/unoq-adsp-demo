#!/bin/bash
# build-stm32.sh FP: build the UNO Q STM32U585 bridge firmware (MCUboot +
# signed zhex_bridge app, sysbuild) from EmbeddedAndroid/zephyr branch
# bridge into ~/work/out/FP/stm32 on the lease. Runs the zephyr-unoq build
# container (docker/stm32.Dockerfile).
set -euo pipefail
FP=${1:?fp}
W=$HOME/work S=$HOME/work/stm32-ws O=$HOME/work/out/$FP/stm32
ZSHA=${ZSHA:-581220918ca542224df790eed1c0170b8808082a}
mkdir -p $O
if [ ! -d $S/zephyr ]; then
	mkdir -p $S && git clone -q -b bridge https://github.com/EmbeddedAndroid/zephyr.git $S/zephyr
fi
git -C $S/zephyr checkout -q $ZSHA
rm -rf $S/app && cp -r $W/stm32/zhex_bridge $S/app
echo "#define ZHEX_BRIDGE_FP \"$FP\"" > $S/app/src/fp.h
sudo docker run --rm -v $S:/ws -w /ws zephyr-unoq:1.0.1 bash -euo pipefail -c "
[ -d .west ] || west init -l zephyr
west update -n hal_stm32 cmsis cmsis_6 mcuboot mbedtls tinycrypt zcbor > /dev/null 2>&1 || west update -n hal_stm32 cmsis cmsis_6 mcuboot mbedtls zcbor
pip install -q imgtool cryptography cbor2 >/dev/null 2>&1 || true
west build -p always --sysbuild -b arduino_uno_q -d build app
" > $O/build.log 2>&1 || { tail -40 $O/build.log; exit 1; }
cp $S/build/mcuboot/zephyr/zephyr.bin $O/mcuboot.bin
cp $S/build/app/zephyr/zephyr.signed.bin $O/bridge.signed.bin
cp $S/build/app/zephyr/zephyr.elf $O/bridge.elf
echo "zephyr-bridge $ZSHA" > $O/sources.txt
grep -aq "$FP" $O/bridge.signed.bin || { echo "bridge lacks $FP" >&2; exit 1; }
cd $O && sha256sum mcuboot.bin bridge.signed.bin bridge.elf > SHA256SUMS && cat SHA256SUMS
