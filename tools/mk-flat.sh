#!/bin/bash
# mk-flat.sh BASE.qcomflash.tar.gz YOCTO.qcomflash.tar.gz OUTDIR NAME: the demo's
# flat qdl image. Boot side (every partition image except efi and rootfs)
# from BASE, the LAVA-proven open boot stack package; efi.bin (systemd-boot
# + UKI with the zhex devicetree) and rootfs.img from the Yocto build. BASE's
# GPT and rawprogram are kept (the Yocto package carries the stock ABL chain
# and its own layout); the two filesystem images are position independent
# (root=PARTLABEL=rootfs), so only the partition sizes must agree.
# Writes OUTDIR/NAME/ (flat dir), OUTDIR/NAME.tar.gz and its .sha256.
set -euo pipefail
BASE=$(readlink -f ${1:?base}); Y=$(readlink -f ${2:?yocto}); OUT=$(readlink -f ${3:?outdir}); N=${4:?name}
W=$(mktemp -d); trap 'rm -rf $W' EXIT
mkdir -p $W/b $W/y $OUT
tar xzf $BASE -C $W/b; tar xzf $Y -C $W/y
B=$(ls -d $W/b/*/ | head -1); YD=$(dirname $(find $W/y -name rawprogram0.xml | head -1))
part() { grep -o "<program [^>]*label=\"$2\"[^>]*>" $1/rawprogram0.xml | grep -o 'num_partition_sectors="[0-9]*"\|start_sector="[0-9]*"\|filename="[^"]*"' | tr '\n' ' '; }
for p in efi rootfs; do
	a=$(part $B $p); b=$(part $YD $p)
	echo "$p base: $a"; echo "$p yocto: $b"
	na=$(echo "$a" | grep -o 'num_partition_sectors="[0-9]*"'); nb=$(echo "$b" | grep -o 'num_partition_sectors="[0-9]*"')
	[ "$na" = "$nb" ] || { echo "partition $p size differs" >&2; exit 1; }
done
for f in efi:efi.bin rootfs:rootfs.img; do
	sz=$(stat -c %s $YD/${f#*:}); n=$(part $B ${f%%:*} | grep -o 'num_partition_sectors="[0-9]*"' | grep -o '[0-9]*')
	echo "${f#*:} $sz bytes, partition $((n * 512))"
	[ "$n" = 0 ] || [ $sz -le $((n * 512)) ] || { echo "${f#*:} does not fit" >&2; exit 1; }  # 0: rest of the disk
done
rm -rf $OUT/$N; cp -a $B $OUT/$N
cp $YD/efi.bin $YD/rootfs.img $OUT/$N/
(cd $OUT/$N && rm -f SHA256SUMS && sha256sum $(ls | grep -v SHA256SUMS) > SHA256SUMS)
tar czf $OUT/$N.tar.gz -C $OUT $N
(cd $OUT && sha256sum $N.tar.gz > $N.tar.gz.sha256 && cat $N.tar.gz.sha256)
