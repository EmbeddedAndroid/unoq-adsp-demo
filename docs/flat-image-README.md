# UNO Q ADSP demo image @FP@

Arduino UNO Q (QRB2210 "Agatti" + STM32U585). Zephyr on the Hexagon ADSP
renders LED matrix effects (an attract loop of text, fire, ripple, Game
of Life and rain at boot; an Edge Impulse motion classifier, an FFT
spectrum, Mandelbrot and formula mode on request); Linux relays the
frames over SPI to the STM32, which draws them on the 13x8 LED matrix.
Everything starts at boot; nothing runs on the A53 cores except the
relay. The effects are chosen from the Zephyr shell
on /dev/ttyHEX0 or with `zhex-relay set` (docs/effects.md in the lane
tree, summary below).

- File: `unoq-adsp-demo-@FP@.tar.gz`, sha256 `@SHA@`
  (also in `unoq-adsp-demo-@FP@.tar.gz.sha256` and `SHA256SUMS`).
- Proven in LAVA: @LAVA@
- Fingerprints: image `@FP@` (kernel command line `zhex.fp=` and
  `ZHEX_FP` in /etc/os-release), ADSP and STM32 firmware `@AFP@`
  (/usr/share/zhex/FINGERPRINT, Hexagon console banner, STM32 banner),
  boot firmware `QCDFP-261217-2091` (TF-A BL2/BL31, OP-TEE and U-Boot
  banners on the debug UART).

## What is in it

| part | source |
|---|---|
| boot firmware | upstream TF-A integration 5d91605394ee, OP-TEE master 9db645118356, U-Boot main 2b2a68fd2c84 + 3 local patches (OP-TEE library on, OP-TEE reservation in the U-Boot DT, qcom_geni NULL fix) |
| Linux | linux-qcom-next 7.4-rc4 (40a0ee4d) from meta-qcom, + geni-se minicore fix (upstream 0a8d0f1df197), CONFIG_DEVMEM |
| rootfs | Yocto core-image-base: meta-qcom, meta-qcom-arduino (machine uno-q), meta-unoq-adsp-demo |
| ADSP | Zephyr (Hexagon v66) as an H2 hypervisor guest, loaded by remoteproc through the OP-TEE PAS (unsigned) |
| STM32 | MCUboot + signed Zephyr SPI bridge, programmed over SWD by OpenOCD running on the QRB2210 |

## Flash (Linux host, qdl)

1. Install qdl (https://github.com/linux-msm/qdl, or your distribution's
   package) and unpack:

       sha256sum -c unoq-adsp-demo-@FP@.tar.gz.sha256
       tar xzf unoq-adsp-demo-@FP@.tar.gz
       cd unoq-adsp-demo-@FP@ && sha256sum -c SHA256SUMS

2. Put the board in EDL the way Arduino's UNO Q image flashing guide
   describes; `lsusb` then shows `05c6:9008`. (In the lab, LAVA switches
   the board to EDL through its boot-mode controller.)
3. Flash the eMMC:

       qdl --storage emmc prog_firehose_ddr.elf rawprogram0.xml patch0.xml

4. Power-cycle the board out of EDL to boot.

This replaces every partition, including the boot firmware. To go back to
the stock Arduino image, flash Arduino's own flat image the same way.

## First boot: what to expect

- Debug UART (ttyMSM0, 115200): TF-A, OP-TEE and U-Boot
  banners carrying `QCDFP-261217-2091`, then Linux with
  `zhex.fp=@FP@` on the command line.
- About 8.3 s into the boot `zhex-mcu.service` programs the STM32 over SWD
  (first boot only, then whenever the bundled image changes; a marker in
  /var/lib/zhex/mcu.sha256 skips it) and resets it into flash; on later
  boots it only resets it. Kernel log:
  `zhex-mcu: flashed and verified <sha256>; running from flash (pc 0x08...)`.
  The STM32 BOOT0 line (QRB2210 gpio37) is held low by a gpio-hog in the
  demo devicetree; without it the MCU resets into ST's ROM bootloader.
