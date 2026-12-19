#!/bin/sh
# shm_str_test.sh [BINARY]: without an argument, build shm_str_test.c with
# the relay flags of build-adsp.sh, run it and check its shm_str; with
# one, only check BINARY's shm_str (the relay build-adsp.sh produced).
# The check: on aarch64, shm_str reads the frame ring with byte loads only
# and calls nothing; a libc string call or a wider load can fault on the
# uncached mapping. OBJDUMP selects the objdump (cross builds).
set -eu
cd "$(dirname "$0")"
if [ $# -eq 0 ]; then
	B=${TMPDIR:-/tmp}/shm_str_test.$$
	trap 'rm -f $B' EXIT
	${CC:-cc} -static -O2 -Wall -I../../shared -o $B shm_str_test.c
	$B
	[ "$(uname -m)" = aarch64 ] || { echo "SKIP load check: not aarch64"; exit 0; }
else
	B=$1
fi
body=$(${OBJDUMP:-objdump} -d --no-show-raw-insn $B | awk '/<shm_str>:$/ {p=1; next} p && /^$/ {exit} p')
[ -n "$body" ] || { echo "FAIL load check: no shm_str in $B"; exit 1; }
loads=$(printf '%s\n' "$body" | awk '$2 ~ /^ld/ && $2 !~ /^ldu?rb$/ {print $2}')
calls=$(printf '%s\n' "$body" | grep -E '^\s*[0-9a-f]+:\s+(blr?|br|b|b\.[a-z]+|cbn?z|tbn?z)\s' | grep '<' | grep -v '<shm_str' || true)
calls="$calls$(printf '%s\n' "$body" | grep -E '^\s*[0-9a-f]+:\s+(blr|br)\s' || true)"
if [ -n "$loads$calls" ]; then
	printf '%s\n' "$body"
	echo "FAIL load check: $(echo $loads $calls)"
	exit 1
fi
echo "PASS load check: $(printf '%s\n' "$body" | grep -c -E 'ldu?rb') byte loads, no calls ($B)"
