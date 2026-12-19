#!/bin/bash
# uki-dtfix.sh EFI.bin OLDFP NEWFP: on the lease, edit the UKI in an image's
# efi.bin in place: add the QUP DMA stream 0xe0 to geniqup@4ac0000 (what
# devicetree-zhex.bb does in a full build) and replace zhex.fp=OLDFP with
# NEWFP on the cmdline. Every byte outside the .dtb and .cmdline sections
# is checked unchanged. Edits EFI.bin in place (work on a copy); the
# rootfs os-release fingerprint is not changed.
set -euo pipefail
E=$(readlink -f ${1:?efi.bin}); OLD=${2:?old fp}; NEW=${3:?new fp}
[ ${#OLD} = ${#NEW} ] || { echo "fingerprints differ in length" >&2; exit 1; }
H=$(dirname "$(readlink -f "$0")")
sudo docker run --rm -v $(dirname $E):/w -v $H:/t -w /w ubuntu:24.04 bash -euo pipefail -c "
apt-get update -qq >/dev/null && apt-get install -y -qq mtools device-tree-compiler python3 >/dev/null
E=$(basename $E)
trap 'rm -f uki.efi mid.efi uki-new.efi in.dtb out.dtb in.cmd out.cmd' EXIT
U=\$(mdir -i \$E -b -/ :: | grep -i '^::/EFI/Linux/.*\\.efi\$')
[ \$(echo \"\$U\" | wc -l) = 1 ] || { echo \"want one UKI: \$U\" >&2; exit 1; }
U=\${U#::}; echo uki \$U
mcopy -o -i \$E ::\$U uki.efi
python3 -I /t/pe-sect.py get uki.efi .dtb in.dtb
python3 -I /t/pe-sect.py get uki.efi .cmdline in.cmd
grep -Eq '(^| )zhex[.]fp=$OLD( |\$)' in.cmd || { echo 'zhex.fp=$OLD not on the cmdline' >&2; exit 1; }
cp in.dtb out.dtb
smmu=\$(fdtget -t x out.dtb /soc@0/iommu@c600000 phandle)
[ \"\$(fdtget -t x out.dtb /soc@0/geniqup@4ac0000 iommus)\" = \"\$smmu e3 0\" ] || { echo 'QUP iommus not the upstream <smmu 0xe3 0>' >&2; exit 1; }
fdtput -t x out.dtb /soc@0/geniqup@4ac0000 iommus \$smmu e0 0 \$smmu e3 0
echo iommus \$(fdtget -t x out.dtb /soc@0/geniqup@4ac0000 iommus)
sed -E 's/(^| )zhex[.]fp=$OLD( |\$)/\\1zhex.fp=$NEW\\2/' in.cmd > out.cmd
grep -Eq '(^| )zhex[.]fp=$NEW( |\$)' out.cmd
cat out.cmd; echo
python3 -I /t/pe-sect.py put uki.efi .dtb out.dtb mid.efi
python3 -I /t/pe-sect.py put mid.efi .cmdline out.cmd uki-new.efi
python3 -I /t/pe-sect.py same uki.efi mid.efi .dtb
python3 -I /t/pe-sect.py same mid.efi uki-new.efi .cmdline
mcopy -o -i \$E uki-new.efi ::\$U
"
sha256sum $E
