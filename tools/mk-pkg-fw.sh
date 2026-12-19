#!/bin/bash
# mk-pkg-fw.sh BASE.tar.gz TZ.mbn FIP.elf OUT.tar.gz: the open boot stack
# qcomflash package BASE with tz.mbn (TF-A BL2, QTI-signed) and fip.elf
# (BL31 + OP-TEE + U-Boot) replaced; every other member byte-identical.
set -euo pipefail
BASE=$(readlink -f $1) TZ=$(readlink -f $2) FIP=$(readlink -f $3) OUT=$(readlink -f $4)
W=$(mktemp -d); trap 'rm -rf $W' EXIT
tar xzf $BASE -C $W
cp $TZ $W/openbootstack-uno-q/tz.mbn
cp $FIP $W/openbootstack-uno-q/fip.elf
tar czf $OUT -C $W openbootstack-uno-q
sha256sum $OUT
