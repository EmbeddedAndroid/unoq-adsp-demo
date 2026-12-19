#!/bin/sh
# zhex-uart-diag.sh: STM32 LPUART1 <-> QRB2210 uart2 (ttyHS1). Per the
# UNO Q schematic MCU PG7 TX -> GPIO_80, GPIO_71 -> PG8 RX, CTS/RTS on
# GPIO_6/7. Checks the TLMM mux and level of those pins, then Linux TX:
# write "U" bytes on ttyHS1 and read LPUART1 ISR/RDR with the STM32
# halted (running-core SWD reads come back corrupt over linuxgpiod).
OO=/opt/openocd
d=$(ls -d /sys/kernel/debug/pinctrl/*500000* 2>/dev/null | head -n 1)
grep -E '^pin (6|7|71|80) ' $d/pinmux-pins
grep -E 'gpio(6|7|71|80) ' /sys/kernel/debug/gpio $d/pinconf-pins 2>/dev/null
stty -F /dev/ttyHS1 115200 raw -echo -crtscts; echo "stty rc $?"
exec 3<>/dev/ttyHS1
grep -E '^pin (6|7|71|80) ' $d/pinmux-pins
oo() { $OO/bin/openocd -s $OO/share/openocd/scripts -f /run/zhex-swd.cfg -c init -c halt "$@" -c resume -c shutdown 2>&1 | grep -E '^0x|rror'; }
oo -c "mdw 0x4600241c" -c "mdw 0x46002424"
printf 'UUUU' >&3; sleep 1
oo -c "mdw 0x4600241c" -c "mdw 0x46002424"
printf 'Z' >&3; sleep 1
oo -c "mdw 0x4600241c" -c "mdw 0x46002424"
exec 3>&-
grep -E 'uart' /proc/interrupts
cat /proc/tty/driver/msm_serial_geni 2>/dev/null
for f in /sys/class/tty/ttyHS1/device/../*; do :; done
