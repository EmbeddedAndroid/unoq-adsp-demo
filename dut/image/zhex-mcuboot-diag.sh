#!/bin/sh
# zhex-mcuboot-diag.sh: is the image running in slot0 the one zhex-mcu
# wrote? Compares slot0 against bridge.signed.bin without writing, then
# dumps the slot0 header and trailer and the slot1 headers (MCUboot
# swap-using-offset: slot0 0x08010000, slot1 0x08078000, 0x68000 each,
# 8 KiB sectors). The core is halted around every access: verify_image on
# a running core ends in lockup, and running-core reads come back corrupt.
Z=/usr/share/zhex OO=/opt/openocd
oo() { $OO/bin/openocd -s $OO/share/openocd/scripts -f /run/zhex-swd.cfg -c init -c halt "$@" -c resume -c shutdown 2>&1 | grep -E '^0x|rror|verified|checksum|diff|mismatch'; }
echo "zhex-mcuboot: bridge.signed.bin $(sha256sum $Z/bridge.signed.bin | cut -c1-16) size $(wc -c < $Z/bridge.signed.bin)"
oo -c "verify_image $Z/bridge.signed.bin 0x08010000 bin"
oo -c "mdw 0x08010000 8"
oo -c "mdw 0x080196b4 8"
oo -c "mdw 0x08077fc0 16"
oo -c "mdw 0x08078000 8"
oo -c "mdw 0x0807a000 8"
oo -c "mdw 0x080dffc0 16"
