#!/bin/bash
# rootfs-stm32.sh ROOTFS.img STM32DIR FP: on the lease, replace the STM32
# MCUboot and bridge images in a built ext4 rootfs with those in STM32DIR
# (an artifacts out/<FP>/stm32 directory) and set /usr/share/zhex/FINGERPRINT
# (the name zhex-mcu logs when it flashes) to FP. zhex-mcu flashes them on
# the first boot: their sha256 differs from any marker. Edits ROOTFS in
# place; the kernel cmdline and os-release fingerprints are not changed.
set -euo pipefail
R=$(readlink -f ${1:?rootfs.img}); S=$(readlink -f ${2:?stm32 dir}); FP=${3:?fp}
H=$(dirname "$(readlink -f "$0")")
W=$(mktemp -d); trap 'rm -rf $W' EXIT
cp $S/mcuboot.bin $S/bridge.signed.bin $W/; echo $FP > $W/FINGERPRINT
sudo docker run --rm -v $(dirname $R):/r -v $W:/s ubuntu:24.04 bash -euo pipefail -c "
apt-get update -qq >/dev/null && apt-get install -y -qq e2fsprogs >/dev/null
R=/r/$(basename $R); Z=/usr/share/zhex
has() { debugfs -R \"stat \$1\" \$R 2>/dev/null | grep -q '^Inode:'; }
has / || { echo \"debugfs cannot read \$R\" >&2; exit 1; }
for f in mcuboot.bin bridge.signed.bin FINGERPRINT; do
	has \$Z/\$f || { echo \"no \$Z/\$f in the image\" >&2; exit 1; }
	debugfs -w -R \"rm \$Z/\$f\" \$R
	debugfs -w -R \"write /s/\$f \$Z/\$f\" \$R
	debugfs -w -R \"sif \$Z/\$f mode 0100644\" \$R
	debugfs -R \"dump \$Z/\$f /tmp/\$f\" \$R
	cmp /s/\$f /tmp/\$f
done
e2fsck -fn \$R
"
sha256sum $R
