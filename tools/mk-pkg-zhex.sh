#!/bin/bash
# mk-pkg-zhex.sh BASE.tar.gz OUT.tar.gz FIRMWARE: on the lease, copy the open
# boot stack qcomflash package BASE with one change: the UKI's devicetree
# names FIRMWARE as the ADSP firmware, so remoteproc no longer boots the
# stock ADSP image at probe and the Zephyr image is the first firmware the
# ADSP and Linux's SMP2P state ever see. Every other byte of every
# partition image is unchanged (pe-sect.py same checks the UKI).
set -euo pipefail
BASE=$(readlink -f ${1:?base}); OUT=$(readlink -f ${2:?out}); FW=${3:?firmware}
W=$(mktemp -d); trap 'rm -rf $W' EXIT
H=$(dirname "$(readlink -f "$0")")
tar xzf $BASE -C $W
E=$W/openbootstack-uno-q/efi.bin
sudo docker run --rm -e QUPFW=${QUPFW:-} -v $W:/w -v $H:/t -w /w ubuntu:24.04 bash -euo pipefail -c "
apt-get update -qq >/dev/null && apt-get install -y -qq mtools device-tree-compiler python3 >/dev/null
E=openbootstack-uno-q/efi.bin
U=\$(mdir -i \$E -b -/ :: | grep -i 'uki.efi\$' | head -1); U=\${U#::}
mcopy -i \$E ::\$U uki.efi
python3 -I /t/pe-sect.py get uki.efi .dtb in.dtb
cp in.dtb out.dtb
fdtput -t s out.dtb /soc@0/remoteproc@ab00000 firmware-name $FW
fdtget out.dtb /soc@0/remoteproc@ab00000 firmware-name
if [ -n \"\${QUPFW:-}\" ]; then
	fdtput -t s out.dtb /soc@0/geniqup@4ac0000 firmware-name \$QUPFW
	fdtget out.dtb /soc@0/geniqup@4ac0000 firmware-name
fi
python3 -I /t/pe-sect.py put uki.efi .dtb out.dtb uki-new.efi
python3 -I /t/pe-sect.py same uki.efi uki-new.efi .dtb
for f in \$U /EFI/BOOT/bootaa64.efi; do mcopy -o -i \$E uki-new.efi ::\$f; done
rm -f uki.efi uki-new.efi in.dtb out.dtb
chmod -R a+rwX /w
"
tar czf $OUT -C $W openbootstack-uno-q
sha256sum $OUT
