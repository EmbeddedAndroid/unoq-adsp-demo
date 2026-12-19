SUMMARY = "UNO Q devicetree for the ADSP demo on the open boot stack"
DESCRIPTION = "qrb2210-arduino-imola-el2.dtb (the upstream agatti-el2 overlay, \
applied for v7.x) when the kernel builds it, else qrb2210-arduino-imola.dtb \
with the overlay's ADSP stream (0x1c0) and zap-shader changes; plus, for the \
demo, remoteproc booting the Zephyr/H2 ADSP image. The OP-TEE reservation \
comes from U-Boot (optee_copy_fdt_nodes); the QUP wrapper names the SE \
firmware so Linux loads it (the boot firmware does not) and lists the QUP \
DMA stream 0xe0 the open stack leaves in place; a gpio-hog holds the \
STM32 BOOT0 line (gpio37) low. Edited with fdtput, so no __symbols__ needed."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

COMPATIBLE_MACHINE = "uno-q"
inherit deploy
DEPENDS = "dtc-native"
do_compile[depends] += "virtual/kernel:do_deploy"
S = "${UNPACKDIR}"
B = "${WORKDIR}/build"

do_compile() {
	el2=1
	base=$(ls ${DEPLOY_DIR_IMAGE}/qrb2210-arduino-imola-el2.dtb ${DEPLOY_DIR_IMAGE}/qcom/qrb2210-arduino-imola-el2.dtb 2>/dev/null | head -1)
	if [ -z "$base" ]; then
		el2=0
		base=$(ls ${DEPLOY_DIR_IMAGE}/qrb2210-arduino-imola.dtb ${DEPLOY_DIR_IMAGE}/qcom/qrb2210-arduino-imola.dtb 2>/dev/null | head -1)
	fi
	[ -n "$base" ] || bbfatal "no qrb2210-arduino-imola DTB deployed by the kernel"
	bbnote "base $base (el2 overlay built by the kernel: $el2)"
	o=${B}/qrb2210-arduino-imola-zhex.dtb
	cp $base $o
	smmu=$(fdtget -t x $o /soc@0/iommu@c600000 phandle)
	# The QUP SE DMA masters with SID 0xe0 on this boot stack; the upstream
	# DT lists only 0xe3. Without 0xe0 the SMMU blocks the ttyHS RX and TX
	# DMA and every received byte is an overrun.
	[ "$(fdtget $o /soc@0/iommu@c600000 '#iommu-cells')" = 2 ] || bbfatal "apps_smmu #iommu-cells is not 2"
	[ "$(fdtget -t x $o /soc@0/geniqup@4ac0000 iommus)" = "$smmu e3 0" ] || bbfatal "QUP iommus changed upstream"
	fdtput -t x $o /soc@0/geniqup@4ac0000 iommus $smmu e0 0 $smmu e3 0
	if [ $el2 = 0 ]; then
		fdtput -t x $o /soc@0/remoteproc@ab00000 iommus $smmu 1c0 0
		fdtput -t s $o /soc@0/gpu@5900000/zap-shader status disabled
	fi
	fdtput -t s $o /soc@0/remoteproc@ab00000 firmware-name qcom/qcm2290/zhex-mandel.mbn
	# qcom_q6v5_pas attaches LPI_CX and LPI_MX by these names and holds
	# both at the top level until the DSP signals handover, which the
	# Zephyr image never does: that vote is what lets the DSP run above
	# 595.2 MHz.
	[ "$(fdtget $o /soc@0/remoteproc@ab00000 power-domain-names)" = "lcx lmx" ] || bbfatal "ADSP power-domain-names missing"
	# The open boot stack leaves the QUP serial engines without firmware;
	# geni-se loads it from Linux, named on the wrapper node.
	fdtput -t s $o /soc@0/geniqup@4ac0000 firmware-name qcom/qcm2290/zhex-qupv3fw.elf
	# TLMM gpio37 is the STM32's BOOT0 (FLASH_OPTR nSWBOOT0 = 1: the pin
	# decides). Nothing on the open boot stack drives it low and the MCU
	# resets into the ST ROM bootloader; hold it low.
	h=/soc@0/pinctrl@500000/mcu-boot0-hog
	fdtput -c $o $h
	fdtput $o $h gpio-hog
	fdtput $o $h output-low
	fdtput -t u $o $h gpios 37 0
	fdtput -t s $o $h line-name mcu-boot0
	fdtget -t x $o /soc@0/remoteproc@ab00000 iommus
	fdtget -t x $o /soc@0/geniqup@4ac0000 iommus
}

do_deploy() {
	install -m 0644 ${B}/qrb2210-arduino-imola-zhex.dtb ${DEPLOYDIR}/qrb2210-arduino-imola-zhex.dtb
}
addtask deploy after do_compile before do_build
