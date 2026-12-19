#!/bin/bash
# fp.sh: next build fingerprint UQADSP-<yymmdd>-<n>; n never repeats.
# The counter and history live at the top of the tree.
set -euo pipefail
D=$(cd "$(dirname "$0")/.." && pwd)
F=$D/fp-counter
n=$(( $(cat $F 2>/dev/null || echo 0) + 1 )); echo $n > $F
fp="UQADSP-$(date -u +%y%m%d)-$n"; echo "$fp $(date -u +%FT%TZ)" >> $D/fp-history.txt; echo $fp
