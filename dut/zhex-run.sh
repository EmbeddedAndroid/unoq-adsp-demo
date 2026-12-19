#!/bin/sh
# zhex-run.sh IMAGES...: run Zephyr/H2 images on the Agatti ADSP (UNO Q)
# through Linux remoteproc and the OP-TEE PAS (adapted from
# zephyr-hexagon-hw's Monaco CDSP runner). For each image: stop the CDSP,
# zero the RAM log and breadcrumb regions and check they read back clean
# (negative control), point remoteproc at zhex/<image>.mbn and start it.
# The images never raise the smp2p ready bit, so start times out after
# ~5 s and the PAS stops the core; then the regions are read back. A case
# passes only on DSP-written evidence carrying this build's fingerprint.
#   bc0     stage-0 breadcrumb (no H2): fingerprint, REV, cfg_table
#   hello   H2 + apps/hexhw + SMP2P ready: hello, timer heartbeat
#   mandel  H2 + apps/mandel + SMP2P ready: frames in the shared ring
# Restores the stock firmware last.
D=${ZHEX_DIR:-/lava-ovl/zhex} RP=adsp
RL=0x53400000 RLSZ=0x100000 FR=0x53500000 H2BC=0x53580000 BC=0x53590000
MD=$D/memdump
tc() { lava-test-case "$1" --result "$2" ${3:+--measurement "$3" --units "$4"}; }
dir=""; for d in /sys/class/remoteproc/remoteproc*; do [ "$(cat $d/name)" = $RP ] && dir=$d; done
echo "zhex: probe"; uname -a
for d in /sys/class/remoteproc/remoteproc*; do echo "$d $(cat $d/name) $(cat $d/state) $(cat $d/firmware)"; done
zcat /proc/config.gz 2>/dev/null | grep -E "^CONFIG_(STRICT_DEVMEM|IO_STRICT_DEVMEM|DEVMEM|QCOM_Q6V5_PAS)=" || echo "no /proc/config.gz"
[ -n "$dir" ] || { tc zhex-adsp-found fail; exit 0; }
tc zhex-adsp-found pass
stock=$(cat $dir/firmware); f=/lib/firmware/$stock
# fresh-boot package: the DT names the Zephyr image, the stock one never ran
[ -f "$f" ] || { echo "zhex: $stock not on the rootfs (fresh-boot package), state $(cat $dir/state)"; stock=qcom/qcm2290/adsp.mbn; f=/lib/firmware/$stock; }
echo "zhex: stock $stock e_machine, e_flags:"; dd if=$f bs=4 skip=4 count=1 2>/dev/null | od -An -tx2; dd if=$f bs=4 skip=9 count=1 2>/dev/null | od -An -tx4
chmod +x $MD; mkdir -p /lib/firmware/zhex
stopdsp() { [ "$(cat $dir/state)" = running ] && echo stop > $dir/state; i=0; while [ "$(cat $dir/state)" != offline ] && [ $i -lt 20 ]; do sleep 1; i=$((i+1)); done; }
show() { # addr len label
	$MD $1 $2 > /tmp/zd.bin || return
	echo "zhex: --- $3 @ $1 (first words)"; od -An -tx4 -N 192 /tmp/zd.bin
	echo "zhex: --- $3 text"; tr -c '\11\12\15\40-\176' '.' < /tmp/zd.bin | tr -s '.' | grep -v '^\.*$' | head -${4:-60}
}
for img in "$@"; do
	fp=$(cat $D/$img.mbn.fp); cp $D/$img.mbn /lib/firmware/zhex/
	echo "zhex: ===== $img fingerprint $fp"
	stopdsp
	$MD -z $RL $RLSZ; $MD -z $H2BC 0x1000; $MD -z $BC 0x1000
	pre=0; for r in "$RL $RLSZ" "$H2BC 0x1000" "$BC 0x1000"; do
		[ -z "$($MD $r | tr -d '\000')" ] || pre=1; done
	[ $pre = 0 ] && tc zhex-$img-cleared pass || tc zhex-$img-cleared fail
	echo zhex/$img.mbn > $dir/firmware
	case $img in hello|mandel) echo "zhex: irqs before"; grep -iE "smp2p|q6v5|adsp|glink" /proc/interrupts ;; esac
	T=/sys/kernel/tracing; [ -d $T/events ] || mount -t tracefs nodev $T 2>/dev/null
	[ -d $T/events/smp2p ] && { echo > $T/trace; echo 1 > $T/events/smp2p/enable; }
	mark="zhex-$img-$(date +%s)"; echo "$mark" > /dev/kmsg
	a=$(cut -d' ' -f1 /proc/uptime | tr -d .)
	# Linux's view of our SMP2P item 2.5 s into the start window
	( sleep 2.5; $MD 0x461cf198 0x60 > /tmp/smp2p-mid.bin ) &
	# diagnostic: hello only, pend GIC SPI 279 (INTID 311) from Linux at
	# +3 s, after the DSP wrote ready, to split DSP doorbell vs Linux path
	# DDR view of slave-kernel every 5 ms through the start window
	$MD -s 0x461cf1e4 1200 5000 > /tmp/smp2p-samples.txt &
	awk '{print $1}' /proc/uptime > /tmp/zhex-t0
	echo start > $dir/state; rc=$?
	b=$(cut -d' ' -f1 /proc/uptime | tr -d .)
	st=$(cat $dir/state)
	echo "zhex: $img start rc $rc state $st after $(( (b - a) * 10 )) ms"
	case $img in
	hello|mandel)
		# the image raised the SMP2P ready bit: start must succeed and the
		# core keep running until we stop it
		echo "zhex: irqs after"; grep -iE "smp2p|q6v5|adsp|glink" /proc/interrupts
		[ $rc = 0 ] && [ "$st" = running ] && tc zhex-$img-ready pass || tc zhex-$img-ready fail
		i=0; lim=${ZHEX_RUN_S:-20}
		while [ $i -lt $lim ] && [ "$(cat $dir/state)" = running ]; do
			$MD $RL $RLSZ | grep -aq "PROJECT EXECUTION" && break
			sleep 1; i=$((i+1))
		done
		echo "zhex: $img ran $i s more, state $(cat $dir/state)"
		;;
	esac
	dmesg | sed -n "/$mark/,\$p" | tail -12
	echo "zhex: --- smp2p item 443 from Linux at +2.5 s"; od -An -tx4 /tmp/smp2p-mid.bin 2>/dev/null | head -6
	echo "zhex: --- slave-kernel changes seen from Linux (monotonic s, value); start at $(cat /tmp/zhex-t0 2>/dev/null)"; cat /tmp/smp2p-samples.txt
	[ -d $T/events/smp2p ] && { echo "zhex: --- smp2p trace"; grep -v "^#" $T/trace | tail -20; echo 0 > $T/events/smp2p/enable; }
	stopdsp
	dmesg | sed -n "/$mark/,\$p" | tail -4
	$MD $RL $RLSZ > /tmp/rl.bin; $MD $H2BC 0x100 > /tmp/h2.bin; $MD $BC 0x100 > /tmp/bc.bin
	case $img in
	bc0)
		show $BC 0x100 stage0-breadcrumb
		grep -aq "$fp" /tmp/bc.bin && tc zhex-bc0-fingerprint pass || tc zhex-bc0-fingerprint fail
		;;
	*)
		show $H2BC 0x100 h2-bootvm-breadcrumb 4
		grep -aq "$fp" /tmp/h2.bin && tc zhex-$img-h2-fingerprint pass || tc zhex-$img-h2-fingerprint fail
		show $RL 0x100000 zephyr-ramlog 400
		grep -aq "$fp" /tmp/rl.bin && tc zhex-$img-fingerprint pass || tc zhex-$img-fingerprint fail
		grep -aq "Booting Zephyr OS" /tmp/rl.bin && tc zhex-$img-boot pass || tc zhex-$img-boot fail
		;;
	esac
	case $img in
	hello*)
		hb=$(od -An -tu4 -j12 -N4 /tmp/rl.bin | tr -d ' ')
		min=30
		[ "${hb:-0}" -ge $min ] 2>/dev/null && tc zhex-$img-timer pass "$hb" beats || tc zhex-$img-timer fail "${hb:-0}" beats
		;;
	mandel)
		$MD $FR 0x2000 > /tmp/fr.bin
		echo "zhex: --- frame ring header"; od -An -tx4 -N 96 /tmp/fr.bin
		head=$(od -An -tu4 -j20 -N4 /tmp/fr.bin | tr -d ' ')
		[ "${head:-0}" -ge 100 ] 2>/dev/null && tc zhex-mandel-frames pass "$head" frames || tc zhex-mandel-frames fail "${head:-0}" frames
		grep -aq "$fp" /tmp/fr.bin && tc zhex-mandel-frame-fingerprint pass || tc zhex-mandel-frame-fingerprint fail
		;;
	sync*)
		n=$(grep -ac "thread_b: Hello World" /tmp/rl.bin)
		[ "$n" -ge 2 ] && tc zhex-$img-alternation pass "$n" lines || tc zhex-$img-alternation fail "$n" lines
		cpus=$(grep -ao "Hello World from cpu [0-9]" /tmp/rl.bin | sort -u | tr '\n' ' ')
		echo "zhex: $img cpus seen: $cpus"
		;;
	kt-*)
		echo "zhex: --- $img ztest summary"
		tr -c '\11\12\15\40-\176' '.' < /tmp/rl.bin | sed -n '/TESTSUITE SUMMARY START/,/PROJECT EXECUTION/p' | grep -vE '^ - (PASS|SKIP) '
		if grep -aq "PROJECT EXECUTION SUCCESSFUL" /tmp/rl.bin; then tc zhex-$img-ztest pass
		elif grep -aq "PROJECT EXECUTION FAILED" /tmp/rl.bin; then tc zhex-$img-ztest fail
		else tc zhex-$img-ztest fail; echo "zhex: $img no ztest summary within the start window"; fi
		;;
	esac
done
echo "zhex: restore stock $stock"
echo "$stock" > $dir/firmware; echo start > $dir/state
sleep 2; s=$(cat $dir/state); echo "zhex: stock state $s"
grep -E "smp2p-adsp" /proc/interrupts
[ "$s" = running ] && tc zhex-stock-restored pass || tc zhex-stock-restored fail
