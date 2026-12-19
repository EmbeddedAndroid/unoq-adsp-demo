#!/bin/sh
# zhex-fx-check.sh: interactive effects on the demo image. With
# ZHEX_FX_OVERLAY=DIR it first swaps in DIR/mandel.mbn, DIR/zhex-relay and
# DIR/zhex-ei-watch (an image built before them) and restarts the demo;
# otherwise it checks the image as booted. Passes only on what the relay reads back: the DSP's
# control block state, the frame the DSP published (/run/zhex/status
# frame=) and the STM32's CRC echo of the frames it drew.
#   - boots into the attract loop, which cycles its effects; ramp test
#     frame exact; every effect selected from the Hexagon shell
#     (/dev/ttyHEX0) runs and animates
#   - shell errors and parameter-block requests out of range are rejected
#     and change nothing
#   - fx ei: each motion picked from the shell or from Linux is classified
#     on the DSP as itself, random and auto feed the model, the panel shows
#     the newest inference and the STM32 draws it, zhex-ei-watch reports the
#     A53 load, and the classifier stops when another effect is picked
#   - DSP restart through remoteproc comes back to the attract loop
tc() { lava-test-case "$1" --result "$2" ${3:+--measurement "$3" --units "$4"}; }
ok() { if [ "$@" ]; then echo pass; else echo fail; fi; }
v() { grep "^$1=" /run/zhex/status | cut -d= -f2-; }
cmd() { printf '%s\r' "$1" > /dev/ttyHEX0; sleep "${2:-1}"; }
# console text printed since mark, escape sequences and CRs removed
mark() { m=$(wc -c < /run/zhex/console.log); }
since() { tail -c +$((m + 1)) /run/zhex/console.log | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' | tr -d '\r'; }
settle() { sleep 2.2; }	# status is rewritten every second

afp=$(cat /usr/share/zhex/FINGERPRINT)
dir=""
for d in /sys/class/remoteproc/remoteproc*; do [ "$(cat $d/name)" = adsp ] && dir=$d; done
if [ -n "${ZHEX_FX_OVERLAY:-}" ]; then
	O=$ZHEX_FX_OVERLAY
	afp=$(cat $O/mandel.mbn.fp)
	systemctl stop zhex-demo.service
	echo "zhex-fx: $dir $(cat $dir/state), stopping"
	# images whose zhex-start raced the auto-boot hold two power references:
	# stop until the core is really off
	for i in 1 2 3; do
		[ "$(cat $dir/state)" = offline ] && break
		echo stop > $dir/state
		sleep 0.5
	done
	echo "zhex-fx: adsp $(cat $dir/state) after $i stop(s)"
	cp $O/mandel.mbn /lib/firmware/qcom/qcm2290/zhex-mandel.mbn
	cp $O/zhex-relay /usr/sbin/zhex-relay
	cp $O/zhex-ei-watch /usr/bin/zhex-ei-watch
	sha256sum /lib/firmware/qcom/qcm2290/zhex-mandel.mbn /usr/sbin/zhex-relay /usr/bin/zhex-ei-watch
	: > /run/zhex/console.log
	systemctl start zhex-demo.service
	# until the new DSP publishes frames (12 s for the 421 KB image in 731067)
	for i in $(seq 1 40); do
		[ "$(v dsp_fp)" = "$afp" ] && [ "$(v ctrl)" = dsp ] && break
		sleep 1
	done
	sleep 2
	dmesg | grep -E "remoteproc|zhex" | tail -n 6
fi
echo "zhex-fx: ADSP artifacts $afp"
cat /run/zhex/status
bad0=$(v fb_crc_mismatch)
tc zhex-fx-dsp-fingerprint $(ok "$(v dsp_fp)" = "$afp")
tc zhex-fx-ctrl-served $(ok "$(v ctrl)" = dsp)
# the attract loop shows one of its effects, never itself
in_auto() { case "$1" in text|fire|ripple|life|rain) return 0;; esac; return 1; }
fe=$(v frame_effect)
tc zhex-fx-default-auto $(ok "$(v fx_effect)" = auto -a -n "$fe" -a "$(in_auto "$fe" && echo y)" = y)
grep -a "zhex fx:" /run/zhex/console.log | head -n 5

echo "zhex-fx: --- shell"
mark; cmd "fx list"
since
tc zhex-fx-shell-list $(ok -n "$(since | grep '^\* auto')" -a -n "$(since | grep '^  spectrum')")

echo "zhex-fx: --- ramp test"
m0=$(v fb_crc_match)
mark; cmd "fx ramp" 3
since
want=01345689abdef01345689abdef01345689abdef01345689abdef02468ace0000002468ace0000002468ace0000002468ace00000
cat /run/zhex/status
tc zhex-fx-ramp-frame $(ok "$(v frame)" = $want -a "$(v frame_effect)" = ramp)
tc zhex-fx-ramp-mcu-drawn $(ok "$(v fb_crc_match)" -gt "${m0:-0}" -a "$(v fb_crc_mismatch)" = "$bad0") \
	"$(( $(v fb_crc_match) - ${m0:-0} ))" frames
