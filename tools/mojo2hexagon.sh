#!/bin/bash
# mojo2hexagon.sh IN.mojo OUT.o: build a scalar Mojo kernel for the ADSP.
# Mojo has no Hexagon target. Emit LLVM IR for riscv32 (also ILP32 little
# endian with 64-bit long long), retarget the module to Hexagon and compile
# it -mv66 with the Zephyr toolchain's clang. Only kernels that use no
# SIMD types, floats or Mojo runtime calls survive the retarget; the IR is
# checked for calls before it is compiled.
# Runs on the build lease: MOJO is the Mojo SDK (tools/setup-vm.sh puts it
# in ~/mojo-venv), the clang is the one in the zephyr-hexagon container.
set -euo pipefail
IN=$(realpath "$1") OUT=$(realpath -m "$2")
MOJO=${MOJO:-$HOME/mojo-venv/bin/mojo}
D=$(dirname "$OUT") B=$(basename "$OUT" .o)
mkdir -p "$D"
"$MOJO" --version > "$D/$B.mojo-version"
"$MOJO" build --target-triple riscv32-unknown-elf --target-cpu generic-rv32 \
	--emit llvm -o "$D/$B.rv32.ll" "$IN"
if grep -E '\b(call|invoke|callbr)\b' "$D/$B.rv32.ll" | grep -v '^declare' | grep -v '@llvm\.'; then
	echo "$IN: calls out of the kernel, not retargetable" >&2
	exit 1
fi
sed -e '/^target datalayout/d' \
    -e 's/^target triple.*/target triple = "hexagon-unknown-none-elf"/' \
    -e 's/"target-cpu"="generic-rv32" "target-features"="+32bit,+i"/nounwind/' \
    "$D/$B.rv32.ll" > "$D/$B.hexagon.ll"
if grep -n -E 'riscv|rv32|target-features|target-abi|target datalayout' "$D/$B.hexagon.ll"; then
	echo "$D/$B.hexagon.ll: RISC-V attributes left after the retarget" >&2
	exit 1
fi
docker run --rm -v "$D:$D" -w "$D" zephyr-hexagon:1 \
	/opt/hexagon-toolchain/bin/clang --target=hexagon-none-elf -mv66 -G0 -O2 \
	-fno-pic -ffunction-sections -x ir -c "$B.hexagon.ll" -o "$B.o"
