FILESEXTRAPATHS:prepend := "${THISDIR}/files:"

SRC_URI += " \
    file://zhex.cfg \
    file://0001-soc-qcom-geni-se-skip-the-program-RAM-on-minicore-engines.patch \
    file://0002-arm64-dts-qcom-agatti-name-the-ADSP-power-domains.patch \
    file://0003-arm64-dts-qcom-sm6115-name-the-ADSP-power-domains.patch \
    file://0004-remoteproc-qcom_q6v5_pas-attach-unnamed-power-domain.patch \
    file://0005-remoteproc-qcom_q6v5_pas-vote-the-LPASS-rails-on-SM6.patch \
"
