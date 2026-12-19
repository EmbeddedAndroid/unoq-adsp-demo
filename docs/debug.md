# Loading and debugging the demo's two microcontroller-class cores

## STM32U585 (the LED matrix MCU): OpenOCD from Linux

The QRB2210 drives the STM32's SWD pins from TLMM GPIOs (SWCLK 26, SWDIO
25, NRST 38), so OpenOCD's `linuxgpiod` adapter runs on the board itself:

    /opt/openocd/bin/openocd -s /opt/openocd/share/openocd/scripts \
        -f /usr/share/zhex/unoq-swd.cfg -c init -c "reset halt" ...

- Load: `zhex-mcu-flash.sh` writes MCUboot at 0x08000000 and the signed
  bridge app at 0x08010000, verifies both, resets (`--force` reflashes).
- Debug: start OpenOCD with `-c init` only and attach
  `arm-zephyr-eabi-gdb bridge.elf -ex "target extended-remote <board>:3333"`.
  The bridge firmware keeps proof counters in globals (`g_frames_drawn`,
  `g_blocks`, `g_rx_crc_err`, `g_fb_crc`) that `mdw` reads without halting.
- OpenOCD is EmbeddedAndroid/openocd master, built static for aarch64 by
  docker/openocd-arm64.Dockerfile.

## Hexagon ADSP (Zephyr as an H2 guest): not OpenOCD

OpenOCD has no Hexagon target: upstream src/target has no hexagon or
qdsp6 file (checked 2026-12-17), and the fork's extra branch (eud/qcom)
adds an EUD SWD adapter and an aarch64 sysreg_read, no Hexagon. GDB has no Hexagon support either; LLDB does.

What debugs Zephyr on Hexagon in the open today:
1. QEMU (qemu-system-hexagon, shipped with the Hexagon LLVM toolchain)
   plus LLDB over the GDB remote protocol: `-s -S`, then
   `lldb zephyr.elf; gdb-remote 1234` (Zephyr's qemu_hexagon board doc).
   Same Zephyr sources and toolchain; a qemu_hexagon build, not the
   silicon image (different memory map).
2. On silicon: the console ring (/dev/ttyHEX0), Zephyr's fatal-error
   dump (CONFIG_EXCEPTION_DEBUG prints the register frame into the same
   ring), the H2 boot-VM breadcrumb, and remoteproc's crash handling
   (watchdog/fatal SMP2P -> recovery). H2 documents a guest single-step
   and a virtual debug serial channel (h2 docs/debug.txt) but ships no
   GDB remote stub; Zephyr's GDB stub has no Hexagon port.
3. JTAG to the Hexagon core needs the Qualcomm proprietary debugger; not
   used here.

## Consoles on the board

Log in on the debug UART (ttyMSM0, 115200) as root and run
`zhex-consoles`: a tmux session with the kernel log, the STM32 console
(/dev/ttyHS1) and the Hexagon console (/dev/ttyHEX0) side by side
(read only; `microcom /dev/ttyHEX0` or `microcom -s 115200 /dev/ttyHS1`
for a shell).
