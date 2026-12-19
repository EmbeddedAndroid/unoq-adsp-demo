FILESEXTRAPATHS:prepend := "${THISDIR}/files:"

SRC_URI += " \
    file://zhex.cfg \
    file://0001-soc-qcom-geni-se-skip-the-program-RAM-on-minicore-engines.patch \
"