echo "zhex-fx: ramp frame as drawn (host level per LED, STM32 shows v ? max(1, v>>1) : 0):"
v frame | sed 's/.\{13\}/&\n/g'

# effect NAME: select it from the shell, sample twice, report lit LEDs and timing
effect() {
	n=$1; shift
	mark; cmd "fx $n${1:+ $1}" 2
	settle
	f1=$(v frame); e1=$(v frame_effect); l1=$(v frame_lit)
	sleep 1.1
	f2=$(v frame); us=$(v last_compute_us)
	since | head -n 4
	echo "zhex-fx: $n lit $l1, compute $us us, frame $f2"
	tc zhex-fx-$n-selected $(ok "$e1" = $n -a "$(v fx_effect)" = $n)
	tc zhex-fx-$n-animates $(ok "$f1" != "$f2")
	tc zhex-fx-$n-compute $(ok "${us:-99999}" -lt 40000) "${us:-0}" us
}
effect rain
tc zhex-fx-rain-sparse $(ok "$l1" -lt 52) "$l1" leds
effect ripple
effect life
effect text '"HELLO UNO Q"'
since | grep -q 'fx: text' && tc zhex-fx-text-set pass || tc zhex-fx-text-set fail
effect expr '"sin(t-hypot(x-6,y-3.5))"'
effect fire
effect spectrum

echo "zhex-fx: --- Edge Impulse"
labels="idle snake updown wave"
m0=$(v fb_crc_match); bad1=$(v fb_crc_mismatch)
effect ei
# "zhex ei: #N input M[ (how)]: idle S snake S updown S wave S, anomaly A -> TOP, US us"
# a line may follow the shell prompt
res() { since | grep -o "zhex ei: #.*"; }
for w in $labels; do
	mark; cmd "fx ei $w" 5
	res
	n=$(res | grep -c ": #[0-9]* input $w:")
	good=$(res | grep -c ": #[0-9]* input $w: .* -> $w, ")
	tc zhex-fx-ei-$w $(ok "$n" -ge 2 -a $((good * 10)) -ge $((n * 8))) "$good" results
done
us=$(res | tail -n 1 | sed -n 's/.*, \([0-9]*\) us$/\1/p')
tc zhex-fx-ei-inference $(ok -n "$us") "${us:-0}" us
# the panel: the frame's bright bar is the top class of the inference it names
st=$(cat /run/zhex/status)
h=$(echo "$st" | sed -n 's/^frame_hint=//p'); fr=$(echo "$st" | sed -n 's/^frame=//p')
top=$(res | sed -n "s/^zhex ei: #$h input .* -> \([a-z]*\), [0-9]* us\$/\1/p")
bright=""; k=0
for l in $labels; do
	for y in 0 1 2 3 4 5 6 7; do
		[ "$(echo "$fr" | cut -c $((y * 13 + 7 + 2 * k)))" = f ] && { bright="$bright $l"; break; }
	done
	k=$((k + 1))
done
echo "zhex-fx: panel shows inference $h ($top), bright bar:$bright"
v frame | sed 's/.\{13\}/&\n/g' | tr '0123456789abcdef' '.12345#########'
tc zhex-fx-ei-panel $(ok "$(v frame_effect)" = ei -a "${h:-0}" -gt 0 -a -n "$top" -a "$bright" = " $top")
mark; cmd "fx ei random" 7
res
tc zhex-fx-ei-random $(ok "$(res | grep -c ' (random): ')" -ge 3)
mark; cmd "fx ei auto" 9
res
tc zhex-fx-ei-auto $(ok "$(res | grep ' (auto): ' | sed 's/.* input \([a-z]*\) .*/\1/' | sort -u | wc -l)" -ge 3)
mark; cmd "fx ei nope"
since
settle
tc zhex-fx-ei-bad-input $(ok -n "$(since | grep 'fx: ei input')" -a "$(v fx_ei)" = auto)
zhex-relay set effect=ei ei=nope; rc=$?
tc zhex-fx-ei-block-unknown $(ok $rc = 1)
mark; zhex-relay set effect=ei ei=updown; rc=$?
sleep 3
res
tc zhex-fx-ei-block-apply $(ok $rc = 0 -a "$(v fx_ei)" = updown -a -n "$(res | grep 'input updown: .* -> updown, ')")
zhex-ei-watch > /tmp/ei-watch.txt 2>&1 &
wp=$!
cmd "fx ei auto" 7
pkill -P $wp; kill $wp 2>/dev/null
cat /tmp/ei-watch.txt
busy=$(sed -n 's/.*| A53 busy \([0-9.]*\)%$/\1/p' /tmp/ei-watch.txt | sort -n | tail -n 1)
tc zhex-fx-ei-watch $(ok "$(grep -c '| A53 busy' /tmp/ei-watch.txt)" -ge 2) "${busy:-0}" percent
tc zhex-fx-ei-mcu-drawn $(ok "$(v fb_crc_match)" -gt "${m0:-0}" -a "$(v fb_crc_mismatch)" = "$bad1") \
	"$(( $(v fb_crc_match) - ${m0:-0} ))" frames