- remoteproc boots `qcom/qcm2290/zhex-mandel.mbn` on the ADSP; the relay
  logs `zhex-relay: first DSP frame on the LED matrix: ... boottime N ms`
  once the STM32 echoes the CRC of a frame the DSP rendered: @FIRST@ on
  the first boot of this image, which includes flashing the STM32
  (@FIRSTREF@). On image UQADSP-261217-28, later boots only reset the
  STM32 and showed the first frame at 9.4 s (LAVA 729529).
  The LED matrix runs the attract loop from then on.
- Log in as root (no password) and run `zhex-consoles` for the three
  consoles side by side: kernel log, STM32 (physical UART to /dev/ttyHS1)
  and Hexagon Zephyr (virtual /dev/ttyHEX0, a ring in shared memory).
- `cat /run/zhex/status` shows the proof counters: frames sent, frames
  the STM32 drew, and the STM32's CRC of each frame buffer echoed back
  over SPI (`fb_crc_match`, `fb_crc_mismatch`).

## Effects

On /dev/ttyHEX0 (`microcom /dev/ttyHEX0`, busybox, Ctrl-X quits; Enter for
the `zhex:~$` prompt):
`fx list`, `fx auto` (boot default), `fx ei [idle|snake|updown|wave|random|auto]`,
`fx fire`, `fx spectrum`,
`fx mandel`, `fx text "HELLO"`, `fx expr "sin(t-hypot(x-6,y-3.5))"`,
`fx ramp`, `fx speed 10..400`, `fx bright 1..15`, `fx contrast 0..15`.
From Linux: `zhex-relay set effect=fire speed=150`. Out-of-range values
are refused and change nothing. `zhex-ei-watch` prints one line per Edge
Impulse inference (scores, DSP time) with the A53 load next to it; the
demo steps are in docs/effects.md.

## STM32 console and shell

`microcom -s 115200 /dev/ttyHS1` (Ctrl-X quits), then Enter for the
`stm32:~$` prompt: the Zephyr shell of the bridge firmware (`help`,
`kernel version`, `kernel uptime`, `device list`). The bridge logs a
`frames ... crc_err ...` line every 500 frames. The boot banner shows
when the MCU resets while the port is open (`kernel reboot cold`).
For a bare `cat /dev/ttyHS1`, run `stty -F /dev/ttyHS1 115200 raw -echo`
first: with echo on, the tty sends the MCU's output back to its shell.

The link is the MCU's LPUART1 to the QRB2210 uart2 (QUP SE2). Linux
runs its RX and TX on SE DMA, which on this boot stack masters with SMMU
stream 0xe0 (the upstream devicetree lists only 0xe3); the demo
devicetree lists both on the QUP wrapper, else the SMMU blocks the DMA
and every received byte ends as an overrun (`oe:` in
/proc/tty/driver/qcom_geni_uart).

## STM32 by hand (OpenOCD on the board)

    /usr/libexec/zhex/zhex-mcu-flash.sh --force     # flash + verify + reset
    /opt/openocd/bin/openocd -s /opt/openocd/share/openocd/scripts \
        -f /usr/share/zhex/unoq-swd.cfg -c init -c "reset halt" \
        -c "verify_image /usr/share/zhex/bridge.signed.bin 0x08010000 bin" \
        -c "reset run" -c shutdown                   # verify only

The OpenOCD config drives SWCLK/SWDIO/NRST from QRB2210 GPIOs 26/25/38
(linuxgpiod). Starting OpenOCD with `-c init` alone leaves a GDB server on
port 3333.

## Known limits

- Release candidate for a demo, not a product: root has no password, the
  ADSP image is unsigned (open OP-TEE PAS), and /dev/mem is enabled for
  the relay.
- The QUP serial engine firmware (`qcom/qcm2290/zhex-qupv3fw.elf`) is
  Qualcomm's QUPv3 image extracted from the board's stock firmware; it is
  needed because the open boot stack does not load the SPI/UART engines.
  SE2..SE5 are minicores: they take only the register configuration and
  the protocol revision from it, not a program.
- The modem and video firmware do not start: OP-TEE's PAS TA answers
  TEE_ERROR_NOT_SUPPORTED (0xffff000a) for pas_id 4 (modem) and 9, so
  remoteproc0 logs `Boot failed: -22`. The open PAS serves the ADSP only;
  the demo needs neither. Seen on images 28 and 39 (LAVA 729471, 729765,
  729928).
