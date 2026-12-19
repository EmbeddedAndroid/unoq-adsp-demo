#!/bin/bash
# stage-layer.sh FP [WORK]: on the build lease, copy the artifacts of build
# FP (ADSP mandel.mbn, STM32 mcuboot + bridge, static OpenOCD) into the
# demo layer's zhex-firmware/files (gitignored) and the relay sources into
# zhex-relay/files, so the Yocto image carries exactly that build.
set -euo pipefail
FP=${1:?fp}; W=${2:-$HOME/work}
F=$W/meta-unoq-adsp-demo/recipes-demo/zhex-firmware/files
R=$W/meta-unoq-adsp-demo/recipes-demo/zhex-relay/files
mkdir -p $F
cp $W/out/$FP/mandel.mbn $F/
cp $W/out/$FP/stm32/mcuboot.bin $W/out/$FP/stm32/bridge.signed.bin $F/
tar cf $F/openocd.tar -C $W/out/openocd openocd
cp $W/stm32/unoq-swd.cfg $F/
echo $FP > $F/FINGERPRINT
cp $W/relay/zhex-relay.c $W/shared/zhex_shm.h $R/
(cd $F && sha256sum mandel.mbn mcuboot.bin bridge.signed.bin openocd.tar unoq-swd.cfg)
