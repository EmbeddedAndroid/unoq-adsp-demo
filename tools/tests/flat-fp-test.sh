#!/bin/bash
# flat-fp-test.sh EFI.bin ROOTFS.img FP: on the lease, test flat-fp.sh on
# copies of a flat set's efi.bin and rootfs.img whose image fingerprint is
# FP on both the command line and in os-release. The inputs are not changed.
set -uo pipefail
T=$(cd "$(dirname "$0")/.." && pwd)
E=${1:?efi.bin} R=${2:?rootfs.img} FP=${3:?fp}
NEW=${FP%?}$(( (${FP: -1} + 1) % 10 ))
LONG=${FP}0
W=$(mktemp -d -p $(dirname $(readlink -f $E))); trap 'rm -rf $W' EXIT
fails=0
pass() { echo "PASS $1"; }
fail() { echo "FAIL $1"; fails=$((fails + 1)); }
ok() { local n=$1; shift; if "$@" > $W/log 2>&1; then pass "$n"; else cat $W/log; fail "$n"; fi; }
# no NAME MESSAGE CMD...: CMD must fail, and with MESSAGE (not a docker or
# apt error)
no() {
	local n=$1 m=$2; shift 2
	if "$@" > $W/log 2>&1; then cat $W/log; fail "$n"
	elif grep -q -- "$m" $W/log; then grep -m1 -- "$m" $W/log; pass "$n"
	else cat $W/log; fail "$n: not the expected '$m'"; fi
}
fp() { bash $T/flat-fp.sh "$@"; }
sums() { sha256sum $W/efi.bin $W/rootfs.img | cut -d' ' -f1; }
# the /etc/os-release link and its target's type, mode, owner and links
osinode() {
	local p
	p=$(fp get $W/efi.bin $W/rootfs.img | sed -n 's/.*os-release(\(.*\)).*/\1/p')
	sudo docker run --rm -v $W:/w:ro ubuntu:24.04 bash -c "apt-get update -qq >/dev/null; apt-get install -y -qq e2fsprogs >/dev/null 2>&1
		echo path $p; debugfs -R 'stat /etc/os-release' /w/rootfs.img 2>/dev/null | grep -oE 'Type: [a-z]+'
		debugfs -R 'stat $p' /w/rootfs.img 2>/dev/null | grep -oE 'Type: [a-z]+|Mode: +[0-7]+|User: +[0-9]+|Group: +[0-9]+|Links: +[0-9]+' | tr -s ' '"
}
in_sums=$(sha256sum $E $R | cut -d' ' -f1)

cp $E $W/efi.bin; cp $R $W/rootfs.img
ok "check $FP on the input" fp check $W/efi.bin $W/rootfs.img $FP
s0=$(sums)
no "check refuses a different fingerprint" "FAIL: cmdline" fp check $W/efi.bin $W/rootfs.img $NEW
no "set refuses a wrong OLD" "FAIL: cmdline" fp set $W/efi.bin $W/rootfs.img $NEW $FP
no "set refuses a malformed fingerprint" "bad fingerprint" fp set $W/efi.bin $W/rootfs.img $FP 'X/&.'
[ "$(sums)" = "$s0" ] && pass "check and refused sets wrote nothing" || fail "check and refused sets wrote nothing"
i0=$(osinode)
ok "set $FP -> $NEW" fp set $W/efi.bin $W/rootfs.img $FP $NEW
ok "check $NEW after set" fp check $W/efi.bin $W/rootfs.img $NEW
i1=$(osinode)
[ "$i1" = "$i0" ] && echo "$i1" | grep -q 'Type: symlink' && pass "os-release link, mode, owner, links kept" \
	|| { echo "$i0 / $i1"; fail "os-release link, mode, owner, links kept"; }
no "check $FP fails after set" "FAIL: cmdline" fp check $W/efi.bin $W/rootfs.img $FP
no "set cannot run twice" "FAIL: cmdline" fp set $W/efi.bin $W/rootfs.img $FP $NEW
ok "set to a longer fingerprint" fp set $W/efi.bin $W/rootfs.img $NEW $LONG
ok "set back $LONG -> $NEW" fp set $W/efi.bin $W/rootfs.img $LONG $NEW
# a new rootfs with the base efi.bin: the UQADSP-261219-120 failure
cp $W/efi.bin $W/efi-new.bin; cp $E $W/efi.bin
no "check catches a reused efi.bin" "FAIL: cmdline" fp check $W/efi.bin $W/rootfs.img $NEW
# and the other way round, so the os-release half is exercised on its own
mv $W/efi-new.bin $W/efi.bin; cp $R $W/rootfs.img
no "check catches a reused rootfs" "FAIL: os-release" fp check $W/efi.bin $W/rootfs.img $NEW
[ "$(sha256sum $E $R | cut -d' ' -f1)" = "$in_sums" ] && pass "inputs unchanged" || fail "inputs unchanged"
echo "flat-fp-test: $fails failed"
[ $fails = 0 ]
