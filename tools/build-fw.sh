#!/bin/bash
# build-fw.sh <tag>: build the UNO Q boot firmware (TF-A BL2/BL31, OP-TEE,
# U-Boot) from the pristine upstream trees in fw-src (TF-A integration,
# OP-TEE master, U-Boot main plus patches/fw/u-boot) in the fwbuild
# container (tools/docker/fwbuild.Dockerfile). U-Boot selects the UNO Q
# devicetree with a config option (upstream has no arduino-uno-q.config
# fragment). Output fw/out/<FP>/; prints the out dir.
#
# Settings (environment, or local.env at the top of the tree):
#   FW_WORK, FW_SRC     output and source roots (default fw, fw-src)
#   TFA_WT, OPTEE_WT, UBOOT_WT  the three trees (default under FW_SRC)
#   FW_IMAGE            build container (default fwbuild:1, built if missing)
#   QTESTSIGN           qtestsign checkout (github.com/msm8916-mainline/qtestsign)
#   FW_FP_CMD           fingerprint allocator, called as
#                       CMD agatti OUTROOT TREES...; it creates OUTROOT/FP,
#                       writes OUTROOT/FP/meta.txt and prints FP (default:
#                       UQFW-<yymmdd>-<n> from FW_WORK/fp-counter)
#   SIGN_BL2            command run as ELF=bl2.elf SIGN_BL2 OUTDIR that
#                       writes OUTDIR/tz-qti.mbn (BL2 signed for the SoC);
#                       unset: no tz-qti.mbn
set -euo pipefail
TAG=${1:?usage: build-fw.sh <tag>}
D=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$D/local.env" ] && . "$D/local.env"
W=${FW_WORK:-$D/fw} R=${FW_SRC:-$D/fw-src}
mkdir -p $W/out
TT=${TFA_WT:-$R/tf-a} OT=${OPTEE_WT:-$R/optee_os} UT=${UBOOT_WT:-$R/u-boot-patched}
FW_IMAGE=${FW_IMAGE:-fwbuild:1}
QTESTSIGN=$(cd "${QTESTSIGN:?set QTESTSIGN to a qtestsign checkout}" && pwd)
for t in "$TT" "$OT" "$UT"; do
	[ -z "$(git -C "$t" status --porcelain --untracked-files=no)" ] || { echo "$t dirty" >&2; exit 1; }
done
for t in "$TT" "$OT" "$UT"; do [ -z "$(git -C "$t" status --porcelain)" ] || { echo "$t not pristine" >&2; exit 1; }; done
fp_alloc() {
	local n fp
	exec 9>>"$W/fp-counter.lock"
	flock 9
	n=$(cat "$W/fp-counter" 2>/dev/null || echo 0)
	[[ $n =~ ^[0-9]+$ ]] || { echo "$W/fp-counter is corrupt: refusing to reuse a fingerprint" >&2; exit 1; }
	n=$((n + 1)); echo $n > "$W/fp-counter"
	fp=UQFW-$(date -u +%y%m%d)-$n
	mkdir "$W/out/$fp"
	{ echo "fp $fp"; echo "soc agatti"; echo "date $(date -u +%FT%TZ)"
	  for t in "$TT" "$OT" "$UT"; do echo "tree $t $(git -C "$t" rev-parse --short=12 HEAD)"; done; } > "$W/out/$fp/meta.txt"
	echo $fp
}
if [ -n "${FW_FP_CMD:-}" ]; then
	FP=$(bash "$FW_FP_CMD" agatti "$W/out" "$TT" "$OT" "$UT")
else
	FP=$(fp_alloc)
