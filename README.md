# Zephyr on the Hexagon ADSP of the Arduino UNO Q

The Arduino UNO Q pairs a Qualcomm QRB2210 ("Agatti": Cortex-A53 cores
and a Hexagon v66 ADSP) with an STM32U585 microcontroller that
drives a 13x8 LED matrix. In this demo the ADSP renders every frame:

- Zephyr runs as a guest of the H2 hypervisor on the ADSP, loaded by
  Linux remoteproc through the OP-TEE PAS (unsigned image, open boot
  stack: upstream TF-A, OP-TEE and U-Boot).
- Frames go into a ring in memory shared with Linux; the DSP console is a
  second ring next to it.
- zhex-relay on Linux sends the newest frame over SPI to the STM32 and
  checks the CRC of each frame the STM32 echoes back; it also exposes the
  DSP console as the pty /dev/ttyHEX0.
- Zephyr on the STM32U585 (zhex_bridge) draws the frames on the matrix.
  Linux programs it over SWD with OpenOCD running on the QRB2210.
- The board boots into an attract loop. The `fx` shell on /dev/ttyHEX0
  (or `zhex-relay set` from Linux) picks effects: an FFT spectrum,
  Mandelbrot, formula mode, scrolling text and `fx ei`, the Edge Impulse
  motion classifier running on the DSP.

LAVA proof of the image with the effects and Edge Impulse checks,
including the stock image restore:
https://lava.infra.foundries.io/scheduler/job/731269

## Layout

| path | what |
|---|---|
| zroot/ | Zephyr board `agatti_adsp` and SoC `qcm2290_adsp` (BOARD_ROOT/SOC_ROOT), apps `hexhw` (smoke test) and `mandel` (the demo: effects, fx shell, Edge Impulse) with a host unit test |
| stage0/ | stage-0 breadcrumb image (no H2) used to prove the PAS runs our code |
| shared/ | zhex_shm.h: frame ring and control block shared by the DSP and Linux |
| relay/ | zhex-relay.c (Linux side) and its host tests |
| stm32/ | zhex_bridge Zephyr app (MCUboot + signed app, sysbuild) and the OpenOCD SWD config |
| meta-unoq-adsp-demo/ | Yocto layer: demo devicetree, relay and services, firmware packaging, kernel fragment and backport |
| kas/ | kas files on top of meta-qcom and meta-qcom-arduino (machine uno-q) |
| patches/ | H2 and picolibc patches for the ADSP build; U-Boot patches for the boot firmware |
| docker/ | Hexagon build container, STM32 build container, static aarch64 OpenOCD builds |
| tools/ | build, packaging and image edit scripts |
| dut/ | on-board check scripts (LAVA test steps) |
| lava/ | job template and the source records of the boot firmware builds |
| docs/ | effects and fx shell, debugging, flat image README, image updates, ADSP UART study |
| slides/ | the demo deck (open slides/index.html in a browser) |

## Not in this repository

Fetch or supply these yourself:

- Hexagon tools 8.6.05 (H2 needs the Qualcomm Hexagon compiler; public
  "open access" download), the Hexagon LLVM 22.1.4 toolchain and the
  Hexagon SDK 6.4.0.2: tools/setup-vm.sh and docker/Dockerfile download
  them.
- Zephyr, the H2 hypervisor (github.com/androm3da/hexagon-hypervisor),
  picolibc and the Edge Impulse export (the motion model in
  github.com/edgeimpulse/firmware-nordic-nrf52840dk-nrf5340dk):
  tools/setup-vm.sh clones them at pinned revisions.
- The STM32 Zephyr tree: EmbeddedAndroid/zephyr branch `bridge`, cloned
  by tools/build-stm32.sh at a pinned commit.
- TF-A, OP-TEE and U-Boot: upstream clones in fw-src/ (see Firmware).
- Qualcomm binaries: the stock boot partitions of the open boot stack
  package (`openbootstack-uno-q/` qcomflash tarball) that tools/mk-flat.sh,
  mk-pkg-fw.sh and mk-pkg-zhex.sh start from, and the QUPv3 serial
  engine firmware (qupv3fw.elf, the qupfw partition image) the
  zhex-firmware recipe installs. Neither is redistributed here.
- BL2 signing: the lane signed BL2 into tz-qti.mbn with Qualcomm's
  signing service, which is not public; tools/build-fw.sh takes the
  command as SIGN_BL2.
- Build outputs (mbn, signed images, flat images) are not committed.

## Build

The Hexagon tools are x86_64 Linux only. The scripts expect the
repository checked out as ~/work on an Ubuntu 24.04 x86_64 machine with
docker.

ADSP (H2 + Zephyr, relay, memdump):

    bash tools/setup-vm.sh                       # once: sources, tools, zephyr-hexagon:1
    FP=$(tools/fp.sh)                            # new fingerprint, never reused
    sudo docker run --rm -v $HOME/work:/work -w /work zephyr-hexagon:1 \
        bash /work/tools/build-adsp.sh $FP

Output in ~/work/out/$FP: bc0.mbn, hello.mbn, mandel.mbn (the demo
image), zhex-relay, memdump, sources.txt and SHA256SUMS. `LIST=` picks
the images, e.g. `-e LIST=mandel:zroot/apps/mandel`.

STM32 (MCUboot + signed bridge app):

    sudo docker build -t zephyr-unoq:1.0.1 -f docker/stm32.Dockerfile docker
    bash tools/build-stm32.sh $FP

