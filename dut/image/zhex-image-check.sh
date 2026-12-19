#!/bin/sh
# zhex-image-check.sh: observe the demo image as it booted (the demo starts
# from systemd at boot; this script starts nothing). Passes only on:
#   - the image fingerprint on the kernel command line and in os-release
#   - zhex-mcu (OpenOCD flash/verify of the STM32) and zhex-demo active
#   - the relay's first-frame kmsg (boottime of the first DSP frame the MCU drew)
#   - MCU-side proof over SPI: frames drawn, CRC echo matching, no mismatch,
#     growing between two samples
#   - the three consoles: Linux kernel log, Hexagon ring (/dev/ttyHEX0) and
#     the STM32 UART (/dev/ttyHS1) carrying their build fingerprints; the
#     STM32 shell answering on ttyHS1, SE2 bytes received without
#     overruns, no DMA stream blocked by the SMMU
tc() { lava-test-case "$1" --result "$2" ${3:+--measurement "$3" --units "$4"}; }
ok() { if [ "$@" ]; then echo pass; else echo fail; fi; }
# busybox has no timeout(1)
capture() { cat "$1" > "$2" 2>&1 & p=$!; sleep "$3"; kill $p 2>/dev/null; }
fp=$(sed -n 's/.*zhex\.fp=\([^ ]*\).*/\1/p' /proc/cmdline)
ofp=$(sed -n 's/^ZHEX_FP="\{0,1\}\([^"]*\)"\{0,1\}$/\1/p' /etc/os-release)
afp=$(cat /usr/share/zhex/FINGERPRINT)
echo "zhex-image: image fingerprint cmdline=$fp os-release=$ofp, ADSP/STM32 artifacts $afp"
tc zhex-image-fingerprint $(ok "$fp" -a "$fp" = "$ofp")
uname -a

echo "zhex-image: --- services"
systemctl --no-pager -l status zhex-mcu.service zhex-demo.service 2>&1 | head -n 30
tc zhex-mcu-service $(ok "$(systemctl is-active zhex-mcu.service)" = active)
tc zhex-demo-service $(ok "$(systemctl is-active zhex-demo.service)" = active)
journalctl -b --no-pager -u zhex-mcu.service | tail -n 40
journalctl -b --no-pager -u zhex-demo.service | tail -n 30
ls -la /run/zhex /dev/ttyHEX0 /dev/spidev* /dev/ttyHS* 2>&1
echo "zhex-image: --- QUP SE diag"
zcat /proc/config.gz 2>/dev/null | grep -E 'DEVMEM|SPI_GENI|SERIAL_QCOM_GENI|SPI_SPIDEV|QCOM_GENI_SE'
# SE_HW_PARAM_2 (+0xe2c) and GENI_FW_REVISION_RO (+0x68): debug UART 4a90000 is
# clocked and loaded by the boot firmware, the SPI/UART SEs are not
rd() { /zhex/memdump $1 4 2>/dev/null | od -x | head -n 1 | awk '{print $3 $2}'; }
for b in 4a90 4a94 4a88 4a8c 4a80; do echo "SE 0x${b}000 PARAM_2 $(rd 0x${b}e2c) FWREV $(rd 0x${b}068) DMA_GENERAL_CFG $(rd 0x${b}e30)"; done

echo "zhex-image: --- boot to first frame"
dmesg | grep -E "zhex|remoteproc|qcom_q6v5_pas|geni|spi" | head -n 40
ff=$(dmesg | sed -n 's/.*first DSP frame on the LED matrix.*boottime \([0-9]*\) ms.*/\1/p' | head -n 1)
tc zhex-first-frame $(ok -n "$ff") "${ff:-0}" ms
systemd-analyze 2>/dev/null | head -n 2

