#!/bin/sh
# Host test for dut/extra/zhex-corner.sh switch: a fake DSP answers clk
# commands through a FIFO; checks the counts for a clean corner and for
# one whose raises all fail.
set -eu
S=$(cd "$(dirname "$0")/../.." && pwd)/dut/extra/zhex-corner.sh
W=$(mktemp -d); P=; trap '[ -n "$P" ] && kill $P 2>/dev/null; rm -rf $W' EXIT
mkfifo $W/tty; : > $W/log
dsp() {
	while read c < $W/tty; do
		case "$c" in
		"clk 19200") if [ "$2" = stuck ] && [ ! -e $W/once ]; then : > $W/once
			echo "clk: set 19200 kHz from source 1 failed (-16)" >> $W/log
			echo "clk: core $(($1 - 2)) kHz (UPCYCLE)" >> $W/log
			else echo "clk: core 19200 kHz (UPCYCLE)" >> $W/log; fi ;;
		"clk $1") if [ "$2" != bad ]; then echo "clk: core $(($1 - 2)) kHz (UPCYCLE)" >> $W/log
			else echo "clk: set $1 kHz from source 1 failed (-5)" >> $W/log
			echo "clk: core 19200 kHz (UPCYCLE)" >> $W/log; fi ;;
		esac
	done
}
run() {
	: > $W/log; rm -f $W/once; dsp $1 $2 & P=$!
	ZHEX_LOG=$W/log ZHEX_TTY=$W/tty sh $S switch $1 2 | tail -n 1
	kill $P
}
r=$(run 729600 ok); echo "$r"
[ "$r" = "corner: switch 729600 x2: up 2/2, back 2/2, failed 0" ]
r=$(run 864000 bad); echo "$r"
[ "$r" = "corner: switch 864000 x2: up 0/2, back 2/2, failed 2" ]
r=$(run 998400 stuck); echo "$r"
[ "$r" = "corner: switch 998400 x2: up 2/2, back 1/2, failed 1" ]
echo PASS
