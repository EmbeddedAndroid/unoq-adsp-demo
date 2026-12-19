#!/bin/bash
# flat-fp-inner.sh: the container half of flat-fp.sh (same arguments, paths
# inside the container).
set -euo pipefail
OP=$1 E=$2 R=$3; shift 3
apt-get update -qq >/dev/null && apt-get install -y -qq mtools e2fsprogs python3 >/dev/null
W=$(mktemp -d); trap 'rm -rf $W' EXIT

uki() {
	local u
	u=$(mdir -i $E -b -/ :: | grep -i '^::/EFI/Linux/.*\.efi$' || true)
	[ -n "$u" ] && [ $(echo "$u" | wc -l) = 1 ] || { echo "want one UKI: $u" >&2; exit 1; }
	echo ${u#::}
}
# os-release is usually a symlink (/etc -> ../usr/lib); debugfs cat does
# not follow the last component
osrel() {
	local p=/etc/os-release st t i
	for i in 1 2 3 4; do
		st=$(debugfs -R "stat $p" $R 2>/dev/null)
		echo "$st" | grep -q 'Type: symlink' || { echo $p; return; }
		t=$(echo "$st" | sed -n 's/^Fast link dest: "\(.*\)"$/\1/p')
		[ -n "$t" ] || { echo "$p: not a fast symlink" >&2; exit 1; }
		case $t in /*) p=$t ;; *) p=$(dirname $p)/$t ;; esac
	done
	echo "os-release: symlink loop" >&2; exit 1
}
cmdfp() { tr -d '\0' < $1 | { grep -o '\(^\| \)zhex[.]fp=[^ ]*' || true; } | sed 's/.*=//'; }
osfp() { sed -n 's/^ZHEX_FP="\{0,1\}\([^"]*\)"\{0,1\}$/\1/p' $1; }
read_fps() {
	rm -f $W/uki.efi $W/cmd
	U=$(uki)
	mcopy -n -i $E ::$U $W/uki.efi
	python3 -I /t/pe-sect.py get $W/uki.efi .cmdline $W/cmd
	O=$(osrel)
	rm -f $W/os
	debugfs -R "dump $O $W/os" $R 2>/dev/null
	[ -s $W/os ] || { echo "cannot read $O" >&2; exit 1; }
	CF=$(cmdfp $W/cmd); OF=$(osfp $W/os)
	echo "cmdline zhex.fp=${CF:-none} os-release($O) ZHEX_FP=${OF:-none}"
}
check() {
	read_fps
	[ "$(echo "$CF" | wc -w)" = 1 ] || { echo "FAIL: want one zhex.fp on the cmdline" >&2; exit 1; }
	[ "$CF" = "$1" ] || { echo "FAIL: cmdline zhex.fp=$CF, build $1" >&2; exit 1; }
	[ "$OF" = "$1" ] || { echo "FAIL: os-release ZHEX_FP=$OF, build $1" >&2; exit 1; }
	echo "fingerprint $1: cmdline and os-release match"
}

inode() { debugfs -R "stat $O" $R 2>/dev/null | sed -n 's/.*Mode: *\([0-7]*\).*/\1/p; s/^User: *\([0-9]*\) *Group: *\([0-9]*\).*/\1:\2/p; s/.*Links: *\([0-9]*\).*/\1/p' | tr '\n' ' '; }

case $OP in
get) read_fps ;;
check) check $1 ;;
set)
	OLD=$1 NEW=$2
	check $OLD
	# edit and validate both before writing either image
	sed -E "s/(^| )zhex[.]fp=$OLD( |\$)/\\1zhex.fp=$NEW\\2/" $W/cmd > $W/cmd.new
	[ "$(cmdfp $W/cmd.new)" = $NEW ] || { echo "cmdline: zhex.fp=$OLD not rewritten" >&2; exit 1; }
	python3 -I /t/pe-sect.py put $W/uki.efi .cmdline $W/cmd.new $W/uki-new.efi
	python3 -I /t/pe-sect.py same $W/uki.efi $W/uki-new.efi .cmdline > /dev/null
	sed -E "s/^ZHEX_FP=(\"?)$OLD(\"?)\$/ZHEX_FP=\\1$NEW\\2/" $W/os > $W/os.new
	[ $(diff $W/os $W/os.new | grep -c '^[<>]') = 2 ] && [ "$(osfp $W/os.new)" = $NEW ] \
		|| { echo "os-release: want one changed ZHEX_FP line" >&2; exit 1; }
	before=$(inode)
	case "$before" in *" 1 ") ;; *) echo "os-release: want one link, mode uid:gid links = $before" >&2; exit 1 ;; esac
	mcopy -o -i $E $W/uki-new.efi ::$U
	mode=$(printf '0%o' $((0100000 | (8#$(echo $before | cut -d' ' -f1) & 07777))))
	debugfs -w -R "rm $O" $R
	debugfs -w -R "write $W/os.new $O" $R
	debugfs -w -R "sif $O mode $mode" $R
	debugfs -w -R "sif $O uid $(echo $before | cut -d' ' -f2 | cut -d: -f1)" $R
	debugfs -w -R "sif $O gid $(echo $before | cut -d' ' -f2 | cut -d: -f2)" $R
	[ "$(inode)" = "$before" ] || { echo "os-release inode: $before -> $(inode)" >&2; exit 1; }
	e2fsck -fn $R > /dev/null
	check $NEW
	;;
esac