echo "zhex-image: --- MCU proof over SPI"
v() { grep "^$1=" /run/zhex/status | cut -d= -f2; }
cat /run/zhex/status
d0=$(v mcu_frames_since_start); m0=$(v fb_crc_match)
sleep 20
cat /run/zhex/status
d1=$(v mcu_frames_since_start); m1=$(v fb_crc_match); bad=$(v fb_crc_mismatch)
tc zhex-mcu-frames-drawn $(ok "${d1:-0}" -ge 100) "${d1:-0}" frames
tc zhex-mcu-frames-growing $(ok "${d1:-0}" -gt "${d0:-0}") "$(( ${d1:-0} - ${d0:-0} ))" frames
tc zhex-mcu-crc-match $(ok "${m1:-0}" -ge 100) "${m1:-0}" frames
tc zhex-mcu-crc-mismatch $(ok "${bad:-1}" = 0) "${bad:-0}" frames
tc zhex-dsp-fingerprint $(ok "$(v dsp_fp)" = "$afp")

echo "zhex-image: --- consoles"
# STM32: physical UART to ttyHS1; it logs every 500 frames (~20 s)
echo "zhex-image: --- ttyHS1"
ls -l /dev/ttyHS1; cat /sys/class/tty/ttyHS1/dev; readlink /sys/class/tty/ttyHS1/device/driver
grep -i 'serial\|tty' /proc/devices | head -n 8
stty -F /dev/ttyHS1 115200 raw -echo; echo "stty rc $?"
# the shell answers on the same UART: proves the Linux -> MCU direction
(sleep 3; printf '\rkernel version\r' > /dev/ttyHS1) &
capture /dev/ttyHS1 /tmp/mcu.log 25
# RX DMA blocked by the SMMU shows as overruns with rx:0
se2=$(grep 4a88000 /proc/tty/driver/qcom_geni_uart); echo "$se2"
rx=$(echo "$se2" | sed -n 's/.* rx:\([0-9]*\).*/\1/p')
oe=$(echo "$se2" | sed -n 's/.* oe:\([0-9]*\).*/\1/p')
dmesg | grep "Blocked unknown Stream ID" | sed 's/.*Stream ID \(0x[0-9a-f]*\).*/\1/' | sort | uniq -c
sid=$(dmesg | grep -c "Blocked unknown Stream ID")
# Hexagon: virtual tty fed by the relay from the shared-memory ring
capture /dev/ttyHEX0 /tmp/hex.log 3
echo "zhex-image: === CONSOLE linux (physical debug UART ttyMSM0; kernel log) ==="
dmesg | grep -E "Booting Linux|Machine model|optee|remoteproc|zhex|geni|spi" | head -n 25
echo "zhex-image: === CONSOLE hexagon (virtual /dev/ttyHEX0) ==="
tr -c '\11\12\15\40-\176' '.' < /run/zhex/console.log | grep -v '^\.*$' | head -n 25
echo "zhex-image: === CONSOLE stm32 (physical UART LPUART1 -> /dev/ttyHS1) ==="
tr -c '\11\12\15\40-\176' '.' < /tmp/mcu.log | grep -v '^\.*$' | tail -n 15
echo "zhex-image: === END CONSOLES ==="
tc zhex-console-hexagon $(ok -n "$(grep -a "$afp" /run/zhex/console.log)")
tc zhex-console-hexagon-tty $(ok -s /tmp/hex.log)
tc zhex-console-stm32 $(ok -n "$(grep -a "frames " /tmp/mcu.log)")
tc zhex-console-stm32-shell $(ok -n "$(grep -a "Zephyr version" /tmp/mcu.log)")
tc zhex-console-stm32-rx $(ok "${rx:-0}" -gt 0) "${rx:-0}" bytes
tc zhex-console-stm32-overrun $(ok -n "$se2" -a "${oe:-0}" = 0) "${oe:-0}" errors
tc zhex-smmu-blocked-sid $(ok "$sid" = 0) "$sid" faults
cat /sys/class/remoteproc/remoteproc*/name /sys/class/remoteproc/remoteproc*/state 2>/dev/null
