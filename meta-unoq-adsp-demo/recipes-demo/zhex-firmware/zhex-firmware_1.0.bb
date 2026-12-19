SUMMARY = "UNO Q ADSP demo firmware: Zephyr/H2 ADSP image, STM32 bridge, OpenOCD"
DESCRIPTION = "Prebuilt artifacts of the unoq-adsp-demo lane (tools/build-adsp.sh, \
tools/build-stm32.sh, docker/openocd-arm64.Dockerfile), staged into files/ by \
tools/stage-layer.sh with their fingerprint, and the QUP SE firmware \
from the open boot stack package (qupv3fw.elf, the qupfw partition image); this recipe only installs them."
LICENSE = "Apache-2.0 & GPL-2.0-or-later"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/Apache-2.0;md5=89aea4e17d99a7cacdbeed46a0096b10 \
                    file://${COMMON_LICENSE_DIR}/GPL-2.0-or-later;md5=fed54355545ffd980b814dab4a3b312c"

SRC_URI = "file://mandel.mbn file://mcuboot.bin file://bridge.signed.bin \
           file://openocd.tar;unpack=0 file://unoq-swd.cfg file://FINGERPRINT file://qupv3fw.elf"
S = "${UNPACKDIR}"

INHIBIT_PACKAGE_STRIP = "1"
INHIBIT_SYSROOT_STRIP = "1"
INSANE_SKIP:${PN} = "already-stripped arch ldflags file-rdeps"

do_install() {
	install -D -m 0644 ${S}/mandel.mbn ${D}${nonarch_base_libdir}/firmware/qcom/qcm2290/zhex-mandel.mbn
	install -D -m 0644 ${S}/qupv3fw.elf ${D}${nonarch_base_libdir}/firmware/qcom/qcm2290/zhex-qupv3fw.elf
	install -D -m 0644 ${S}/mcuboot.bin ${D}${datadir}/zhex/mcuboot.bin
	install -D -m 0644 ${S}/bridge.signed.bin ${D}${datadir}/zhex/bridge.signed.bin
	install -D -m 0644 ${S}/unoq-swd.cfg ${D}${datadir}/zhex/unoq-swd.cfg
	install -D -m 0644 ${S}/FINGERPRINT ${D}${datadir}/zhex/FINGERPRINT
	install -d ${D}/opt
	tar xf ${S}/openocd.tar -C ${D}/opt --no-same-owner
}

FILES:${PN} = "${nonarch_base_libdir}/firmware/qcom/qcm2290/zhex-mandel.mbn ${nonarch_base_libdir}/firmware/qcom/qcm2290/zhex-qupv3fw.elf ${datadir}/zhex /opt/openocd"
