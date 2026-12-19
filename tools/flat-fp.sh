#!/bin/bash
# flat-fp.sh get|check|set EFI.bin ROOTFS.img [FP | OLD NEW]: on the lease,
# the image fingerprint of a flat set as the board reads it back: zhex.fp=
# on the UKI command line in EFI.bin and ZHEX_FP in the rootfs os-release.
#   get          print both
#   check FP     fail unless both are FP
#   set OLD NEW  rewrite both from OLD to NEW in place (work on copies),
#                then check NEW; every byte of the UKI outside .cmdline is
#                checked unchanged, the os-release inode keeps its mode,
#                owner and single link, and the rootfs must pass e2fsck
# A flat set that reuses another build's efi.bin or rootfs gets its own
# fingerprint this way, so the board never reports the base build's.
set -euo pipefail
OP=${1:?get|check|set}; E=$(readlink -f ${2:?efi.bin}); R=$(readlink -f ${3:?rootfs.img})
RO=:ro
case $OP in
get) A=() ;;
check) A=("${4:?fp}") ;;
set) A=("${4:?old fp}" "${5:?new fp}"); RO= ;;
*) echo "unknown op $OP" >&2; exit 1 ;;
esac
for f in "${A[@]}"; do
	[[ $f =~ ^[A-Za-z0-9-]+$ ]] || { echo "bad fingerprint '$f'" >&2; exit 1; }
done
H=$(dirname "$(readlink -f "$0")")
sudo docker run --rm -v $(dirname $E):/e$RO -v $(dirname $R):/r$RO -v $H:/t:ro ubuntu:24.04 \
	bash /t/flat-fp-inner.sh $OP /e/$(basename $E) /r/$(basename $R) "${A[@]}"
