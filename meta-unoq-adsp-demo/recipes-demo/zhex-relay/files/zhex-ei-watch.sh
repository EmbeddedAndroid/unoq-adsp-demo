#!/bin/sh
# zhex-ei-watch: one line per Edge Impulse inference on the ADSP, from the
# DSP console log, with the A53 load (all cores, /proc/stat) since the
# previous line. Pick the effect first: "fx ei" on /dev/ttyHEX0 or
# "zhex-relay set effect=ei". Ctrl-C quits.
log=${ZHEX_LOG:-/run/zhex/console.log}
stat=${ZHEX_STAT:-/proc/stat}
cr=$(printf '\r')

cpu() {
	read -r _ u n s i w q sq st _ < "$stat"
	echo $((u + n + s + i + w + q + sq + st)) $((i + w))
}

set -- $(cpu)
t0=$1 i0=$2
echo "zhex-ei-watch: inferences on the ADSP; A53 busy since the previous line"
tail -n 0 -F "$log" 2>/dev/null | while IFS= read -r l; do
	l=${l%"$cr"}
	# a line may follow the shell prompt
	case "$l" in *"zhex ei: #"*) l="zhex ei: ${l#*zhex ei: }" ;; *) continue ;; esac
	set -- $(cpu)
	dt=$(($1 - t0)) di=$(($2 - i0))
	t0=$1 i0=$2
	b=0
	[ "$dt" -gt 0 ] && b=$(((dt - di) * 1000 / dt))
	printf '%s | A53 busy %d.%d%%\n' "${l#zhex ei: }" $((b / 10)) $((b % 10))
done
