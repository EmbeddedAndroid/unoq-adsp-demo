#!/bin/sh
# zhex-corner.sh rails | switch KHZ N | bench RUNS | boot
#   rails:  LPI_CX/LPI_MX genpd state, PM2250 LDO8/LDO9 VSET, thermal zones
#   switch: N x (clk KHZ, clk 19200) on /dev/ttyHEX0; counts the measured
#           clocks within 0.5 % of each target and the failed switches
#   bench:  bench RUNS on the DSP at the current clock
#   boot:   the boot-raise line of the current DSP run
# Output lines start with "corner:" and the DSP lines are quoted as is.
L=${ZHEX_LOG:-/run/zhex/console.log}
T=${ZHEX_TTY:-/dev/ttyHEX0}

mark() { wc -l < $L; }
since() { tail -n +$(($1 + 1)) $L; }

ldo() {
	# PMIC VSET registers hold the voltage in mV, little endian. Only the
	# SPMI PMIC regmaps (bus-sid): reading an MMIO regmap's registers file
	# can hit an unclocked block and abort the kernel.
	for d in /sys/kernel/debug/regmap/[0-9]-[0-9][0-9]; do
		r=$(grep -E "^$1:|^$2:" $d/registers 2>/dev/null | awk '{print $2}' | tr '\n' ' ')
		set -- $1 $2 $r
		[ $# = 4 ] && { echo $(( 0x$4 * 256 + 0x$3 )); return; }
	done
	echo unknown
}

case "$1" in
rails)
	grep -E '^(lpi_cx|lpi_mx) ' /sys/kernel/debug/pm_genpd/pm_genpd_summary |
		sed 's/^/corner: genpd /'
	echo "corner: LDO8 (LPI_CX) $(ldo 4740 4741) mV, LDO9 (LPI_MX) $(ldo 4840 4841) mV"
	for z in /sys/class/thermal/thermal_zone*; do
		printf '%s=%s ' "$(cat $z/type)" "$(cat $z/temp 2>/dev/null || echo ?)"
	done | sed 's/^/corner: temp mC /'
	echo
	;;
switch)
	k=$2 n=${3:-10} fail=0 i=0
	m=$(mark)
	while [ $i -lt $n ]; do
		echo "clk $k" > $T; sleep 2
		echo "clk 19200" > $T; sleep 2
		i=$((i + 1))
	done
	sleep 1
	since $m > /tmp/corner.$$
	# one reading per command: odd lines answer the raises, even the returns
	set -- $(sed -n 's/^.*clk: core \([0-9]*\) kHz.*$/\1/p' /tmp/corner.$$ |
		awk -v k=$k 'NR % 2 { if ($1 * 1000 >= k * 995 && $1 * 1000 <= k * 1005) up++; next }
			{ if ($1 >= 19100 && $1 <= 19300) xo++ } END { print up + 0, xo + 0, NR }')
	up=$1 xo=$2
	[ $3 = $((2 * n)) ] || echo "corner: $3 clock readings for $((2 * n)) commands"
	fail=$(grep -c 'failed' /tmp/corner.$$)
	grep -E 'failed|exception|fault' /tmp/corner.$$ | head -n 5
	grep 'clk: core' /tmp/corner.$$ | sed -n "1p;\$p"
	rm -f /tmp/corner.$$
	echo "corner: switch $k x$n: up $up/$n, back $xo/$n, failed $fail"
	;;
bench)
	m=$(mark)
	echo "bench ${2:-5}" > $T
	sleep $(( ${2:-5} / 2 + 4 ))
	since $m | grep -E 'bench:'
	;;
boot)
	grep 'zhex clk' $L | tail -n 1
	;;
*)
	echo "usage: $0 rails | switch KHZ N | bench RUNS | boot" >&2
	exit 1
	;;
esac