fi
O=$W/out/$FP
echo "tag $TAG" >> "$O/meta.txt"
{
	echo "tfa $(git -C "$TT" rev-parse HEAD) $(git -C "$TT" remote get-url origin) $(git -C "$TT" rev-parse --abbrev-ref HEAD)"
	echo "optee_os $(git -C "$OT" rev-parse HEAD) $(git -C "$OT" remote get-url origin) $(git -C "$OT" rev-parse --abbrev-ref HEAD)"
	echo "u-boot $(git -C "$UT" rev-parse HEAD) $(git -C "$UT" remote get-url origin) $(git -C "$UT" rev-parse --abbrev-ref HEAD)"
	echo "u-boot base $(git -C "$UT" rev-parse HEAD~$(ls $D/patches/fw/u-boot/*.patch | wc -l))"
	for p in $D/patches/fw/u-boot/*.patch; do echo "local patch u-boot: $(basename $p) (posted upstream, see Link: in the patch)"; done
	echo "local patches tf-a, optee_os: none"
	echo "optee: make PLATFORM=qcom-agatti CFG_ARM64_core=y CFG_TEE_CORE_LOG_LEVEL=2 TEE_IMPL_VERSION=<FP>"
	echo "u-boot: qcom_defconfig tfa-optee.config + CONFIG_DEFAULT_DEVICE_TREE=qcom/qrb2210-arduino-imola, LOCALVERSION=-<FP>"
	echo "tf-a: make PLAT=uno_q SPD=opteed BUILD_STRING=<FP> LOG_LEVEL=40 BL32=tee-raw.bin BL33=u-boot.bin bl2 fip"
} > "$O/sources.txt"
mkdir -p "$O/work"
TD=$TT OD=$OT UD=$UT OUT=$O
docker image inspect "$FW_IMAGE" > /dev/null 2>&1 ||
	docker build -q -t "$FW_IMAGE" -f "$D/tools/docker/fwbuild.Dockerfile" "$D/tools/docker" > /dev/null
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -v "$TT:$TT" -v "$OT:$OT" -v "$UT:$UT" \
	-v "$O:$O" -v "$QTESTSIGN:$QTESTSIGN:ro" "$FW_IMAGE" bash -euo pipefail -c "
export CROSS_COMPILE=aarch64-linux-gnu-
J=\$(nproc)
OB=$OUT/work/optee UB=$OUT/work/u-boot TB=$OUT/work/tfa
make -s -j\$J -C $OD O=\$OB PLATFORM=qcom-agatti \
	CROSS_COMPILE64=aarch64-linux-gnu- \
	CFG_ARM64_core=y CFG_TEE_CORE_LOG_LEVEL=2 TEE_IMPL_VERSION=$FP > $OUT/work/optee.log 2>&1 || { tail -30 $OUT/work/optee.log; exit 1; }
cp \$OB/core/tee-raw.bin \$OB/core/tee.elf $OUT/

make -s -C $UD O=\$UB qcom_defconfig tfa-optee.config
$UD/scripts/config --file \$UB/.config \
	--set-str DEFAULT_DEVICE_TREE qcom/qrb2210-arduino-imola \
	--set-str LOCALVERSION '-$FP' --disable LOCALVERSION_AUTO
make -s -C $UD O=\$UB olddefconfig
make -s -j\$J -C $UD O=\$UB > $OUT/work/uboot.log 2>&1 || { tail -30 $OUT/work/uboot.log; exit 1; }
cp \$UB/u-boot.bin $OUT/
cp \$UB/.config $OUT/u-boot.config

make -s -j\$J -C $TD PLAT=uno_q SPD=opteed BUILD_BASE=\$TB BUILD_STRING=$FP \
	LOG_LEVEL=\${TFA_LOG_LEVEL:-40} \
	BL32=$OUT/tee-raw.bin BL33=$OUT/u-boot.bin bl2 fip > $OUT/work/tfa.log 2>&1 || { tail -30 $OUT/work/tfa.log; exit 1; }
cp \$TB/uno_q/release/bl2/bl2.elf \$TB/uno_q/release/bl31/bl31.elf \
	\$TB/uno_q/release/fip.bin $OUT/
\${CROSS_COMPILE}size -A $OUT/bl2.elf > $OUT/bl2-size.txt

cd $OUT
\${CROSS_COMPILE}objcopy -I binary -B aarch64 -O elf64-littleaarch64 fip.bin fip.o
\${CROSS_COMPILE}ld fip.o -o fip-unsigned.elf -EL -T $TD/tools/qti/fip-elf.lds \
	--defsym=ELFENTRY=0x5f800000 -Ttext=0x5f800000
python3 $QTESTSIGN/qtestsign.py -v6 aboot -o fip.elf fip-unsigned.elf > /dev/null
rm -f fip.o fip-unsigned.elf
echo $FP > FP
for f in bl2.elf bl31.elf tee-raw.bin u-boot.bin fip.elf; do
	printf '%s: %s\n' \"\$f\" \"\$(grep -ac $FP \"\$f\")\"
done > fp-count.txt
"
for f in uboot optee tfa; do echo "$f warnings $(grep -c 'warning:' "$O/work/$f.log" || true)"; done >> "$O/sources.txt"
cat "$O/fp-count.txt"
for f in bl2.elf bl31.elf tee-raw.bin u-boot.bin; do
	grep -aq "$FP" "$O/$f" || { echo "$f lacks $FP" >&2; exit 1; }
done
n=$(grep -ac "$FP" "$O/fip.elf"); [ "$n" -ge 3 ] || { echo "fip.elf carries $FP $n times" >&2; exit 1; }
rm -rf "$O/work"
S=""
if [ -n "${SIGN_BL2:-}" ]; then
	for i in 1 2 3 4 5 6 7 8; do
		ELF=bl2.elf "$SIGN_BL2" "$O" > "$O/sign-run.log" 2>&1 && break
		sleep 40
	done
	grep -aq "$FP" "$O/tz-qti.mbn" || { echo "signing failed" >&2; exit 1; }
	S=tz-qti.mbn
else
	echo "SIGN_BL2 not set: no tz-qti.mbn" >&2
fi
(cd "$O" && sha256sum bl2.elf bl31.elf tee-raw.bin u-boot.bin fip.bin fip.elf $S > SHA256SUMS)
{ echo "--- sources.txt"; cat "$O/sources.txt"; cat "$O/fp-count.txt"; } >> "$O/meta.txt"
echo "$O"
