#!/bin/sh
# zhex-mcu-flash.sh [--force]: program MCUboot and the signed bridge app
# into the STM32U585 through OpenOCD (linuxgpiod SWD from the QRB2210),
# verify both and reset into them. When the marker says this exact image is
# already in flash, only reset: the STM32 powers up with the board, before
# the devicetree's BOOT0 hog, so its first boot is in the ST ROM bootloader.
# Either way, halt once after the reset to check it left the ROM.
set -eu
Z=/usr/share/zhex OO=/opt/openocd
M=/var/lib/zhex/mcu.sha256
want=$(cat $Z/mcuboot.bin $Z/bridge.signed.bin | sha256sum | cut -d' ' -f1)
chip=""
for c in /sys/bus/gpio/devices/gpiochip*; do
	case "$(cat $c/of_node/compatible 2>/dev/null | tr '\0' ' ')" in *qcm2290-tlmm*) chip=${c##*gpiochip} ;; esac
done
[ -n "$chip" ] || { echo "zhex-mcu: TLMM gpiochip not found" >&2; exit 1; }
sed "s/-chip 1 /-chip $chip /" $Z/unoq-swd.cfg > /run/zhex-swd.cfg
oo() { $OO/bin/openocd -s $OO/share/openocd/scripts -f /run/zhex-swd.cfg -c init "$@" \
	-c "reset run" -c "sleep 300" -c halt -c "reg pc" -c resume -c shutdown 2>&1 | tee /run/zhex-mcu.log; }
if [ "${1:-}" != --force ] && [ -f $M ] && [ "$(cat $M)" = "$want" ]; then
	oo
	what="reset, image up to date $want"
else
	echo "zhex-mcu: flashing $(cat $Z/FINGERPRINT) via gpiochip$chip" > /dev/kmsg
	oo -c "reset halt" \
		-c "flash write_image erase $Z/mcuboot.bin 0x08000000 bin" \
		-c "verify_image $Z/mcuboot.bin 0x08000000 bin" \
		-c "flash write_image erase $Z/bridge.signed.bin 0x08010000 bin" \
		-c "verify_image $Z/bridge.signed.bin 0x08010000 bin"
	[ "$(grep -c '^verified' /run/zhex-mcu.log)" = 2 ] || { echo "zhex-mcu: flash verify failed" > /dev/kmsg; exit 1; }
	mkdir -p ${M%/*}; echo $want > $M
	what="flashed and verified $want"
fi
pc=$(sed -n 's/^pc (\/32): \(0x[0-9a-f]*\).*/\1/p' /run/zhex-mcu.log | tail -n 1)
case "$pc" in
0x08*) echo "zhex-mcu: $what; running from flash (pc $pc)" > /dev/kmsg ;;
*) echo "zhex-mcu: $what; not running from flash (pc ${pc:-unknown}), BOOT0 high?" > /dev/kmsg; exit 1 ;;
esac
