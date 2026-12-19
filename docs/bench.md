# ADSP benchmark variants: HVX, Mojo, MAX, compiler flags

The `bench` shell command on the Hexagon console (/dev/ttyHEX0) times the
two shared workloads of shared/bench with the scheduler locked: one
Mandelbrot frame (54433 iterations) and one Edge Impulse inference (top
class wave 0.996). RESULTS.md has the clocks and the STM32 comparison;
this page covers what else was tried on the ADSP.

## HVX: not present on this ADSP

The LPASS Q6 of the QRB2210/QCM2290 is a Hexagon v66 core without HVX.

- The core says so. `hwinfo` prints what H2 read from the core's
  configuration table at boot (H2 takes the HVX facts from the table's
  coprocessor fields on v66):

      hwinfo: rev 00004266 syscfg 008c837f cfgbase 00000a18 boot_flags 00000004
      hwinfo: hvx contexts 0 vlength 0 switch 0

- IPcat agrees: the LPASS core instance is Q6V66K_512_wrapper with no
  coprocessor, while the modem's Q6V67W_1536_wrapper carries the vector
  unit (GEN_QDSP6_CP_PRESENT.vpe_vu_top, GEN_QDSP6SS_NUM_VU 1). HVX on
  this SoC belongs to the modem DSP, which runs Qualcomm's firmware.

With no HVX, there are no HVX kernels to write; the next options are the
scalar ones below.

## Mojo

Mojo cannot target Hexagon: `mojo build --target-triple
hexagon-unknown-unknown-elf` answers "target ... is not supported by this
build" (Mojo 1.2.0, and 1.3.0 on an NSP host). What works is to build
the kernel for riscv32
(also ILP32, little endian, 64-bit long long), emit LLVM IR, retarget
the module to Hexagon and compile it with the Zephyr toolchain's clang
at -mv66 -O2. tools/mojo2hexagon.sh does that, and refuses IR that
calls out of the kernel (Mojo runtime calls would not link) or keeps
RISC-V attributes the retarget does not rewrite
(tools/tests/mojo2hexagon-test.sh).

shared/bench/zhex_bench_mandel.mojo is the Mandelbrot frame in Mojo:
the same Q4.28 integer arithmetic, C's truncating division, 54433
iterations (checked on the build host with
`mojo run -I shared/bench tools/tests/mojo-mandel-test.mojo`). Build:

    tools/mojo2hexagon.sh shared/bench/zhex_bench_mandel.mojo out/mojo-FP/zhex_bench_mandel_mojo.o
    LIST=mandel:zroot/apps/mandel MOJO_OBJ=/work/out/mojo-FP/zhex_bench_mandel_mojo.o \
        tools/build-adsp.sh FP

`bench` then prints a third line, `bench: mandel-mojo`.

The same object also exports the escape-time loop of the live
Mandelbrot effect, so the demo can run on either kernel without a
rebuild: `fx mojo` and `fx c` on /dev/ttyHEX0 switch from the next
frame, `fx status` and the console's `zhex fx: frame` lines name the
kernel in use, and `fx bench [runs]` times the C and the Mojo bench
frame back to back at the current clock:

    fx bench: adsp core 998399 kHz, 10 runs each, one 13x8 frame
    fx bench: c    754 us/frame (min ...), 54433 iterations
    fx bench: mojo 745 us/frame (min ...), 54433 iterations, 0.988 x c

Without MOJO_OBJ the image is C only: `fx mojo` answers "mojo kernel
not in this build" and `fx bench` prints the C line alone.
tools/tests/fx-kernel-test.sh (on the build lease, needs Mojo) checks
that both kernels give the 54433 iterations and render the same
frames through a dive, and that a C-only build refuses `fx mojo`.

The EI classifier was not ported. It is TensorFlow Lite Micro plus the
Edge Impulse DSP blocks in C++; a Mojo version would be a rewrite of the
spectral features and the int8 network kernels, and anything using
Mojo's SIMD types or runtime would not survive the retarget.

## MAX

MAX cannot run on this ADSP. It targets x86-64 and Arm64 CPUs and
NVIDIA, AMD and Apple GPUs; it has no Hexagon or NPU backend (MAX
26.8.0: accelerator_count 0 next to four NSPs, build targets amdgpu,
host, metal, nvptx). Running a MAX graph on Hexagon would need a
Hexagon target in Mojo's compiler, a MAX device for the DSP and a host
transport (FastRPC or remoteproc shared memory) to it. The closest
measurement here is the Mojo kernel above and the reference TFLM
inference in `bench`.

## Results

Hexagon v66 ADSP, rail vote image, bench 20 at each corner, us per frame
or inference (mean of 20; min within 0.6 %). Clocks read back in the
-O2 run; the -O3 run read the same corners within 3 kHz. In each run
bench times the C frame, then EI, then the Mojo frame; the Mojo object
is the same -O2 build in both images.

| core clock (read back) | C -O2 Mandelbrot | Mojo Mandelbrot | C -O3 Mandelbrot | EI -O2 | EI -O3 |
|---|---|---|---|---|---|
| 403.2 MHz (403201 kHz) | 1868 | 1845 | 1966 | 3048 | 3012 |
| 595.2 MHz (595200 kHz) | 1265 | 1250 | 1332 | 2066 | 2042 |
| 729.6 MHz (729601 kHz) | 1032 | 1019 | 1087 | 1686 | 1666 |
| 864.0 MHz (864001 kHz) | 871 | 861 | 917 | 1425 | 1409 |
| 921.6 MHz (921601 kHz) | 817 | 807 | 860 | 1336 | 1321 |
| 998.4 MHz (998401 kHz) | 754 | 745 | 793 | 1234 | 1220 |

Every run: 54433 iterations, top wave 0.996.

Builds (zephyr-hexagon container, clang 22.1.4, Zephyr SoC flags
`-mv66 -G0 -fno-pic`):

- C -O2: ADSP UQADSP-261219-106, the default CONFIG_SPEED_OPTIMIZATIONS
  (`-O2`) on every source.
- Mojo: Mojo 1.2.0 (2016d0cd) `--target-triple riscv32-unknown-elf
  --target-cpu generic-rv32 --emit llvm`, retargeted, then
  `clang --target=hexagon-none-elf -mv66 -G0 -O2 -fno-pic
  -ffunction-sections -x ir`; linked into 106.
- C -O3: ADSP UQADSP-261219-109, APP_OPT=-O3 on the app's sources (both
  workloads), the rest of Zephyr at -O2. build-adsp.sh checks with
  tools/check-opt.py that -O3 is the last -O on all 174 app sources;
  build 107 set it as a target option, Zephyr's -O2 came after it, and
  its numbers were identical to 106.

What the numbers say:

- Mojo's Mandelbrot is 1.2 % faster than the C one at -O2, the same
  ratio at every corner. The cause was not analysed (code generation,
  alignment and run order were not separated).
- -O3 makes the Mandelbrot 5 % slower and the EI inference 1 % faster.
  -O2 stays the default.
- Time scales with the clock at every corner and for every variant, as
  in RESULTS.md.
- Not measured: loop pragmas (unroll, packet hints) and a float
  Mandelbrot. Both workloads are integer or int8 already; -O3, which
  unrolls more, made the integer loop slower.
