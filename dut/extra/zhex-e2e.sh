#!/bin/sh
# zhex-e2e.sh: end-to-end demo check on the open boot stack image in LAVA.
#  1. back up the STM32 flash (restored at the end), program MCUboot + the
#     bridge over SWD with OpenOCD, verify;
#  2. boot Zephyr (mandel) on the ADSP through remoteproc + OP-TEE PAS;
#  3. run zhex-relay for RUN_S seconds: DSP frames -> SPI -> STM32 -> LEDs;
#  4. pass only on MCU-side evidence: frames drawn by the STM32 whose
#     CRC-16 echoed over SPI equals the CRC of the DSP frame Linux sent,
#     plus both consoles (STM32 UART, Hexagon ring) carrying this build's
#     fingerprint.
D=${ZHEX_DIR:-/lava-ovl/zhex} RUN_S=${RUN_S:-30}
OO=$D/openocd MCU_TTY=${MCU_TTY:-/dev/ttyHS1}
tc() { lava-test-case "$1" --result "$2" ${3:+--measurement "$3" --units "$4"}; }
fp=$(cat $D/mandel.mbn.fp)
chip=""
for c in /sys/bus/gpio/devices/gpiochip*; do
	case "$(tr '\0' ' ' < $c/of_node/compatible 2>/dev/null)" in *qcm2290-tlmm*) chip=${c##*gpiochip} ;; esac
done
echo "zhex-e2e: fingerprint $fp, TLMM gpiochip$chip"
[ -n "$chip" ] && tc zhex-tlmm-found pass || { tc zhex-tlmm-found fail; exit 0; }
sed "s/-chip 1 /-chip $chip /" $D/unoq-swd.cfg > /tmp/swd.cfg
OCD="$OO/bin/openocd -s $OO/share/openocd/scripts -f /tmp/swd.cfg"
$OO/bin/openocd --version 2>&1 | head -1

# 1. back up, program, verify
$OCD -c init -c "reset halt" -c "flash read_bank 0 /tmp/mcu-backup.bin" -c "reset run" -c shutdown > /tmp/oo-backup.log 2>&1
rc=$?; tail -3 /tmp/oo-backup.log
[ $rc = 0 ] && [ -s /tmp/mcu-backup.bin ] && tc zhex-mcu-backup pass "$(stat -c %s /tmp/mcu-backup.bin)" bytes || tc zhex-mcu-backup fail
sha256sum /tmp/mcu-backup.bin
$OCD -c init -c "reset halt" \
	-c "flash write_image erase $D/mcuboot.bin 0x08000000 bin" \
	-c "verify_image $D/mcuboot.bin 0x08000000 bin" \
	-c "flash write_image erase $D/bridge.signed.bin 0x08010000 bin" \
	-c "verify_image $D/bridge.signed.bin 0x08010000 bin" \
	-c "reset run" -c shutdown > /tmp/oo-flash.log 2>&1
rc=$?; grep -E "verified|wrote|Error|error" /tmp/oo-flash.log | head -8
[ $rc = 0 ] && tc zhex-mcu-flash-verify pass || tc zhex-mcu-flash-verify fail

# STM32 console capture from its UART to Linux. The open boot stack does
# not load QUP SE firmware; the DT names it and Linux loads it at open.
[ -f $D/qupv3fw.elf ] && install -D -m 0644 $D/qupv3fw.elf /lib/firmware/qcom/qcm2290/zhex-qupv3fw.elf
ls -l /dev/ttyHS* /dev/ttyMSM* 2>&1
stty -F $MCU_TTY 115200 raw -echo 2>/dev/null
cat $MCU_TTY > /tmp/mcu-console.log 2>&1 &
catpid=$!
# reset so the console capture sees the boot banner
$OCD -c init -c "reset run" -c shutdown > /dev/null 2>&1

# 2. ADSP
dir=""; for d in /sys/class/remoteproc/remoteproc*; do [ "$(cat $d/name 2>/dev/null)" = adsp ] && dir=$d; done
[ -n "$dir" ] && tc zhex-adsp-found pass || { tc zhex-adsp-found fail; kill $catpid; exit 0; }
stock=$(cat $dir/firmware)
mkdir -p /lib/firmware/zhex; cp $D/mandel.mbn /lib/firmware/zhex/
[ "$(cat $dir/state)" = running ] && echo stop > $dir/state
sleep 1
$D/memdump -z 0x53400000 0x200000
echo zhex/mandel.mbn > $dir/firmware
t0=$(cut -d' ' -f1 /proc/uptime)
echo start > $dir/state; rc=$?
echo "zhex-e2e: adsp start rc $rc state $(cat $dir/state)"
[ $rc = 0 ] && [ "$(cat $dir/state)" = running ] && tc zhex-adsp-running pass || tc zhex-adsp-running fail
sleep 2; echo "zhex-e2e: uptime $(cut -d' ' -f1 /proc/uptime) after start"
dmesg | sed -n '/Booting fw image zhex/,$p' | head -40
echo "zhex-e2e: --- full Hexagon ring after start"
$D/memdump 0x53400000 0x100000 | tr -c '\11\12\15\40-\176' '.' | tr -s '.' | grep -v '^\.*$' | head -80

# diagnostics: the SPI link and the MCU UART (both QUP serial engines)
echo "zhex-e2e: --- diag spi/uart"
for n in spi@4a94000 serial@4a88000; do
	f=$(ls -d /sys/firmware/devicetree/base/soc@0/geniqup@4ac0000/$n 2>/dev/null)
	echo "$n status=$(cat $f/status 2>/dev/null | tr -d '\0') driver=$(readlink /sys/bus/platform/devices/${n#*@}.${n%@*}/driver 2>/dev/null)"
done
ls /sys/class/spi_master/ /sys/bus/spi/devices/ 2>&1
for d in /sys/bus/spi/devices/*; do [ -e "$d" ] && echo "$d $(cat $d/modalias) driver=$(readlink $d/driver)"; done
ls /dev/ttyHS* /dev/ttyMSM* /dev/spidev* 2>&1
lsmod 2>/dev/null | grep -iE "spi|geni|serial" ; ls /lib/modules/$(uname -r)/kernel/drivers/spi 2>&1 | head
dmesg | grep -iE "geni|qup|spi|ttyHS|4a94000|4a88000" | head -30

# 3. relay
$D/zhex-relay $RUN_S > /tmp/relay.log 2>&1 &
rpid=$!
sleep 3; head -c 2000 /dev/ttyHEX0 > /tmp/hex-tty.log 2>/dev/null &
wait $rpid
t1=$(cut -d' ' -f1 /proc/uptime)
cat /tmp/relay.log; cat /run/zhex/status
dmesg | grep "zhex-relay" | tail -5
v() { grep "^$1=" /run/zhex/status | cut -d= -f2; }
drawn=$(v mcu_frames_since_start); ok=$(v fb_crc_match); bad=$(v fb_crc_mismatch); sent=$(v sent); head=$(v dsp_head)
tc zhex-dsp-frames $([ "${head:-0}" -ge 100 ] && echo pass || echo fail) "${head:-0}" frames
tc zhex-spi-sent $([ "${sent:-0}" -ge 100 ] && echo pass || echo fail) "${sent:-0}" blocks
tc zhex-mcu-frames-drawn $([ "${drawn:-0}" -ge 100 ] && echo pass || echo fail) "${drawn:-0}" frames
tc zhex-mcu-crc-match $([ "${ok:-0}" -ge 100 ] && [ "${bad:-1}" = 0 ] && echo pass || echo fail) "${ok:-0}" frames
tc zhex-mcu-crc-mismatch $([ "${bad:-1}" = 0 ] && echo pass || echo fail) "${bad:-0}" frames
grep -q "first DSP frame on the LED matrix" /tmp/relay.log && tc zhex-first-frame pass || tc zhex-first-frame fail

# consoles
echo "zhex-e2e: --- Hexagon console (/run/zhex/console.log)"; tail -20 /run/zhex/console.log
grep -aq "$fp" /run/zhex/console.log && tc zhex-hexagon-console-fp pass || tc zhex-hexagon-console-fp fail
grep -aq "$fp" /tmp/hex-tty.log && tc zhex-hexagon-tty pass || tc zhex-hexagon-tty fail
kill $catpid 2>/dev/null
echo "zhex-e2e: --- STM32 console ($MCU_TTY)"; tr -c '\11\12\15\40-\176' '.' < /tmp/mcu-console.log | tail -20
grep -aq "$fp" /tmp/mcu-console.log && tc zhex-stm32-console-fp pass || tc zhex-stm32-console-fp fail

# stop: Zephyr acks the SMP2P stop request, so remoteproc must not log
# "timed out on wait" (the q6v5 5 s stop-ack timeout)
n0=$(dmesg | grep -c "timed out on wait")
s0=$(cut -d' ' -f1 /proc/uptime)
echo stop > $dir/state
s1=$(cut -d' ' -f1 /proc/uptime)
ms=$(awk "BEGIN{printf \"%d\", ($s1-$s0)*1000}")
echo "zhex-e2e: adsp stop took $ms ms, state $(cat $dir/state)"
dmesg | grep -E "remoteproc|q6v5|qcom_q6v5_pas|sysmon|smp2p|fatal|watchdog"
[ "$(dmesg | grep -c "timed out on wait")" = "$n0" ] && [ "$(cat $dir/state)" = offline ] && tc zhex-adsp-stop-ack pass "$ms" ms || tc zhex-adsp-stop-ack fail "$ms" ms

# restore
sleep 1; echo "$stock" > $dir/firmware; echo start > $dir/state
echo "zhex-e2e: adsp stock restored: $(cat $dir/state)"
if [ -s /tmp/mcu-backup.bin ]; then
	$OCD -c init -c "reset halt" -c "flash write_image erase /tmp/mcu-backup.bin 0x08000000 bin" \
		-c "verify_image /tmp/mcu-backup.bin 0x08000000 bin" -c "reset run" -c shutdown > /tmp/oo-restore.log 2>&1
	[ $? = 0 ] && tc zhex-mcu-restored pass || { tc zhex-mcu-restored fail; tail -5 /tmp/oo-restore.log; }
fi
