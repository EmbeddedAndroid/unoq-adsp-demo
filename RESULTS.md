# ADSP vs STM32: clock and benchmark results

Measured 2026-12-19 on an Arduino UNO Q (QRB2210) through its serial
console. Raw lines are quoted below; nothing is projected.

## The two processors

| | ADSP | MCU |
|---|---|---|
| core | Qualcomm Hexagon v66 (QDSP6 V66, REV 0x00004266) in the LPASS of the QRB2210/QCM2290 | STM32U585, Arm Cortex-M33 |
| software | H2 hypervisor + Zephyr, loaded by remoteproc | Zephyr |
| clock at boot | 403.2 MHz (QDSP6SS PLL, LowSVS corner, started by our image; the core resets onto the 19.2 MHz XO) | 160 MHz |
| clocks measured | 19.2 MHz and all six corners, 403.2 to 998.4 MHz | 160 MHz |
| clock range of the core | 403.2 / 595.2 / 729.6 / 864 / 921.6 / 998.4 MHz corners | up to 160 MHz |
| vector unit | none: no HVX on this core (docs/bench.md) | none used |

The ADSP clock is read from the core itself: `clk` on the Hexagon console
counts UPCYCLE (core cycles) against the 19.2 MHz system timer over 100 ms.

## Workloads

Same source on both CPUs (`shared/bench`), reference kernels only (no
HVX, no CMSIS-NN), one thread with the scheduler locked:

- Mandelbrot: one 13x8 frame, 2x2 supersampled, Q4.28 fixed point, 256
  iterations; both report the same 54433 total iterations.
- Edge Impulse motion classifier: the public "Continuous motion
  recognition" project 43, deployment v38 (spectral features, int8 EON
  neural network, k-means anomaly; labels idle, snake, updown, wave).
  One run_classifier call on a fixed synthetic 2 s "wave" window of
  125x3 samples at 62.5 Hz; both report the same top score, wave 0.996.

## Results

| | ADSP 19.2 MHz | ADSP 403.2 MHz | ADSP 595.2 MHz | ADSP 998.4 MHz | STM32 160 MHz |
|---|---|---|---|---|---|
| Mandelbrot, us/frame | 39290 | 1867 | 1265 | 754 | 8891 |
| EI inference, us | 64048 | 3064 | 2100 | 1250 | 17860 |
| Mandelbrot, core cycles/frame | 754k | 753k | 753k | 753k | 1423k |
| EI, core cycles/inference | 1230k | 1235k | 1250k | 1248k | 2858k |
| vs STM32, Mandelbrot | 4.4x slower | 4.8x faster | 7.0x faster | 11.8x faster | 1 |
| vs STM32, EI | 3.6x slower | 5.8x faster | 8.5x faster | 14.3x faster | 1 |

729.6, 864.0 and 921.6 MHz measured 1032/1704, 871/1442 and 817/1353 us
(Mandelbrot/EI); docs/clock.md has the per-corner checks. The corners
above 595.2 MHz need the LPI_CX vote from the layer's kernel patches.

Per clock cycle the Hexagon does 1.9x (Mandelbrot) to 2.3x (EI) the work
of the Cortex-M33. The cycle counts from 19.2 to 998.4 MHz agree within
1.6 %, so the time scales with the clock.

Raw lines (Hexagon console /dev/ttyHEX0, STM32 console ttyHS1):

    clk: core 19199 kHz (UPCYCLE over 100 ms of the 19200000 Hz timer)
    bench: adsp core 19200 kHz, 10 runs each
    bench: mandel 39290 us/frame (min 39213), 54433 iterations
    bench: ei 64048 us/inference (min 63965), top wave 0.996

    clk: core 403200 kHz (UPCYCLE over 100 ms of the 19200000 Hz timer)
    clk: pll mode c0000007 l 0000002a user 00200105 user_u 002a0004 config 4001055b status c20e3800
    bench: adsp core 403199 kHz, 5 runs each
    bench: mandel 1867 us/frame (min 1867), 54433 iterations
    bench: ei 3064 us/inference (min 3032), top wave 0.996

    clk: core 595199 kHz (UPCYCLE over 100 ms of the 19200000 Hz timer)
    bench: adsp core 595201 kHz, 5 runs each
    bench: mandel 1265 us/frame (min 1264), 54433 iterations
    bench: ei 2100 us/inference (min 2078), top wave 0.996

    bench: adsp core 998400 kHz, 5 runs each
    bench: mandel 754 us/frame (min 753), 54433 iterations
    bench: ei 1250 us/inference (min 1229), top wave 0.996

    bench: stm32 core 160000 kHz, 10 runs each
    bench: mandel 8891 us/frame (min 8888), 54433 iterations
    bench: ei 17860 us/inference (min 17851), top wave 0.996

## Variants on the ADSP

Mojo and -O3 measured at every corner on the rail vote image; HVX and
MAX probed (neither is available). docs/bench.md has the build flags
and the numbers at every corner. At 998.4 MHz (998401 kHz read back),
bench 20:

| | us | vs C -O2 |
|---|---|---|
| Mandelbrot, C -O2 (default) | 754 | 1 |
| Mandelbrot, Mojo 1.2.0 via riscv32 IR retargeted to hexagonv66, -O2 | 745 | 1.2 % faster |
| Mandelbrot, C -O3 (app sources; the Mojo object stays -O2) | 793 | 5 % slower |
| EI, C++ -O2 (default) | 1234 | 1 |
| EI, C++ -O3 | 1220 | 1 % faster |

- HVX: the core has none. H2 reads `hvx contexts 0 vlength 0` from the
  v66 configuration table, and IPcat places the vector unit on the
  modem Q6, not the LPASS one.
- Mojo has no Hexagon target; the Mandelbrot kernel goes through riscv32
  LLVM IR (tools/mojo2hexagon.sh). The EI classifier was not ported.
- MAX has no Hexagon backend and cannot run on the ADSP.

## What is not done

- The boot default stays at 403.2 MHz; 998.4 MHz is reached with
  `clk 998400`. PLL and rail details in docs/clock.md.
- The ADSP has no HVX; the STM32 side uses no CMSIS-NN. The table at
  the top is like-for-like reference code, not best case.
- EI in Mojo and MAX on the ADSP: not possible as is (docs/bench.md).
