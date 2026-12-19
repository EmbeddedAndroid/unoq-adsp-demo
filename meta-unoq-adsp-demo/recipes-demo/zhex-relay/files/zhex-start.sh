#!/bin/sh
# Bring up Zephyr on the ADSP (if remoteproc did not already boot it from
# the devicetree firmware-name) and hand over to the relay.
FW=qcom/qcm2290/zhex-mandel.mbn
dir=""
i=0
while [ -z "$dir" ] && [ $i -lt 400 ]; do
	for d in /sys/class/remoteproc/remoteproc*; do
		[ "$(cat $d/name 2>/dev/null)" = adsp ] && dir=$d
	done
	[ -n "$dir" ] || { sleep 0.05; i=$((i + 1)); }
done
[ -n "$dir" ] || { echo "zhex-start: no adsp remoteproc" > /dev/kmsg; exit 1; }
# Let the devicetree auto-boot finish first: a start while it is still in
# progress takes a second power reference, and the next stop then only
# drops that one and leaves the DSP running.
i=0
while [ "$(cat $dir/state)" != running ] && [ $i -lt 100 ]; do
	sleep 0.1
	i=$((i + 1))
done
if [ "$(cat $dir/firmware)" != "$FW" ]; then
	[ "$(cat $dir/state)" = running ] && echo stop > $dir/state
	echo $FW > $dir/firmware
fi
[ "$(cat $dir/state)" = running ] || echo start > $dir/state
echo "zhex-start: adsp $(cat $dir/state) firmware $(cat $dir/firmware)" > /dev/kmsg
exec /usr/sbin/zhex-relay
