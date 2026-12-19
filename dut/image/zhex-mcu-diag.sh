#!/bin/sh
# zhex-mcu-diag.sh: look at the STM32 bridge while the demo runs. Reads the
# bridge's proof globals over SWD twice without halting, then halts once to
# read PC/SP and resumes. Addresses from the UQADSP-261217-20 bridge.elf:
# 0x20000a18 g_rdy_level, a1c g_rx_crc_err, a20 g_cmds, a24 g_frames_drawn,
# a28 g_blocks, a2c g_state; 0x20000c38 g_fb_crc (u16).
Z=/usr/share/zhex OO=/opt/openocd
echo "zhex-mcu-diag: --- gpio (RDY 70, SWDIO 25, SWCLK 26, NRST 38)"
mount -t debugfs none /sys/kernel/debug 2>/dev/null
grep -E 'gpio(25|26|38|70)[^0-9]' /sys/kernel/debug/gpio
echo "zhex-mcu-diag: --- interrupts before"
grep -iE 'geni|spi|serial|4a8|4a9' /proc/interrupts
stty -F /dev/ttyHS1 -a 2>&1 | head -n 3
chip=""
for c in /sys/bus/gpio/devices/gpiochip*; do
	case "$(cat $c/of_node/compatible 2>/dev/null | tr '\0' ' ')" in *qcm2290-tlmm*) chip=${c##*gpiochip} ;; esac
done
sed "s/-chip 1 /-chip $chip /" $Z/unoq-swd.cfg > /run/zhex-diag.cfg
echo "zhex-mcu-diag: --- openocd"
$OO/bin/openocd -s $OO/share/openocd/scripts -f /run/zhex-diag.cfg -c init \
	-c "mdw 0x20000a18 6" -c "sleep 2000" -c "mdw 0x20000a18 6" -c "mdh 0x20000c38" \
	-c halt -c "reg pc" -c "reg sp" -c "reg xPSR" -c resume \
	-c "mdw 0x08010000 4" -c shutdown 2>&1
echo "zhex-mcu-diag: --- STM32 boot selection"
# FLASH_OPTR (nSWBOOT0 bit 26, nBOOT0 bit 27), NSBOOTADD0R/1R, vector table
# of MCUboot and the bridge image header, PH3 (BOOT0 pin) level via GPIOH IDR
# after enabling the GPIOH clock (RCC_AHB2ENR1 bit 7).
$OO/bin/openocd -s $OO/share/openocd/scripts -f /run/zhex-diag.cfg -c init -c halt \
	-c "mdw 0x40022040" -c "mdw 0x40022044 2" -c "mdw 0x08000000 2" -c "mdw 0x08010000 2" \
	-c "mmw 0x46020C8C 0x80 0" -c "mdw 0x42021C10" -c "mdw 0x42021C00" -c resume -c shutdown 2>&1 | grep -v '^Info\|^Licensed\|^For bug\|^\s*http\|^Open On'
echo "zhex-mcu-diag: --- TLMM outputs driven high and inputs with pull-up"
grep -E 'out high|pull up' /sys/kernel/debug/gpio | head -n 60
echo "zhex-mcu-diag: --- interrupts after"
grep -iE 'geni|spi|serial|4a8|4a9' /proc/interrupts
cat /run/zhex/status
