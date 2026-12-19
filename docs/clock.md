# ADSP core clock and benchmarks

The Hexagon core comes out of reset on the 19.2 MHz XO. Qualcomm's own
ADSP firmware starts the QDSP6SS PLL itself; nothing else does, so our
H2+Zephyr image starts it too (q6clk.c) and runs the core at 403.2 MHz
from about one second after the DSP boots.

## Console commands (/dev/ttyHEX0)

- `clk`: measure the core clock (UPCYCLE against the 19.2 MHz timer over
  100 ms) and print the core RCG, branch and PLL registers plus a trace
  of the last PLL start.
- `clk KHZ [SRC [OUTPUTS]]`: switch to a Q6 corner (19200, 403200,
  595200, 729600, 864000, 921600, 998400). SRC is the core RCG source for
  the PLL (1 or 2), OUTPUTS the PLL USER_CTL output enables.
- `bench [RUNS]`: Mandelbrot frame and Edge Impulse inference times, the
  same code as the STM32 bench (`shared/bench`, `stm32/zhex_bench`,
  built by tools/build-stm32-bench.sh).

CONFIG_ZHEX_Q6_CLK_KHZ sets the clock at boot; it defaults to 403200.
Set it to 19200 to stay on the XO. The boot thread leaves the clock
alone once `clk` has set it. CONFIG_ZHEX_Q6_CLK_MAX_KHZ (595200) caps
both; faster corners return -ERANGE.

## PLL bring-up

q6clk.c follows the sequence of the stock image's pre-MMU boot hook
(CONFIG_CTL 0x4001055B, USER_U CAL_L 0x2A, TEST_U 1, VCO band 2, bypass,
reset, poll lock, outputs on, RCG switch). Two timings differ from the
stock driver:

- Lock takes 3.5 to 14 ms on this board; the stock driver waits 200 us.
  Every poll (lock, RCG UPDATE) now allows 100 ms.
- RCG UPDATE clears before the core mux has finished leaving the PLL.
  Turning the PLL off right after a switch to XO made every second
  switch back to the PLL hang (100 us later: three in eight). The
  driver waits 10 ms before it turns the PLL off.

With both, 62 of 62 switches to 403.2 MHz and back and 19 of 19 to 595.2
MHz and back completed over three builds, and the boot raise came up on
every one of eighteen DSP boots. The boot default stays at 403.2 MHz:
LPI_CX is not voted and leaves 16 mV of margin at 595.2 MHz (see Rails).

The stock image also completes the LPASS AON boot handshake (0x0A763000)
and programs SSC_SCC clocks (0x0AC00000) first. Neither is needed: the
same PLL sequence written from Linux locks with AON at its reset value.
From this guest the AON register bus-faults on a read (CPU exception
cause 0x1), so the driver does not touch either block.

The boot raise runs in a preemptible thread at the lowest application
priority. Started from SYS_INIT or the system work queue the PLL never
locked (five of five boots), while a shell `clk 403200` in the same DSP
run did; the cause is not known.

The Zephyr devmem shell crashed the DSP even on registers that the
driver writes safely, so it is not in the image.

## Rails

Neither Linux nor this firmware votes LPI_CX or LPI_MX for this ADSP
(pm_genpd_summary shows both off at level 0 while it runs). The PMIC
reads LPI_CX (PM2250 LDO8) at 680 mV and LPI_MX (LDO9) at 928 mV. LPI_CX
needs 592 mV for 403.2 MHz, 664 mV for 595.2 MHz and 736 mV or more
above that, so 729.6 MHz and up need a vote first.
