#!/bin/bash
# yocto-build.sh FP: build the demo image on the Yocto lease with the
# artifacts of build FP staged into the layer. Logs to ~/yocto/build-FP.log.
set -euo pipefail
FP=${1:?fp}
cd ~/demo
export DL_DIR=$HOME/yocto/dl SSTATE_DIR=$HOME/yocto/sstate
export KAS_WORK_DIR=$HOME/yocto/work
mkdir -p $KAS_WORK_DIR
sed -i -E "s/^    ZHEX_FP \??= .*/    ZHEX_FP = \"$FP\"/" kas/unoq-adsp-demo.yml
grep -q "^    ZHEX_FP = \"$FP\"\$" kas/unoq-adsp-demo.yml || { echo "ZHEX_FP not set to $FP" >&2; exit 1; }
sg docker -c "~/bin/kas-container build kas/unoq-adsp-demo.yml" > ~/yocto/build-$FP.log 2>&1
echo "build $FP done rc=$?" >> ~/yocto/build-$FP.log
