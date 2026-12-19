SUMMARY = "UNO Q ADSP demo relay: ADSP frames to the STM32 LED matrix, DSP console pty"
LICENSE = "Apache-2.0"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/Apache-2.0;md5=89aea4e17d99a7cacdbeed46a0096b10"

SRC_URI = "file://zhex-relay.c file://zhex_shm.h file://zhex-start.sh \
           file://zhex-demo.service file://zhex-mcu.service file://zhex-mcu-flash.sh \
           file://zhex-consoles.sh file://zhex-ei-watch.sh"
S = "${UNPACKDIR}"

inherit systemd

SYSTEMD_SERVICE:${PN} = "zhex-demo.service zhex-mcu.service"
RDEPENDS:${PN} = "zhex-firmware kernel-module-spidev"

do_compile() {
	${CC} ${CFLAGS} ${LDFLAGS} -O2 -Wall -o zhex-relay ${S}/zhex-relay.c
}

do_install() {
	install -D -m 0755 zhex-relay ${D}${sbindir}/zhex-relay
	install -D -m 0755 ${S}/zhex-start.sh ${D}${libexecdir}/zhex/zhex-start.sh
	install -D -m 0755 ${S}/zhex-mcu-flash.sh ${D}${libexecdir}/zhex/zhex-mcu-flash.sh
	install -D -m 0755 ${S}/zhex-consoles.sh ${D}${bindir}/zhex-consoles
	install -D -m 0755 ${S}/zhex-ei-watch.sh ${D}${bindir}/zhex-ei-watch
	install -D -m 0644 ${S}/zhex-demo.service ${D}${systemd_system_unitdir}/zhex-demo.service
	install -D -m 0644 ${S}/zhex-mcu.service ${D}${systemd_system_unitdir}/zhex-mcu.service
}

FILES:${PN} += "${libexecdir}/zhex"
