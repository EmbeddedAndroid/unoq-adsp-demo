# Updating a built image without a Yocto build

Two tools patch the flat image of a finished build, for a board that
needs one change now while the full image builds. Both run on a build
lease (docker), edit the file in place (work on a copy) and need a new
fingerprint from tools/fp.sh, like any other build.

## Devicetree: tools/uki-dtfix.sh

    bash tools/uki-dtfix.sh efi.bin UQADSP-261218-39 UQADSP-261218-44

Edits the UKI in efi.bin: adds the QUP DMA stream 0xe0 to
geniqup@4ac0000 (what devicetree-zhex.bb does in a full build) and
replaces `zhex.fp=OLD` with NEW on the kernel command line. It refuses
an image whose QUP iommus are not the upstream `<smmu 0xe3 0>` or whose
command line does not carry OLD, so it cannot be applied twice. Every
byte outside the .dtb and .cmdline sections is checked unchanged. The
fingerprints must have the same length (the sections do not grow).

## STM32 firmware: tools/rootfs-stm32.sh

    bash tools/rootfs-stm32.sh rootfs.img ~/work/out/UQADSP-261218-43/stm32 UQADSP-261218-43

Replaces /usr/share/zhex/mcuboot.bin, bridge.signed.bin and FINGERPRINT
in the ext4 rootfs with debugfs; zhex-mcu flashes the new images on the
first boot because their sha256 differs from the marker. Each file is
read back, and e2fsck must pass.

Neither tool changes the os-release `ZHEX_FP` in the rootfs, so after
either one the command line and os-release name different builds; say
so where the image is handed over. Copy the other partition images from
the source flat set, regenerate SHA256SUMS and flash the set with qdl
(docs/flat-image-README.md). Used for UQADSP-261218-44 (devicetree) and
45 (devicetree plus STM32).