# an inference already running may still print
cmd "fx fire" 1; mark; sleep 5
tc zhex-fx-ei-stops $(ok "$(res | wc -l)" = 0 -a "$(v frame_effect)" = fire)

echo "zhex-fx: --- attract loop cycles"
cmd "fx auto"
settle
# the text pass lasts (6 x characters + 13) x 90 ms, up to 36 s
seen=""
for s in $(seq 1 45); do
	e=$(v frame_effect)
	in_auto "$e" || seen="$seen BAD:$e"
	case " $seen " in *" $e "*) ;; *) seen="$seen $e";; esac
	[ "$(echo $seen | wc -w)" -ge 2 ] && break
	sleep 1
done
grep -a "fx: auto:" /run/zhex/console.log | tail -n 3
echo "zhex-fx: auto showed$seen"
tc zhex-fx-auto-cycles $(ok "$(echo $seen | wc -w)" -ge 2 -a -z "$(echo "$seen" | grep BAD)") \
	"$(echo $seen | wc -w)" effects
cmd "fx status"
since

echo "zhex-fx: --- rejected input changes nothing"
e0=$(v fx_effect)
mark; cmd 'fx expr "sin("'
since
settle
tc zhex-fx-shell-bad-formula $(ok -n "$(since | grep 'unexpected end')" -a "$(v fx_effect)" = "$e0")
mark; cmd "fx speed 1000"; cmd "fx bright 0"; cmd "fx contrast x"
since
tc zhex-fx-shell-range $(ok "$(since | grep -c 'expected a number')" = 3 -a "$(v fx_speed)" = 100)

echo "zhex-fx: --- parameter block from Linux"
zhex-relay set effect=rain speed=200; rc=$?
settle
tc zhex-fx-block-apply $(ok $rc = 0 -a "$(v fx_effect)" = rain -a "$(v fx_speed)" = 200)
for kv in speed=1000 speed=9 bright=99 bright=0 contrast=16 'expr=(('; do
	zhex-relay set "$kv"; rc=$?
	t=$(echo "$kv" | tr -c 'a-z0-9\n' '_')
	tc zhex-fx-block-reject-$t $(ok $rc = 2)
done
zhex-relay set effect=nope; rc=$?
tc zhex-fx-block-unknown-effect $(ok $rc = 1)
settle
tc zhex-fx-block-unchanged $(ok "$(v fx_effect)" = rain -a "$(v fx_speed)" = 200 -a "$(v fx_bright)" = 15)
grep -a "request .* from Linux" /run/zhex/console.log | tail -n 9

echo "zhex-fx: --- Mandelbrot contrast over 30 s"
cmd "fx mandel"; cmd "fx speed 100"
full=0; minlit=104; maxlit=0
for s in $(seq 1 30); do
	l=$(v frame_lit); [ "$l" = 104 ] && full=$((full + 1))
	[ "$l" -lt $minlit ] && minlit=$l; [ "$l" -gt $maxlit ] && maxlit=$l
	sleep 1
done
echo "zhex-fx: mandel lit $minlit..$maxlit of 104, $full fully lit samples"
v frame | sed 's/.\{13\}/&\n/g'
tc zhex-fx-mandel-not-solid $(ok $full = 0) "$maxlit" leds

echo "zhex-fx: --- DSP restart"
cmd "fx rain"
echo stop > $dir/state; sleep 1
echo "zhex-fx: one stop: adsp $(cat $dir/state)"
tc zhex-fx-restart-one-stop $(ok "$(cat $dir/state)" = offline)
[ "$(cat $dir/state)" = offline ] || { echo stop > $dir/state; sleep 1; }
echo start > $dir/state; sleep 6
cat $dir/state
fe=$(v frame_effect)
tc zhex-fx-restart-auto $(ok "$(v fx_effect)" = auto -a -n "$fe" -a "$(in_auto "$fe" && echo y)" = y)
mark; cmd "fx list"
tc zhex-fx-restart-shell $(ok -n "$(since | grep '^\* auto')")

echo "zhex-fx: --- MCU over the whole run"
cat /run/zhex/status
tc zhex-fx-mcu-crc-mismatch $(ok "$(v fb_crc_mismatch)" = "$bad0") "$(( $(v fb_crc_mismatch) - bad0 ))" frames
tc zhex-fx-mcu-crc-match $(ok "$(v fb_crc_match)" -gt 1000) "$(v fb_crc_match)" frames
echo "zhex-fx: === CONSOLE hexagon (tail) ==="
sed 's/\x1b\[[0-9;]*[A-Za-z]//g' /run/zhex/console.log | tr -d '\r' | tail -n 40
