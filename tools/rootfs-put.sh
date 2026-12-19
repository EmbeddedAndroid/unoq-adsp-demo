#!/bin/bash
# rootfs-put.sh ROOTFS.img SRC:DEST[:MODE] ...: on the lease, write files
# into a built ext4 rootfs with debugfs (replacing any file already at
# DEST, whose directory must exist), read each back and run e2fsck. MODE is
# octal, 0644 by default. Edits ROOTFS in place; like rootfs-stm32.sh it does
# not change the kernel cmdline or os-release fingerprints.
set -euo pipefail
R=$(readlink -f ${1:?rootfs.img}); shift
[ $# -gt 0 ] || { echo "nothing to put" >&2; exit 1; }
W=$(mktemp -d); trap 'rm -rf $W' EXIT
: > $W/list
i=0
for a in "$@"; do
	IFS=: read -r src dest mode <<< "$a"
	[ -f "$src" ] || { echo "no $src" >&2; exit 1; }
	case "$dest" in /*) ;; *) echo "$dest: not absolute" >&2; exit 1 ;; esac
	cp "$src" $W/f$i
	m=${mode:-644}; echo "f$i $dest ${m#0}" >> $W/list
	i=$((i + 1))
done
sudo docker run --rm -v $(dirname $R):/r -v $W:/s ubuntu:24.04 bash -euo pipefail -c "
apt-get update -qq >/dev/null && apt-get install -y -qq e2fsprogs >/dev/null
R=/r/$(basename $R)
has() { debugfs -R \"stat \$1\" \$R 2>/dev/null | grep -q '^Inode:'; }
has / || { echo \"debugfs cannot read \$R\" >&2; exit 1; }
while read -r f dest mode; do
	has \"\$(dirname \$dest)\" || { echo \"no directory for \$dest\" >&2; exit 1; }
	if has \$dest; then debugfs -w -R \"rm \$dest\" \$R; fi
	debugfs -w -R \"write /s/\$f \$dest\" \$R
	debugfs -w -R \"sif \$dest mode 0100\$mode\" \$R
	debugfs -R \"dump \$dest /tmp/\$f\" \$R
	cmp /s/\$f /tmp/\$f
	echo \"put \$dest \$mode \$(sha256sum < /s/\$f | cut -c1-12)\"
done < /s/list
e2fsck -fn \$R
"
sha256sum $R
