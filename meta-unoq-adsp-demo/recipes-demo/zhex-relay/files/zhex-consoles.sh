#!/bin/sh
# zhex-consoles: the three consoles of the demo side by side (tmux).
#   Linux   kernel log (the same text the debug UART carries)
#   STM32   its Zephyr console, physical UART MCU LPUART1 -> /dev/ttyHS1
#   Hexagon Zephyr console ring in shared memory, virtual tty /dev/ttyHEX0
S=zhex
MCU=${ZHEX_MCU_TTY:-/dev/ttyHS1}
stty -F $MCU 115200 raw -echo 2>/dev/null
tmux kill-session -t $S 2>/dev/null
tmux new-session -d -s $S -n consoles "echo '== Linux (kernel log) =='; dmesg -w"
tmux split-window -h -t $S "echo '== STM32 Zephyr ($MCU, physical UART) =='; cat $MCU"
tmux split-window -v -t $S "echo '== Hexagon ADSP Zephyr (/dev/ttyHEX0, shared memory) =='; cat /dev/ttyHEX0"
tmux select-layout -t $S even-horizontal
exec tmux attach -t $S
