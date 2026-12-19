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

## Image fingerprint: tools/flat-fp.sh

    bash tools/flat-fp.sh get   efi.bin rootfs.img
    bash tools/flat-fp.sh check efi.bin rootfs.img UQADSP-261219-121
    bash tools/flat-fp.sh set   efi.bin rootfs.img UQADSP-261219-116 UQADSP-261219-121

The image fingerprint is read back from two places: `zhex.fp=` on the
UKI command line in efi.bin and `ZHEX_FP` in the rootfs os-release (the
LAVA image check compares them). `check` fails unless both equal the
given fingerprint; `set` rewrites both from OLD to NEW, refuses an
image that does not carry OLD in both, validates both edits before it
writes either image, checks every UKI byte outside .cmdline unchanged
and the os-release inode's mode, owner and link count kept, runs e2fsck
and ends with `check NEW`. NEW may be longer only as far as the
.cmdline section's raw size allows.
Tests: tools/tests/flat-fp-test.sh on a copy of a flat set.

A flat set built from another one must get its own fingerprint in both
places: `flat-fp.sh set` with the base's fingerprint as OLD and the new
build's as NEW, then `check` before the set is staged or flashed. The
lab staging scripts do this themselves and refuse a set that fails the
check. UQADSP-261219-120 was staged before this and carried the base's
UQADSP-261219-116 on its command line; UQADSP-261219-121 is the same
image restamped.