Output in ~/work/out/$FP/stm32: mcuboot.bin, bridge.signed.bin,
bridge.elf. The app is signed with MCUboot's sample key
(stm32/zhex_bridge/sysbuild.conf).

OpenOCD for the board (static aarch64, linuxgpiod):

    bash docker/openocd-cross.sh ~/work/out/openocd

Yocto image (meta-qcom, meta-qcom-arduino, meta-unoq-adsp-demo):

    bash tools/yocto-lease-setup.sh              # once: docker, kas-container 5.3
    mkdir -p ~/demo && git -C ~/work archive HEAD | tar xf - -C ~/demo
    ln -sfn ~/work/out ~/demo/out
    bash tools/stage-layer.sh $FP ~/demo         # artifacts into zhex-firmware/files
    cp qupv3fw.elf ~/demo/meta-unoq-adsp-demo/recipes-demo/zhex-firmware/files/
    bash tools/yocto-build.sh $FP                # kas/unoq-adsp-demo.yml in ~/demo

yocto-build.sh builds in ~/demo, sets ZHEX_FP in its kas file and logs
to ~/yocto/build-$FP.log. kas/warm.yml builds the same configuration
without the demo packages to fill the sstate cache.

Firmware (TF-A, OP-TEE, U-Boot from upstream heads):

    mkdir -p fw-src && cd fw-src
    git clone -b integration https://review.trustedfirmware.org/TF-A/trusted-firmware-a tf-a
    git clone https://github.com/OP-TEE/optee_os.git
    git clone https://git.u-boot-project.org/u-boot/u-boot.git
    git clone -q --shared u-boot u-boot-patched
    git -C u-boot-patched am ../patches/fw/u-boot/*.patch
    cd .. && QTESTSIGN=/path/to/qtestsign bash tools/build-fw.sh TAG

Output in fw/out/<FP>: bl2.elf, bl31.elf, tee-raw.bin, u-boot.bin,
fip.elf (test-signed with qtestsign) and, with SIGN_BL2 set, tz-qti.mbn.
The script header lists every setting; lava/fw-sources-*.txt record the
trees and make lines of the builds the demo used.

## Flat image

    bash tools/mk-pkg-fw.sh BASE.tar.gz tz-qti.mbn fip.elf FW.tar.gz
    bash tools/mk-flat.sh FW.tar.gz YOCTO.qcomflash.tar.gz OUTDIR NAME

mk-pkg-fw.sh puts the new BL2 and FIP into the open boot stack package;
mk-flat.sh takes every partition image from it except efi.bin and
rootfs.img, which come from the Yocto build, checks the partition sizes
and writes OUTDIR/NAME, NAME.tar.gz and its sha256.
docs/quick-update.md patches the devicetree or the STM32 images of a
built flat image without a Yocto build.

## Flash

Board in EDL (`lsusb` shows `05c6:9008`), then from the flat directory:

    sha256sum -c SHA256SUMS
    qdl --storage emmc prog_firehose_ddr.elf rawprogram0.xml patch0.xml

Power-cycle out of EDL. This replaces every partition including the boot
firmware; flash Arduino's own image to go back. docs/flat-image-README.md
is the README shipped with each flat image (first boot, fingerprints,
known limits).

The STM32 needs no separate step: zhex-mcu.service programs it over SWD
on the first boot and whenever the bundled image changes. By hand, on
the board:

    /usr/libexec/zhex/zhex-mcu-flash.sh --force

## Run

- Debug UART (ttyMSM0, 115200): log in as root and run `zhex-consoles`
  for the kernel log, the STM32 console (/dev/ttyHS1) and the Hexagon
  console (/dev/ttyHEX0) side by side.
- `microcom /dev/ttyHEX0` (Ctrl-X quits), Enter for the `zhex:~$`
  prompt: `fx list`, `fx auto`, `fx spectrum`, `fx mandel`,
  `fx text "HELLO"`, `fx expr "sin(t-hypot(x-6,y-3.5))"`,
  `fx ei wave`, `fx mojo` and `fx c` (Mandelbrot on the Mojo or the C
  kernel), `fx bench`, `fx speed 10..400`, `fx bright 1..15`, `fx status`.
- From Linux: `zhex-relay set effect=fire speed=150`; `zhex-ei-watch`
  prints one line per Edge Impulse inference with the A53 load;
  `cat /run/zhex/status` shows the frame and CRC echo counters.
- `microcom -s 115200 /dev/ttyHS1`: the STM32's Zephyr shell
  (`stm32:~$`).

docs/effects.md has every command, formula mode, the Edge Impulse demo
steps and how to add an effect; docs/debug.md covers OpenOCD on the
STM32 and what debugs Zephyr on Hexagon.

## Tests

    cc -O2 -Wall -I shared -I zroot/apps/mandel/src -o fx_test \
        zroot/apps/mandel/tests/fx_test.c zroot/apps/mandel/src/fx*.c \
        zroot/apps/mandel/src/ei_motion.c -lm && ./fx_test
    sh tools/tests/fx-kernel-test.sh                # C and Mojo kernels agree (needs Mojo)
    sh relay/tests/shm_str_test.sh
    sh relay/tests/ei_watch_test.sh
    bash tools/ei-host-test.sh EI_DIR OUT          # model check of the motion windows

The on-board checks in dut/ run as LAVA test steps
(lava/templates/unoq-adsp-demo-fx.yaml).
