# The Mandelbrot frame workload of zhex_bench_mandel.c in Mojo, scalar,
# for the ADSP (no HVX). Same view, the same Q4.28 arithmetic and the same
# 54433 iterations. Also the escape-time loop of the live effect
# (fx_mandel.c), which "fx mojo" selects. Mojo has no Hexagon target:
# tools/mojo2hexagon.sh compiles it to riscv32 LLVM IR and retargets that
# to hexagonv66.
#
# SPDX-License-Identifier: Apache-2.0

comptime FRAC = 28
comptime ONE: Int64 = 1 << FRAC
comptime W = 13
comptime H = 8
comptime SS = 2
comptime MAX_ITER: UInt32 = 256
# (int32_t)(x * ONE) as C computes it, then scale = Q(3.2 / W) / 64
comptime CX: Int32 = -199620385
comptime CY: Int32 = 35386746
comptime SCALE: Int64 = 1032444


# inlined: mojo2hexagon.sh refuses calls left in the IR
@always_inline
def iterate(cr: Int32, ci: Int32, max_iter: UInt32) -> UInt32:
    var zr: Int32 = 0
    var zi: Int32 = 0
    var zr2: Int64 = 0
    var zi2: Int64 = 0
    var n: UInt32 = 0
    while n < max_iter and zr2 + zi2 <= 4 * ONE:
        zi = 2 * Int32((Int64(zr) * Int64(zi)) >> FRAC) + ci
        zr = Int32(zr2 - zi2) + cr
        zr2 = (Int64(zr) * Int64(zr)) >> FRAC
        zi2 = (Int64(zi) * Int64(zi)) >> FRAC
        n += 1
    return n


@export("zhex_mandel_iterate_mojo")
def zhex_mandel_iterate_mojo(cr: Int32, ci: Int32, max_iter: UInt32) abi("C") -> UInt32:
    return iterate(cr, ci, max_iter)


# C divides toward zero; Mojo's // rounds down
def offset(p: Int64) -> Int32:
    var v = p * SCALE
    if v < 0:
        return Int32(-((-v) // (2 * SS)))
    return Int32(v // (2 * SS))


@export("zhex_bench_mandel_mojo")
def zhex_bench_mandel_mojo() abi("C") -> UInt32:
    var total: UInt32 = 0
    for y in range(H):
        for x in range(W):
            for sy in range(SS):
                for sx in range(SS):
                    var px = Int64(2 * SS * x + 2 * sx + 1 - W * SS)
                    var py = Int64(2 * SS * y + 2 * sy + 1 - H * SS)
                    total += iterate(CX + offset(px), CY + offset(py), MAX_ITER)
    return total
