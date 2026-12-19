# Host check of shared/bench/zhex_bench_mandel.mojo: the frame must total
# the 54433 iterations of the C kernel.
# mojo run -I shared/bench tools/tests/mojo-mandel-test.mojo
from zhex_bench_mandel import zhex_bench_mandel_mojo


def main() raises:
    var n = zhex_bench_mandel_mojo()
    print("mojo mandel:", n, "iterations")
    if n != 54433:
        raise Error("expected 54433")
